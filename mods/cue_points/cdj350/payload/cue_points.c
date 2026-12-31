/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * cue_points (CDJ-350 MAIN 1.14): up to 8 rekordbox cues on the browse knob.
 *
 *   hold BPM LOCK + turn the knob   choose a cue; the first click only opens the
 *                                   list, then one click is one cue; it stops at
 *                                   both ends. The music is not touched.
 *   push the knob while holding     play from the chosen cue. While a track plays
 *                                   and QUANTIZE is on, on the next beat.
 *   let go of BPM LOCK              back to the normal display.
 *
 * The player never reads rekordbox's cues (only the database server does, for
 * other players), so this mod reads them from the track's analysis files:
 * ANLZ0000.EXT (PCO2: all cues with comments, PCOB: D to H), then ANLZ0000.DAT
 * (PCOB: A to C and memory cues). Hot cues come first, memory cues fill up.
 *
 * Jump: a cue that is in the audio ring is reached by moving the read pointer
 * (c350_ring_jump). Any other cue is first decoded beside the ring, into one of
 * two slots of 1.92 s, while the music plays on. The jump then copies the slot
 * to the free part of the ring behind the write index, moves the read pointer
 * there and lets the stock reader go on from its end. The music never stops: a
 * push that comes before the slot is ready waits for it.
 * From pause the deck is put there and PLAY pressed; from the CUE point it has to
 * start first and jumps in the next pass, silent until then (cp_hush_on).
 *
 * Contexts: cue_points_tick runs in DjControlTask (which also issues the stock
 * read requests, so the two never overlap), the decode hooks in the decode
 * task, c350_cue_points_keys in the key task.
 */
#include "c350.h"
#include "c350_ui.h"

/* ---- MAIN state and routines ---- */
#define CP_GRID_LOAD        C350_FN(0x0C0023FA, int, (u32 ctx, u32 id))
#define CP_FILE_OPEN        C350_FN(0x0C0F8990, u32, (const u16 *path, u32 mode))
#define CP_FILE_READ        C350_FN(0x0C0F8A98, s32, (void *buf, u32 size, u32 n, u32 file))
#define CP_FILE_SEEK        C350_FN(0x0C0F8BD4, int, (u32 file, s32 off, int whence))
#define CP_FILE_CLOSE       C350_FN(0x0C0F8A1C, int, (u32 file))
#define CP_FILE_MODE        0x0C139810u         /* the grid loader's mode string */
#define CP_MEMCPY           C350_FN(0x0C0FA3B0, void *, (u32 dst, u32 src, u32 len))
#define CP_SET_SECTOR       C350_FN(0x0C0DCA0E, void, (u32 sector))
#define CP_VBR_FIND         C350_FN(0x0C0859C0, u32, (int fd, int z, u32 frame, u32 *a, u32 *pair, u32 *b, int mode))
#define CP_SECTOR_BPM       C350_FN(0x0C002330, void, (u32 frame, u32 sector))  /* the sector's grid BPM */

#define CP_CTX_FILE(c)      C350_U32((c) + 0x08)
#define CP_CTX_PATH(c)      ((const volatile u16 *)((c) + 0x0C))
#define CP_PATH_CHARS       48u

#define CP_RING_META        0x0C73F4F0u         /* 16 bytes per ring sector: frame, file offset, track, frame */
#define CP_META_BYTES       16u

/* The reader's job (filled by 0x0C00980E) and its flags */
#define CP_JOB              0x0C7E4DE8u
#define CP_JOB_KIND         C350_U8(CP_JOB + 0x11)
#define CP_JOB_MARK         C350_U8(CP_JOB + 0x12)
#define CP_MARK             0xFEu               /* our jobs */
#define CP_REQUEST          C350_U8(0x0C7E4EAE)
#define CP_DONE             C350_U8(0x0C7E4EED)
#define CP_PENDING          C350_U8(0x0C7E4E1E)
#define CP_RESEEK           C350_U8(0x0C7E4FC5)  /* the next read-ahead seeks to the write index (kind 6) */
#define CP_SUB              C350_U8(0x0C7E4ED5)
#define CP_MODE             C350_U8(0x0C7E4ED6)
#define CP_AUDIO            C350_U8(0x0C7E4ED7)
#define CP_AHEAD            C350_U16(0x0C7E4F36)
#define CP_BEHIND           C350_U16(0x0C7E4F38)

/* The decode task */
#define CP_DEC_STATUS       C350_U8(0x0CD3E4D6)  /* 5 = a job runs, 2 = stop it, 1 = idle */
#define CP_DEC_META_PTR     C350_U32(0x0CD3E4D8)
#define CP_DEC_FILE         C350_U16(0x0CD3E6FC)
#define CP_DEC_START        C350_U16(0x0CD3E6E0)
#define CP_DEC_KIND         C350_U8(0x0CD3E70C)
#define CP_DEC_DIR          C350_U8(0x0CD3E70D)  /* 2 = backward fill: leaves the write index alone */
#define CP_DEC_BACK_INDEX   C350_U16(0x0CD3E712)
#define CP_DEC_IS_VBR(i)    (C350_U8(0x0CD3D7D8u + (u32)(i) * 0x33Cu + 0x339u) & 0x80u)

/* Keys */
#define CP_KNOB             C350_U16(0x0CD48524) /* rotary counter; +2: the value stock handled last */
#define CP_KNOB_SEEN        C350_U16(0x0CD48526)
#define CP_PUSH             C350_U16(0x0CD48520) /* bit 8 = knob pushed; +2: as handled last */
#define CP_PUSH_SEEN        C350_U16(0x0CD48522)
#define CP_PUSH_BIT         0x0100u
#define CP_RAW_W6           C350_U16(0x0CD484A0) /* bit 8 = knob pushed, never changed by us */
#define CP_RAW_W7           C350_U16(0x0CD484A2) /* 0x0001 = BPM LOCK */
#define CP_K0_PLAY          (1u << 13)
#define CP_K0_CUE           (1u << 14)
#define CP_UTILITY_LEVEL    C350_U8(0x0C1CAF1A)

#define CP_BLK(ms)          (((ms) * 21u + 20u) / 40u)   /* ms -> blocks of 1/525 s, as beat_jump */

/* ---- The cues ---- */
#define CP_MAX              8u
#define CP_NAME             13u

typedef struct {
    u32 ms;
    char letter;                /* 'A'..'H', 'M' = memory cue, 0 = empty */
    char name[CP_NAME + 1];
} cp_cue_t;

volatile u32 cue_points_on = 1;
volatile u32 cue_points_n;               /* cues of the loaded track */
cp_cue_t cue_points_list[CP_MAX];

/* Evidence for tests. */
volatile u32 cue_points_reads;           /* tracks whose cues were read */
volatile u32 cue_points_ring_jumps;
volatile u32 cue_points_slot_jumps;
volatile u32 cue_points_loads;           /* slots filled by a decode */
volatile u32 cue_points_copies;          /* slots filled from the ring */
volatile u32 cue_points_lost;            /* decodes stopped or failed */
volatile u32 cue_points_stops;           /* read-ahead jobs stopped for a jump */
volatile u32 cue_points_last_from;       /* blocks */
volatile u32 cue_points_last_to;
volatile u32 cue_points_last_due;        /* the beat it was meant for, 0 = at once */
volatile u32 cue_points_last_tick;
volatile u32 cue_points_ready;           /* bit i = cue i can be reached at once */

/* ---- Reading the analysis files: one file call per pass ---- */
enum { RD_IDLE, RD_OPEN, RD_HEAD, RD_TAG, RD_SKIP, RD_LIST, RD_BODY, RD_NEXT };

#define CP_BUF              2048u
#define CP_TAGS             64u

static cp_cue_t cp_hot[8], cp_mem[10];
static u32 cp_mems;
static u32 cp_key, cp_gen;
static u8 cp_rd, cp_rd_file, cp_rd_two, cp_rd_hot;
static u32 cp_file, cp_left, cp_have, cp_tags;
static u16 cp_path[CP_PATH_CHARS + 1];
static u8 cp_buf[CP_BUF] __attribute__((aligned(4)));

static u32 cp_be32(const u8 *p)
{
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
}

static u32 cp_track_key(u32 ctx, u32 id)
{
    const volatile u16 *p = CP_CTX_PATH(ctx);
    u32 h = id + 1u, k;

    if (CP_CTX_FILE(ctx) == 0 || C350_U32(ctx + 4) != id || C350_IS_USB_MODE != 1u)
        return 0;
    for (k = 0; k < CP_PATH_CHARS && p[k] != 0; k++)
        h = h * 33u + p[k];
    return h ? h : 1u;
}

static void cp_set_name(cp_cue_t *c, const u8 *text, u32 chars)
{
    u32 k, n = 0;

    for (k = 0; k < chars && n < CP_NAME; k++) {
        u32 ch = ((u32)text[k * 2u] << 8) | text[k * 2u + 1u];

        if (ch == 0)
            break;
        c->name[n++] = ch >= 0x20u && ch < 0x7Fu ? (char)ch : '_';
    }
    if (n)
        c->name[n] = '\0';
}

/* One cue; the first file that has it wins, a later one may only add a name. */
static void cp_add(u32 slot, u32 ms, const u8 *text, u32 chars)
{
    cp_cue_t *c = 0;
    u32 k;

    if (cp_rd_hot) {
        if (slot < 1u || slot > 8u)
            return;
        c = &cp_hot[slot - 1u];
        if (c->letter && c->ms != ms)
            return;
        c->letter = (char)('A' + slot - 1u);
    } else {
        for (k = 0; k < cp_mems && !c; k++)
            if (cp_mem[k].ms == ms)
                c = &cp_mem[k];
        if (!c) {
            if (cp_mems >= 10u)
                return;
            for (k = cp_mems++; k > 0 && cp_mem[k - 1u].ms > ms; k--)
                cp_mem[k] = cp_mem[k - 1u];
            c = &cp_mem[k];
            c->name[0] = '\0';
        }
        c->letter = 'M';
    }
    c->ms = ms;
    if (chars)
        cp_set_name(c, text, chars);
}

/* The whole entries at the start of the buffer; returns the bytes they take. */
static u32 cp_parse(void)
{
    u32 at = 0;

    while (at + 0x24u <= cp_have) {
        const u8 *e = cp_buf + at;
        u32 len = cp_be32(e + 8), text = 0;

        if (len < 0x24u || len > cp_have - at)
            break;
        if (e[0] == 'P' && e[1] == 'C' && e[2] == 'P' && e[3] == '2') {
            if (len >= 0x2Cu + 4u) {
                text = cp_be32(e + 0x28) / 2u;
                if (text > (len - 0x2Cu) / 2u)
                    text = 0;
            }
            cp_add(cp_be32(e + 12), cp_be32(e + 0x14), e + 0x2C, text);
        } else if (e[0] == 'P' && e[1] == 'C' && e[2] == 'P' && e[3] == 'T') {
            cp_add(cp_be32(e + 12), cp_be32(e + 0x20), 0, 0);
        }
        at += len;
    }
    return at;
}

static void cp_publish(void)
{
    u32 n = 0, k;

    for (k = 0; k < 8u; k++)
        if (cp_hot[k].letter)
            cue_points_list[n++] = cp_hot[k];
    for (k = 0; k < cp_mems && n < CP_MAX; k++)
        cue_points_list[n++] = cp_mem[k];
    cue_points_n = n;
    cue_points_reads++;
}

static void cp_close(void)
{
    if (cp_file)
        CP_FILE_CLOSE(cp_file);
    cp_file = 0;
}

static void cp_read_start(u32 ctx)
{
    const volatile u16 *p = CP_CTX_PATH(ctx);
    u32 k;

    for (k = 0; k < 8u; k++) {
        cp_hot[k].letter = 0;
        cp_hot[k].name[0] = '\0';
    }
    cp_mems = 0;
    for (k = 0; k < CP_PATH_CHARS && p[k] != 0; k++)
        cp_path[k] = p[k];
    cp_path[k] = 0;
    cp_rd_file = 0;
    cp_rd = k > 4u && cp_path[k - 4u] == '.' ? RD_OPEN : RD_IDLE;
}

static void cp_read_step(void)
{
    static const char ext[2][3] = {{'E', 'X', 'T'}, {'D', 'A', 'T'}};
    u32 k, len;

    switch (cp_rd) {
    case RD_OPEN:
        for (k = 0; cp_path[k] != 0; k++)
            ;
        cp_path[k - 3u] = (u16)ext[cp_rd_file][0];
        cp_path[k - 2u] = (u16)ext[cp_rd_file][1];
        cp_path[k - 1u] = (u16)ext[cp_rd_file][2];
        cp_file = CP_FILE_OPEN(cp_path, CP_FILE_MODE);
        cp_tags = 0;
        cp_rd = cp_file ? RD_HEAD : RD_NEXT;
        return;
    case RD_HEAD:
        cp_rd = RD_NEXT;
        if (CP_FILE_READ(cp_buf, 1, 12, cp_file) != 12 || cp_buf[0] != 'P' || cp_buf[1] != 'M')
            return;
        len = cp_be32(cp_buf + 4);
        if (len < 12u || len > 0x1000u)
            return;
        cp_left = len - 12u;
        cp_rd = RD_SKIP;
        return;
    case RD_SKIP:
        cp_rd = cp_left == 0 || CP_FILE_SEEK(cp_file, (s32)cp_left, 1) == 0 ? RD_TAG : RD_NEXT;
        return;
    case RD_TAG:
        cp_rd = RD_NEXT;
        if (++cp_tags > CP_TAGS || CP_FILE_READ(cp_buf, 1, 12, cp_file) != 12)
            return;
        len = cp_be32(cp_buf + 8);
        if (cp_buf[0] != 'P' || len < 12u || len > 0x4000000u)
            return;
        cp_left = len - 12u;
        cp_rd_two = cp_buf[3] == '2';
        if (cp_buf[1] == 'C' && cp_buf[2] == 'O' && (cp_rd_two || cp_buf[3] == 'B') &&
            cp_left > (cp_rd_two ? 8u : 12u))
            cp_rd = RD_LIST;
        else
            cp_rd = RD_SKIP;
        return;
    case RD_LIST:
        k = cp_rd_two ? 8u : 12u;           /* the rest of the tag's own header */
        cp_rd = RD_NEXT;
        if (CP_FILE_READ(cp_buf, 1, k, cp_file) != (s32)k)
            return;
        cp_left -= k;
        cp_rd_hot = cp_be32(cp_buf) == 1u;
        cp_have = 0;
        cp_rd = RD_BODY;
        return;
    case RD_BODY:
        k = CP_BUF - cp_have;
        if (k > cp_left)
            k = cp_left;
        if (k == 0 || CP_FILE_READ(cp_buf + cp_have, 1, k, cp_file) != (s32)k) {
            cp_rd = k ? RD_NEXT : RD_SKIP;
            return;
        }
        cp_left -= k;
        cp_have += k;
        k = cp_parse();
        for (len = k; len < cp_have; len++)
            cp_buf[len - k] = cp_buf[len];
        cp_have -= k;
        if (cp_left == 0)
            cp_rd = RD_TAG;
        else if (k == 0 && cp_have == CP_BUF)
            cp_rd = RD_SKIP;                /* an entry larger than the buffer: leave the rest */
        return;
    case RD_NEXT:
        cp_close();
        if (++cp_rd_file < 2u) {
            cp_rd = RD_OPEN;
            return;
        }
        cp_publish();
        cp_rd = RD_IDLE;
        return;
    default:
        return;
    }
}

/* ---- The two slots ---- */
#define CP_SLOTS            2u
#define CP_SECTORS          144u                /* 1.92 s */
#define CP_MIN_SECTORS      40u
#define CP_META_ROOM        (CP_SECTORS + 4u)
#define CP_SLOT_BYTES       (CP_SECTORS * C350_PCM_SECTOR_BYTES + CP_META_ROOM * CP_META_BYTES)
#define CP_SLOTS_END        0x0DF50000u         /* below the other deck's waveform (usbb_link, peer_wave.c) */
#define CP_SLOTS_BASE       (CP_SLOTS_END - CP_SLOTS * CP_SLOT_BYTES)
#define CP_PCM(s)           (CP_SLOTS_BASE + (s) * CP_SLOT_BYTES)
#define CP_META(s)          (CP_PCM(s) + CP_SECTORS * C350_PCM_SECTOR_BYTES)

/* Room for the first sectors at the CUE point, see cp_hush_on. */
#define CP_HUSH_SECTORS     10u                 /* 133 ms */
#define CP_HUSH_PCM         (CP_SLOTS_BASE - CP_HUSH_SECTORS * C350_PCM_SECTOR_BYTES)

/* payloadbuild refuses a payload that reaches the slots. */
const u32 payload_ceiling_cue_points __attribute__((used)) = CP_HUSH_PCM;

enum { SL_EMPTY, SL_LOADING, SL_READY, SL_BAD };

static struct {
    u32 frame;
    u32 sectors;
    u8 state;
    u8 tries;
} cp_slot[CP_SLOTS];

static volatile u8 cp_bg;                       /* 1 + the slot being decoded, 0 = none */
static volatile u8 cp_divert;                   /* the running decode pass is ours */
static volatile u8 cp_vbr;
static volatile u32 cp_bg_words, cp_bg_metas;
static u32 cp_bg_since;
static u8 cp_bg_sub, cp_bg_mode;
static u8 cp_bg_now;                            /* it is for the cue the person is waiting for */
static u8 cp_bg_cut;                            /* we stopped it ourselves: no failure */
static u32 cp_bg_from, cp_drain;                /* sectors ahead when it began; what a whole slot costs */
static u32 cp_meta_spare[CP_META_BYTES / 4u];

/* Asked for by the key task */
static volatile u8 cp_sel;                      /* the cue shown */
static volatile s8 cp_dir = 1;                  /* the last turn: its neighbour is loaded too */
static volatile u8 cp_req;                      /* 1 + the cue to play, 0 = none */
static volatile u8 cp_open;                     /* the list is on the display */
static u32 cp_rest = 0xFFFFFFFFu, cp_rest_at;   /* the cue the knob rests on, and since when */
#define CP_PRESSES          10u
static u32 cp_pressed;
static u8 cp_play_down;                        /* our press is in the key words */
static volatile u8 cp_press_play;               /* the deck stood still: press PLAY for the person */
enum { PH_NONE, PH_LOAD, PH_BEAT, PH_DONE, PH_LOOP, PH_END };
static volatile u8 cp_phase;
static volatile u8 cp_phase_cue;
static u32 cp_due, cp_due_ms, cp_due_from;      /* the beat to jump on, in blocks and ms */

static u32 cp_mod(s32 v)
{
    while (v < 0)
        v += (s32)C350_PCM_RING_SLOTS;
    while (v >= (s32)C350_PCM_RING_SLOTS)
        v -= (s32)C350_PCM_RING_SLOTS;
    return (u32)v;
}

static u32 cp_cue_block(u32 i)
{
    return CP_BLK(cue_points_list[i].ms);
}

/* Sectors to keep for a cue; 0 = too close to the end of the track. */
static u32 cp_want(u32 frame)
{
    u32 end = C350_TRACK_LENGTH;

    if (end == 0 || frame + CP_MIN_SECTORS + 4u > end)
        return 0;
    end -= frame + 4u;
    return end < CP_SECTORS ? end : CP_SECTORS;
}

/* The ring sector of `frame` when it and the n - 1 sectors after it are there. */
static int cp_in_ring(u32 frame, u32 n, u32 *sector)
{
    u32 cur = C350_RING_READ_INDEX, fcur, s;
    s32 ahead, behind, d;

    if (cur >= C350_PCM_RING_SLOTS)
        return 0;
    fcur = c350_ring_sector_to_frame((int)cur);
    ahead = (s32)cp_mod((s32)C350_RING_WRITE_INDEX - (s32)cur);
    behind = (s32)cp_mod((s32)cur - (s32)C350_RING_OLDEST);
    d = (s32)frame - (s32)fcur;
    if (d < -behind || d + (s32)n + 2 > ahead)
        return 0;
    s = cp_mod((s32)cur + d);
    if (c350_ring_sector_to_frame((int)s) != frame ||
        c350_ring_sector_to_frame((int)cp_mod((s32)(s + n - 1u))) != frame + n - 1u ||
        c350_sector_track((int)s) != c350_sector_track((int)cur))
        return 0;
    *sector = s;
    return 1;
}

static int cp_find_slot(u32 frame)
{
    u32 s;

    for (s = 0; s < CP_SLOTS; s++)
        if (cp_slot[s].state != SL_EMPTY && cp_slot[s].frame == frame)
            return (int)s;
    return -1;
}

/* Stock plays and only reads ahead: no search, no load, nothing asked for. */
static int cp_reader_calm(void)
{
    u32 a = CP_AUDIO, m = CP_MODE, s = CP_SUB;

    if (CP_REQUEST || cp_bg || C350_AUDIO_ALT_FILL || C350_AUDIO_CD_MODE)
        return 0;
    if (a == 3u)
        return m == 0 && (s == 0x10u || s == 0x11u);
    if (a == 4u || a == 5u)
        return (m == 0 && s == 0x10u) || (m == 1u && s == 0x26u);
    return 0;
}

/* Between two jobs of the reader? */
static int cp_reader_idle(void)
{
    return CP_DEC_STATUS == 1u && cp_reader_calm();
}

/* Stock's own "wait for the reader" step, so it asks for nothing meanwhile */
static u8 cp_wait_step(void)
{
    return CP_MODE == 1u ? 0x27u : CP_AUDIO == 3u ? 0x12u : 0x11u;
}

/* Taking the reader from a read-ahead that runs. Stock starts the next one as
 * soon as the last has stopped, and on a busy processor it always gets there
 * first, so it is kept waiting from the moment we ask. */
static u8 cp_hold, cp_hold_used, cp_hold_mode, cp_hold_sub, cp_hold_step;
static u32 cp_hold_since;

static void cp_let_go(void)
{
    if (cp_hold && CP_MODE == cp_hold_mode && CP_SUB == cp_hold_step)
        CP_SUB = cp_hold_sub;                   /* else stock has moved on by itself */
    cp_hold = 0;
}

/* 1 = the reader is free for us in this pass. Call it again on every pass until
 * then; cue_points_tick lets go when nobody does. */
static int cp_take_reader(void)
{
    u32 sr;

    if (cp_hold) {
        if (CP_DEC_STATUS == 1u || C350_TICK_MS - cp_hold_since > 1000u ||
            CP_MODE != cp_hold_mode || CP_SUB != cp_hold_step)
            cp_let_go();
        else
            cp_hold_used = 1;
    }
    if (cp_hold)
        return 0;
    if (cp_reader_idle())
        return 1;
    if (CP_DONE || !cp_reader_calm())
        return 0;
    sr = c350_irq_save();
    if (CP_DEC_STATUS == 5u) {
        CP_DEC_STATUS = 2u;
        cp_hold = cp_hold_used = 1;
        cp_hold_mode = CP_MODE;
        cp_hold_sub = CP_SUB;
        CP_SUB = cp_hold_step = cp_wait_step();
        cp_hold_since = C350_TICK_MS;
        cue_points_stops++;
    }
    c350_irq_restore(sr);
    return 0;
}

static void cp_ring_copy(u32 ring, u32 slot, u32 n, int to_ring)
{
    u32 done = 0;

    while (done < n) {
        u32 s = cp_mod((s32)(ring + done)), k = C350_PCM_RING_SLOTS - s;
        u32 rp = C350_PCM_RING_BASE + s * C350_PCM_SECTOR_BYTES, rm = CP_RING_META + s * CP_META_BYTES;
        u32 sp = CP_PCM(slot) + done * C350_PCM_SECTOR_BYTES, sm = CP_META(slot) + done * CP_META_BYTES;

        if (k > n - done)
            k = n - done;
        CP_MEMCPY(to_ring ? rp : sp, to_ring ? sp : rp, k * C350_PCM_SECTOR_BYTES);
        CP_MEMCPY(to_ring ? rm : sm, to_ring ? sm : rm, k * CP_META_BYTES);
        done += k;
    }
}

/* ---- Decode task ---- */

/* Pool 0x0C0B4274: a decode pass starts at ring sector `sector`. For our job the
 * pass is turned into a backward fill (which leaves the ring's write index
 * alone) whose audio cue_points_pcm keeps. */
void cue_points_start(u32 sector)
{
    cp_divert = 0;
    if (cp_bg && CP_JOB_MARK == CP_MARK && CP_JOB_KIND == 4u && CP_DEC_KIND == 4u) {
        cp_divert = 1;
        cp_vbr = CP_DEC_IS_VBR(CP_DEC_FILE) != 0;
        CP_DEC_KIND = 10u;
        CP_DEC_DIR = 2u;
        CP_DEC_START = 0;
        CP_DEC_BACK_INDEX = cp_vbr ? 0 : 3000u;     /* 3000: stock writes no sector records */
        sector = 0;
    }
    CP_SET_SECTOR(sector);
}

/* Pool 0x0C0B4F04: stock is about to write the record of one sector of a VBR
 * file; send it to the slot. */
u32 cue_points_table(int fd, int z, u32 frame, u32 *a, u32 *pair, u32 *b, int mode)
{
    u32 r = CP_VBR_FIND(fd, z, frame, a, pair, b, mode);

    if (cp_divert) {
        u32 k = cp_bg_metas++;

        CP_DEC_META_PTR = cp_bg && k < CP_META_ROOM ? CP_META((u32)cp_bg - 1u) + k * CP_META_BYTES
                                                    : (u32)cp_meta_spare;
    }
    return r;
}

/* From c350_pcm_write: 1 = the audio was ours. */
int c350_cue_points_pcm(u32 src, u32 n)
{
    u32 slot = (u32)cp_bg - 1u, room, k;

    if (!cp_divert)
        return 0;
    if (slot < CP_SLOTS) {
        room = cp_slot[slot].sectors * (C350_PCM_SECTOR_BYTES / 4u) - cp_bg_words;
        k = n < room ? n : room;
        if (k) {
            CP_MEMCPY(CP_PCM(slot) + cp_bg_words * 4u, src, k * 4u);
            cp_bg_words += k;
        }
    }
    return 1;
}

/* ---- DjControlTask: loading ---- */
/* The number the reader knows the playing track by, from the newest sector of the
 * ring. The last job has it too, but not when that was a back-fill (0). */
/* How much of the music, in sectors, has to be read ahead before a cue may use
 * the reader. A cue in the background waits until there is plenty. The cue the
 * person waits for doesn't: on a busy processor (320 kbit/s, fast, MASTER TEMPO)
 * "plenty" can take half a minute. It needs what the music uses up meanwhile,
 * which the last load has shown (cp_drain), on top of the 2 s at which stock
 * takes the reader back. */
#define CP_AHEAD_START      600u
#define CP_AHEAD_STOP       250u
#define CP_AHEAD_STOCK      150u
#define CP_DRAIN_FIRST      100u
#define CP_DRAIN_MAX        300u
#define CP_SETTLE_MS        120u                /* the knob rests on a cue */

static u32 cp_ring_track(void)
{
    u32 t = C350_U32(CP_RING_META + cp_mod((s32)C350_RING_WRITE_INDEX - 1) * CP_META_BYTES + 8u) & 0xFFFFu;

    return t == 0xFFFFu ? 0u : t;
}

static void cp_bg_start(u32 slot, int now)
{
    u32 f = cp_slot[slot].frame;

    cp_slot[slot].state = SL_LOADING;
    cp_bg_words = 0;
    cp_bg_metas = 0;
    cp_bg_since = C350_TICK_MS;
    cp_bg_now = (u8)now;
    cp_bg_from = CP_AHEAD;
    cp_bg_cut = 0;
    cp_bg = (u8)(slot + 1u);
    C350_U16(CP_JOB + 0x14) = (u16)cp_ring_track();
    CP_JOB_KIND = 4u;
    CP_JOB_MARK = CP_MARK;
    C350_U16(CP_JOB + 0x16) = (u16)(f / 4500u);
    C350_U16(CP_JOB + 0x18) = (u16)(f / 75u % 60u);
    C350_U16(CP_JOB + 0x1A) = (u16)(f % 75u);
    C350_U16(CP_JOB + 0x1C) = (u16)cp_slot[slot].sectors;
    C350_U16(CP_JOB + 0x1E) = C350_RING_WRITE_INDEX;
    CP_DONE = 0;
    CP_RESEEK = 1u;                 /* the decoder has to go back to the write index */
    CP_REQUEST = 1u;
    cp_bg_mode = CP_MODE;
    CP_SUB = cp_bg_sub = cp_wait_step();
}

static void cp_bg_end(void)
{
    u32 slot = (u32)cp_bg - 1u, k;

    cp_bg = 0;
    if (slot >= CP_SLOTS)
        return;
    k = cp_bg_words / (C350_PCM_SECTOR_BYTES / 4u);
    if (k >= CP_MIN_SECTORS / 2u) {
        cp_drain = (cp_bg_from > CP_AHEAD ? cp_bg_from - CP_AHEAD : 0) * CP_SECTORS / k;
        if (cp_drain > CP_DRAIN_MAX)
            cp_drain = CP_DRAIN_MAX;
        else if (cp_bg_now)
            cp_bg_cut = 1;                      /* it began too early; the next one won't */
    }
    if (cp_bg_words >= cp_slot[slot].sectors * (C350_PCM_SECTOR_BYTES / 4u)) {
        if (cp_vbr) {
            /* stock also noted a grid BPM for ring sectors 0.. on the way */
            for (k = 0; k <= cp_slot[slot].sectors; k++)
                CP_SECTOR_BPM(c350_ring_sector_to_frame((int)k), k);
        } else {
            for (k = 0; k < cp_slot[slot].sectors; k++) {
                u32 m = CP_META(slot) + k * CP_META_BYTES;

                C350_U32(m) = cp_slot[slot].frame + k;
                C350_U32(m + 4u) = 0;
                C350_U32(m + 8u) = c350_sector_track((int)C350_RING_READ_INDEX);
                C350_U32(m + 12u) = 0xFFFFFFFFu;
            }
        }
        cp_slot[slot].state = SL_READY;
        cue_points_loads++;
    } else if (cp_bg_cut) {
        cp_slot[slot].state = SL_EMPTY;
    } else {
        cue_points_lost++;
        cp_slot[slot].state = ++cp_slot[slot].tries >= 4u ? SL_BAD : SL_EMPTY;
    }
}

/* The ring is filled to the end of the track. */
static int cp_ring_ends(void)
{
    return c350_ring_sector_to_frame((int)cp_mod((s32)C350_RING_WRITE_INDEX - 1)) + 8u >= C350_TRACK_LENGTH;
}

static void cp_bg_cancel(void)
{
    if (CP_JOB_MARK == CP_MARK && CP_DEC_STATUS == 5u) {
        cp_bg_cut = 1;
        CP_DEC_STATUS = 2u;
    }
}

static void cp_bg_watch(void)
{
    if (CP_JOB_MARK != CP_MARK) {               /* stock took the reader (CUE, a search, a new track) */
        cp_bg_end();
    } else if (CP_MODE == cp_bg_mode && CP_SUB == cp_bg_sub) {
        /* Stock still waits. Only a job that runs may be told to stop: an idle
         * reader would keep the 2, and nobody would find it free again. */
        if (CP_DEC_STATUS == 5u && C350_TICK_MS - cp_bg_since > 5000u)
            CP_DEC_STATUS = 2u;
    } else if (CP_DEC_STATUS == 5u) {           /* begun: the wait is over, the decode goes on */
        if ((!cp_bg_now && CP_AHEAD < CP_AHEAD_STOP && !cp_ring_ends()) || C350_TICK_MS - cp_bg_since > 5000u)
            CP_DEC_STATUS = 2u;
    } else if (CP_DEC_STATUS == 1u) {
        CP_JOB_MARK = 0;
        cp_bg_end();
    }
}

/* Get cue i ready; now = the person waits for it. 1 = it can be reached now. */
static int cp_prepare(u32 i, u32 keep, int now)
{
    u32 frame = cp_cue_block(i) / C350_BLOCKS_PER_FRAME, n = cp_want(frame), s, at, need;
    int have = cp_find_slot(frame);

    if (n == 0)
        return 0;
    if (have >= 0 && cp_slot[have].state == SL_READY)
        return 1;
    if (have >= 0 && (cp_slot[have].state == SL_LOADING || cp_slot[have].state == SL_BAD))
        return 0;
    if (cp_bg) {
        if (now)
            cp_bg_cancel();                     /* another cue's: this one comes first */
        return cp_in_ring(frame, n, &at);
    }
    for (s = 0; s < CP_SLOTS; s++)
        if (cp_slot[s].state == SL_EMPTY || cp_slot[s].frame != keep)
            break;
    if (s == CP_SLOTS)
        s = 0;
    if (cp_slot[s].frame != frame)
        cp_slot[s].tries = 0;
    cp_slot[s].frame = frame;
    cp_slot[s].sectors = n;
    cp_slot[s].state = SL_EMPTY;
    if (cp_in_ring(frame, n, &at)) {
        cp_ring_copy(at, s, n, 0);
        cp_slot[s].state = SL_READY;
        cue_points_copies++;
        return 1;
    }
    need = !now ? CP_AHEAD_START : CP_AHEAD_STOCK + cp_drain + (cp_hold ? 8u : 20u);
    if ((CP_AHEAD < need && !cp_ring_ends()) || cp_ring_track() == 0)
        return 0;
    if ((now ? cp_take_reader() : cp_reader_idle()) && !CP_DONE)
        cp_bg_start(s, now);
    return 0;
}

/* ---- DjControlTask: jumping ---- */

/* The first beat of the grid after block `pos`, 0 when there is none nearby. */
static u32 cp_next_beat(u32 pos)
{
    u32 total = C350_GRID_BEAT_COUNT, first = (u32)C350_GRID_WINDOW_INDEX * 500u, lo = 0, hi, b;

    if (C350_GRID_WINDOW_OK == 0 || total <= first)
        return 0;
    hi = total - first;
    if (hi > 1000u)
        hi = 1000u;
    if (CP_BLK(C350_GRID_TIME_MS(0)) > pos + 1050u)
        return 0;
    while (lo < hi) {
        u32 mid = (lo + hi) >> 1;

        if (CP_BLK(C350_GRID_TIME_MS((int)mid)) > pos)
            hi = mid;
        else
            lo = mid + 1u;
    }
    if (lo >= total - first || lo >= 1000u)
        return 0;
    b = CP_BLK(C350_GRID_TIME_MS((int)lo));
    cp_due_ms = C350_GRID_TIME_MS((int)lo);
    return b - pos <= 1050u ? b : 0;            /* 2 s: slower than 30 BPM is no beat */
}

static void cp_finish(u32 phase)
{
    cp_phase = (u8)phase;
    cp_req = 0;
    cp_due = 0;
}

/* Where to land in block pos: as far behind cue i as pos is behind the beat it
 * waited for. In 1/40 blocks, where a millisecond is 21; what the landing is
 * rounded by goes into the next one, so jumps in a row stay on the beat. */
static s32 cp_round;

static u32 cp_landing(u32 i, u32 pos, s32 *left)
{
    u32 at;

    *left = 0;
    if (cp_due == 0)
        return cp_cue_block(i);
    at = cue_points_list[i].ms * 21u + pos * 40u + (u32)cp_round - cp_due_ms * 21u;
    *left = (s32)((at + 20u) % 40u) - 20;
    return (at + 20u) / 40u;
}

static int cp_slot_jump(u32 slot, u32 i)
{
    s32 left;
    u32 pos = c350_read_pos(), target = cp_landing(i, pos, &left);
    u32 n = cp_slot[slot].sectors, w, k, sr;
    u32 off = target / C350_BLOCKS_PER_FRAME - cp_slot[slot].frame;
    u32 ahead = cp_mod((s32)C350_RING_WRITE_INDEX - (s32)C350_RING_READ_INDEX);

    if (off + 20u > n || ahead + n + 64u > C350_PCM_RING_SLOTS)
        return 0;
    w = cp_mod((s32)C350_RING_WRITE_INDEX);
    /* give up the oldest audio first: the new audio goes there */
    if (cp_mod((s32)C350_RING_READ_INDEX - (s32)C350_RING_OLDEST) + ahead + n + 34u > C350_PCM_RING_SLOTS)
        C350_RING_OLDEST = (u16)cp_mod((s32)(w + n + 34u));
    cp_ring_copy(w, slot, n, 1);
    for (k = 0; k < 32u; k++)
        C350_U32(CP_RING_META + cp_mod((s32)(w + n + k)) * CP_META_BYTES) = 0xFFFFFFFFu;
    for (k = 0; k < n; k++)
        CP_SECTOR_BPM(cp_slot[slot].frame + k, cp_mod((s32)(w + k)));

    /* The copy took a moment, in which the music went on. */
    sr = c350_irq_save();
    pos = c350_read_pos();
    target = cp_landing(i, pos, &left);
    off = target / C350_BLOCKS_PER_FRAME - cp_slot[slot].frame;
    k = cp_mod((s32)(w + off));
    C350_RING_READ_INDEX = (u16)k;
    C350_PCM_READ_PTR = C350_PCM_RING_BASE + k * C350_PCM_SECTOR_BYTES +
                        target % C350_BLOCKS_PER_FRAME * C350_PCM_BLOCK_BYTES;
    C350_RING_WRITE_INDEX = (u16)cp_mod((s32)(w + n));
    C350_RING_OLDEST = (u16)w;
    CP_AHEAD = (u16)(n - off);
    CP_BEHIND = (u16)off;
    CP_RESEEK = 1u;
    C350_FN(0x0C01684E, void, (void))();        /* loop_divide_feed_reset, as c350_ring_jump */
    c350_irq_restore(sr);
    cp_round = left;
    cue_points_last_from = pos;
    cue_points_last_to = target;
    return 1;
}

/* Standing at the CUE point (CUED), PLAY always starts from there, whatever the
 * ring says. So the deck is made to play, and the jump follows in the next
 * passes; the sectors at the CUE point are silent for that moment and are put
 * back afterwards. */
static u8 cp_hushed;
static u32 cp_hush_at;

static void cp_hush_copy(int restore)
{
    u32 k;

    for (k = 0; k < CP_HUSH_SECTORS; k++) {
        u32 ring = C350_PCM_RING_BASE + cp_mod((s32)(cp_hush_at + k)) * C350_PCM_SECTOR_BYTES;
        u32 keep = CP_HUSH_PCM + k * C350_PCM_SECTOR_BYTES, i;

        if (restore) {
            CP_MEMCPY(ring, keep, C350_PCM_SECTOR_BYTES);
        } else {
            CP_MEMCPY(keep, ring, C350_PCM_SECTOR_BYTES);
            for (i = 0; i < C350_PCM_SECTOR_BYTES; i += 4u)
                C350_U32(ring + i) = 0;
        }
    }
}

static void cp_hush_on(void)
{
    cp_hush_at = C350_LOOP_IN_SECTOR;
    cp_hush_copy(0);
    cp_hushed = 1;
}

/* kept = 1: the ring still holds the audio around the CUE point. */
static void cp_hush_off(int kept)
{
    if (cp_hushed && kept)
        cp_hush_copy(1);
    cp_hushed = 0;
}

static void cp_jump_step(void)
{
    u32 i = (u32)cp_req - 1u, st = C350_PLAYER_STATE, frame, pos, sr, at, to;
    int ready, slot;
    s32 left;

    if (i >= cue_points_n) {
        cp_hush_off(1);
        cp_finish(PH_NONE);
        return;
    }
    if (C350_LOOP_ACTIVE || st == C350_STATE_LOOPING) {
        cp_finish(PH_LOOP);
        return;
    }
    if (st != C350_STATE_PLAYING && st != C350_STATE_PAUSED_CDJ && st != C350_STATE_CUED)
        return;                                 /* a search or a load: wait for it */
    if (cp_hushed && st != C350_STATE_PLAYING) {
        if (!cp_press_play) {                   /* the person pressed something else */
            cp_hush_off(1);
            cp_finish(PH_NONE);
        }
        return;
    }
    frame = cp_cue_block(i) / C350_BLOCKS_PER_FRAME;
    if (cp_want(frame) == 0) {
        cp_finish(PH_END);
        return;
    }
    ready = cp_prepare(i, 0xFFFFFFFFu, 1);
    slot = cp_find_slot(frame);
    if (slot >= 0 && cp_slot[slot].state == SL_BAD) {
        cp_finish(PH_NONE);
        return;
    }
    if (!ready) {
        cp_phase = PH_LOAD;
        cp_due = 0;
        return;
    }
    pos = c350_read_pos();
    if (st == C350_STATE_CUED) {
        cp_phase = PH_LOAD;
        cp_hush_on();
        cp_press_play = CP_PRESSES;
        return;
    }
    if (st == C350_STATE_PLAYING && !cp_hushed && c350_ui_quantize()) {
        if (cp_due == 0 || pos < cp_due_from || pos > cp_due + 100u) {
            cp_due_from = pos;
            cp_due = cp_next_beat(pos);
        }
        if (cp_due) {
            cp_phase = PH_BEAT;
            if (pos < cp_due)
                return;
        }
    }
    if (cp_in_ring(frame, cp_want(frame), &at)) {
        sr = c350_irq_save();
        pos = c350_read_pos();
        to = cp_landing(i, pos, &left);
        ready = c350_ring_jump(to);
        c350_irq_restore(sr);
        if (ready) {
            cp_round = left;
            cue_points_last_from = pos;
            cue_points_last_to = to;
            cp_hush_off(1);
            cue_points_ring_jumps++;
            goto done;
        }
    }
    if (slot < 0 || cp_slot[slot].state != SL_READY)
        return;
    if (cp_bg) {                                /* the neighbour's decode: this comes first */
        cp_bg_cancel();
        return;
    }
    if (!cp_take_reader())                      /* stop the read-ahead of the old place */
        return;
    if (!cp_slot_jump((u32)slot, i))
        return;
    cp_hush_off(0);                             /* the ring's old audio is given up */
    cue_points_slot_jumps++;
done:
    cue_points_last_due = cp_due;
    cue_points_last_tick = C350_TICK_MS;
    if (st == C350_STATE_PAUSED_CDJ)
        cp_press_play = CP_PRESSES;
    cp_finish(PH_DONE);
}

static void cp_forget(void)
{
    u32 s;

    cp_let_go();
    cp_drain = CP_DRAIN_FIRST;
    cp_hushed = 0;                              /* another track fills the ring anew */
    cp_press_play = 0;                          /* and doesn't start by itself */
    cue_points_n = 0;
    cue_points_ready = 0;
    cp_finish(PH_NONE);
    cp_sel = 0;
    cp_dir = 1;
    for (s = 0; s < CP_SLOTS; s++) {
        cp_slot[s].state = SL_EMPTY;
        cp_slot[s].tries = 0;
        cp_slot[s].frame = 0xFFFFFFFFu;
    }
    cp_gen++;
}

/* Pool 0x0C015820: every pass of DjControlTask on USB. */
int cue_points_tick(u32 ctx, u32 id)
{
    int r = CP_GRID_LOAD(ctx, id);
    u32 key, i, j, n, at, ready, st = C350_PLAYER_STATE;
    int now;

    if (!cue_points_on)
        return r;
    key = cp_track_key(ctx, id);
    if (key != cp_key) {
        cp_close();
        cp_forget();
        cp_rd = RD_IDLE;
        cp_key = key;
        if (key)
            cp_read_start(ctx);
    }
    if (cp_rd != RD_IDLE) {
        cp_read_step();
        return r;
    }
    if (cp_bg)
        cp_bg_watch();
    n = cue_points_n;
    if (n == 0)
        return r;
    cp_hold_used = 0;
    if (cp_req) {
        cp_jump_step();
    } else {
        i = cp_sel;
        j = i + (u32)(s32)cp_dir;
        if (i != cp_rest) {
            cp_rest = i;
            cp_rest_at = C350_TICK_MS;
        }
        now = cp_open && C350_TICK_MS - cp_rest_at >= CP_SETTLE_MS && !C350_LOOP_ACTIVE &&
            (st == C350_STATE_PLAYING || st == C350_STATE_PAUSED_CDJ || st == C350_STATE_CUED);
        if (i < n) {
            u32 f = cp_cue_block(i) / C350_BLOCKS_PER_FRAME;

            (void)cp_prepare(i, 0xFFFFFFFFu, now);
            at = (u32)cp_find_slot(f);
            if (j < n && at < CP_SLOTS && (cp_slot[at].state == SL_READY || cp_slot[at].state == SL_BAD))
                (void)cp_prepare(j, f, 0);
        }
    }
    if (cp_hold && !cp_hold_used)
        cp_let_go();                            /* the person let go of BPM LOCK */
    ready = 0;
    for (i = 0; i < n; i++) {
        u32 f = cp_cue_block(i) / C350_BLOCKS_PER_FRAME;
        int s = cp_find_slot(f);

        if ((s >= 0 && cp_slot[s].state == SL_READY) || (cp_want(f) && cp_in_ring(f, cp_want(f), &at)))
            ready |= 1u << i;
    }
    cue_points_ready = ready;
    return r;
}

/* ---- Key task: the knob and the display ---- */
#define CP_AFTER_MS         1200u
#define CP_PRESS_MS         100u

static u8 cp_used;              /* this hold of BPM LOCK was for a cue: no tap */
static u8 cp_held;
static u8 cp_push_down;         /* the push was ours: hide it until it is released */
static u32 cp_until;
static u32 cp_seen_gen;
static char cp_row1[C350_UI_ROW_CHARS + 1], cp_row2[C350_UI_ROW_CHARS + 1];

static u32 cp_put(char *row, u32 at, const char *t)
{
    while (*t && at < C350_UI_ROW_CHARS)
        row[at++] = *t++;
    return at;
}

static u32 cp_put_num(char *row, u32 at, u32 v)
{
    char d[6];
    u32 n = 0;

    do {
        d[n++] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v && n < 5u);
    while (n && at < C350_UI_ROW_CHARS)
        row[at++] = d[--n];
    return at;
}

/* "A 1/8  READY" over "1:02 Drop" */
static void cp_rows(void)
{
    u32 n = cue_points_n, i = cp_phase != PH_NONE ? cp_phase_cue : cp_sel, k, s;
    const cp_cue_t *c;
    const char *state;

    for (k = 0; k < C350_UI_ROW_CHARS; k++) {
        cp_row1[k] = cp_row2[k] = ' ';
    }
    if (n == 0 || i >= n) {
        cp_put(cp_row1, 0, "CUE POINTS");
        cp_put(cp_row2, 0, cp_rd != RD_IDLE ? "READING" : "NONE ON TRACK");
        return;
    }
    c = &cue_points_list[i];
    cp_row1[0] = c->letter;
    k = cp_put_num(cp_row1, 2, i + 1u);
    k = cp_put(cp_row1, k, "/");
    (void)cp_put_num(cp_row1, k, n);
    switch (cp_phase) {
    case PH_LOAD: state = "  LOAD"; break;
    case PH_BEAT: state = "  BEAT"; break;
    case PH_DONE: state = "  PLAY"; break;
    case PH_LOOP: state = "  LOOP"; break;
    case PH_END:  state = "   END"; break;
    default:      state = cue_points_ready >> i & 1u ? " READY" : "  LOAD"; break;
    }
    cp_put(cp_row1, 6, state);
    s = c->ms / 1000u;
    k = cp_put_num(cp_row2, 0, s / 60u);
    k = cp_put(cp_row2, k, ":");
    k = cp_put_num(cp_row2, k, s % 60u / 10u);
    k = cp_put_num(cp_row2, k, s % 10u);
    cp_put(cp_row2, k + 1u, c->name[0] ? c->name : c->letter == 'M' ? "MEMORY" : "HOT CUE");
}

/* The display pass (c350_ui_panel_pack): 1 = the list is open and has both rows. */
int c350_cue_points_rows(char *row1, char *row2)
{
    if (!cp_open)
        return 0;
    c350_ui_copy(row1, cp_row1);
    c350_ui_copy(row2, cp_row2);
    return 1;
}

/* Called by c350_ui_keys after the other mods' keys. */
void c350_cue_points_keys(void)
{
    u32 held = CP_RAW_W7 & 1u, now = C350_TICK_MS;
    s32 turn;

    if (!cue_points_on)
        return;
    if (cp_seen_gen != cp_gen) {                /* another track: close the list */
        cp_seen_gen = cp_gen;
        cp_phase = PH_NONE;
    }
    /* From a standstill: press PLAY, and again if the deck ignored it. The
     * words keep a pressed key for several passes, and each pass with PREV clear
     * is another press (play, pause, play): take it back on the next pass. */
    if (cp_play_down) {
        cp_play_down = 0;
        C350_KEY_K0 = (u16)(C350_KEY_K0 & ~CP_K0_PLAY);
        C350_KEY_PREV_K0 = (u16)(C350_KEY_PREV_K0 & ~CP_K0_PLAY);
    } else if (cp_press_play) {
        if ((C350_PLAYER_STATE != C350_STATE_PAUSED_CDJ && C350_PLAYER_STATE != C350_STATE_CUED) ||
            (C350_KEY_K0 & (CP_K0_PLAY | CP_K0_CUE))) {
            cp_press_play = 0;                  /* it plays, or the person took over */
        } else if (now - cp_pressed >= CP_PRESS_MS) {
            cp_pressed = now;
            cp_press_play--;
            cp_play_down = 1;
            C350_KEY_K0 = (u16)(C350_KEY_K0 | CP_K0_PLAY);
            C350_KEY_PREV_K0 = (u16)(C350_KEY_PREV_K0 & ~CP_K0_PLAY);
        }
    }
    if (held && C350_IS_USB_MODE == 1u && CP_UTILITY_LEVEL <= 1u) {
        turn = (s32)(s16)(u16)(CP_KNOB - CP_KNOB_SEEN);
        CP_KNOB_SEEN = CP_KNOB;                 /* the lists and the BPM stay as they are */
        if (turn) {
            cp_used = 1;
            if (!cp_req)
                cp_phase = PH_NONE;
            if (!cp_open) {
                cp_open = 1;                    /* the first click only shows where we are */
                turn -= turn > 0 ? 1 : -1;
            }
            if (turn && cue_points_n) {
                s32 to = (s32)cp_sel + turn;

                if (to < 0)
                    to = 0;
                if (to >= (s32)cue_points_n)
                    to = (s32)cue_points_n - 1;
                cp_sel = (u8)to;
                cp_dir = turn > 0 ? 1 : -1;
            }
        }
        if ((CP_RAW_W6 & CP_PUSH_BIT) && !cp_push_down) {
            cp_push_down = 1;
            cp_used = 1;
            cp_open = 1;
            if (cue_points_n) {
                cp_phase_cue = cp_sel;
                cp_phase = cue_points_ready >> cp_sel & 1u ? PH_NONE : PH_LOAD;
                cp_req = (u8)(cp_sel + 1u);
            }
        }
    }
    if (cp_push_down) {
        if (!(CP_RAW_W6 & CP_PUSH_BIT))
            cp_push_down = 0;
        CP_PUSH = (u16)(CP_PUSH & ~CP_PUSH_BIT);
        CP_PUSH_SEEN = (u16)(CP_PUSH_SEEN & ~CP_PUSH_BIT);
    }
    if (held) {
        cp_held = 1;
        cp_until = now;
    } else {
        if (cp_used)                            /* beat_jump replays a tap one pass after the release */
            C350_KEY_K2 = (u16)(C350_KEY_K2 & ~C350_K2_BPM_LOCK);
        if (!cp_held)
            cp_used = 0;
        cp_held = 0;
    }
    if (!cp_open)
        return;
    if (cp_req)
        cp_until = now + CP_AFTER_MS;           /* a push goes on after the key is let go */
    if (!held && (s32)(now - cp_until) >= 0) {
        cp_open = 0;
        cp_phase = PH_NONE;
        return;
    }
    cp_rows();
}

/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * beat_jump (CDJ-350 MAIN 1.14): BPM LOCK (K2.2) acts as shift key:
 *   BPM LOCK + SEARCH + / -       Beat Jump +N / -N (or Loop Move when looping)
 *   BPM LOCK + LOOP DIVIDE + / -  Jump size up / down (1/2/4/8/16/32 beats)
 *   BPM LOCK + LOOP IN            Quantize off / on (quant_loops, not saved)
 *   BPM LOCK + BACK               Next list filter (browse: OFF / BPM / KEY / BOTH)
 *   BPM LOCK tap (no combo)       Replays press edge to stock BPM LOCK
 *   UTILITY > JUMP SIZE           View / cycle jump size on the FL display
 */
#include "c350.h"
#include "c350_ui.h"

#define BJ_BPM_CLAMP_STOCK  1800u
#define BJ_BPM_CLAMP_BPM999 9990u
#define BJ_WRITE_MARGIN     8u

#define BJ_WHY_STATE   1u
#define BJ_WHY_LOOP    2u
#define BJ_WHY_GRID    3u
#define BJ_WHY_RANGE   4u
#define BJ_WHY_FAR     5u

volatile u32 beat_jump_on = 1;
volatile u32 beat_jump_size = 4u;
volatile u32 beat_jump_presses;
volatile u32 beat_jump_jumps;
volatile u32 beat_jump_loop_moves;
volatile u32 beat_jump_refused;
volatile u32 beat_jump_last_from;
volatile u32 beat_jump_last_to;
volatile s32 beat_jump_last_beats;
volatile u32 beat_jump_last_why;

static u8 bj_shift_held;
static u8 bj_shift_used;
static u8 bj_replay_tap;
static u16 bj_taken_w7, bj_taken_w8;    /* combo keys stock must not see until they are up */

static u32 bj_index(u32 n)
{
    u32 i = 0;

    while (n > 1u && i < 5u) {
        n >>= 1;
        i++;
    }
    return i;
}

static const char *const bj_size_labels[] = {"1", "2", "4", "8", "16", "32"};
static const char *const bj_msg_fwd[] = {
    "BJUMP +1", "BJUMP +2", "BJUMP +4", "BJUMP +8", "BJUMP +16", "BJUMP +32",
};
static const char *const bj_msg_back[] = {
    "BJUMP -1", "BJUMP -2", "BJUMP -4", "BJUMP -8", "BJUMP -16", "BJUMP -32",
};
static const char *const bj_msg_lmove_fwd[] = {
    "LMOVE +1", "LMOVE +2", "LMOVE +4", "LMOVE +8", "LMOVE +16", "LMOVE +32",
};
static const char *const bj_msg_lmove_back[] = {
    "LMOVE -1", "LMOVE -2", "LMOVE -4", "LMOVE -8", "LMOVE -16", "LMOVE -32",
};
static const char *const bj_msg_size[] = {
    "JUMP SIZE 1", "JUMP SIZE 2", "JUMP SIZE 4", "JUMP SIZE 8", "JUMP SIZE 16", "JUMP SIZE 32",
};

static const char *bj_util_value(void)
{
    if (!beat_jump_on)
        return 0;
    return bj_size_labels[bj_index(beat_jump_size)];
}

static void bj_util_select(void)
{
    u32 s = beat_jump_size;

    s = s >= 32u ? 1u : s << 1;
    beat_jump_size = s;
    c350_ui_flash(bj_msg_size[bj_index(s)]);
}

static const c350_ui_utility_item bj_size_item = {
    20u, "JUMP SIZE", bj_util_value, bj_util_select,
};
C350_UI_UTILITY_ITEM(bj_size_item);

static void bj_refuse(u32 why)
{
    static const char *const msg[] = {
        "BJ: PLAY ONLY", "BJ: LOOP ERR", "BJ: NO GRID",
        "BJ: OUT GRID", "BJ: FAR",
    };

    beat_jump_refused++;
    beat_jump_last_why = why;
    c350_ui_flash(msg[why - 1u]);
}

static u32 bj_window_n(void)
{
    u32 total = C350_GRID_BEAT_COUNT;
    u32 first = (u32)C350_GRID_WINDOW_INDEX * 500u;
    u32 n;

    if (total <= first)
        return 0;
    n = total - first;
    return n > 1000u ? 1000u : n;
}

static int bj_grid_ok(int i, u32 n)
{
    u32 base = C350_BPM_BASE_TENTHS;
    int j;

    if (C350_IS_USB_MODE != 1u || n == 0 || C350_GRID_WINDOW_OK == 0 || base == 0)
        return 0;
    for (j = i - 8; j <= i + 8; j++) {
        u32 t;
        if (j < 0 || (u32)j >= n)
            continue;
        t = (C350_GRID_BPM100(j) + 5u) / 10u;
        if (t == base || (t > base && (base == BJ_BPM_CLAMP_STOCK || base == BJ_BPM_CLAMP_BPM999)))
            return 1;
    }
    return 0;
}

static int bj_beat_at(u32 ms, u32 n)
{
    u32 lo, hi;

    if (ms < C350_GRID_TIME_MS(0))
        return -1;
    lo = 0;
    hi = n - 1u;
    if (ms >= C350_GRID_TIME_MS((int)hi))
        return (int)hi;
    while (hi - lo > 1u) {
        u32 mid = (lo + hi) >> 1;
        if (C350_GRID_TIME_MS((int)mid) <= ms)
            lo = mid;
        else
            hi = mid;
    }
    return (int)lo;
}

/* What the last jump was rounded by: the exact place less the block, in 1/40
 * blocks. Added to the next jump, so that jumps in a row stay on the beat. */
static s32 bj_left;

/* The block `beats` beats from block pos. left: see bj_left. In 1/40 blocks a
 * millisecond is 21 and a beat 126000000 / BPMx100. */
static u32 bj_target(u32 pos, int beats, u32 *target, s32 *left)
{
    u32 n = bj_window_n(), here = pos * 40u + (u32)*left, ms = (here + 10u) / 21u, t0, t1, f, tj, dj, want, bpm, exact, d;
    int i, j, k;

    if (n < 2u)
        return BJ_WHY_GRID;
    i = bj_beat_at(ms, n);
    if (i < 0 || (u32)i + 1u >= n || !bj_grid_ok(i, n))
        return BJ_WHY_GRID;
    t0 = C350_GRID_TIME_MS(i);
    t1 = C350_GRID_TIME_MS(i + 1);
    if (t1 <= t0)
        return BJ_WHY_GRID;
    d = (t1 - t0) * 21u;
    f = here > t0 * 21u ? here - t0 * 21u : 0u;
    if (f > d)
        f = d;
    if (d > 65535u)                  /* below 20 BPM: no grid that a jump can use */
        return BJ_WHY_GRID;
    f = ((f << 16) - f) / d;         /* below 65536 */
    j = i + beats;
    if (j < 0 || (u32)j + 1u >= n)
        return BJ_WHY_RANGE;
    tj = C350_GRID_TIME_MS(j);
    dj = C350_GRID_TIME_MS(j + 1) - tj;
    if (dj * 21u > 65535u)
        return BJ_WHY_GRID;
    want = tj * 21u + ((f * (dj * 21u) + 0x8000u) >> 16);
    /* The grid's times are whole milliseconds. At one tempo the beats are exact. */
    bpm = C350_GRID_BPM100(i);
    for (k = i < j ? i : j; k <= (i < j ? j : i) && C350_GRID_BPM100(k) == bpm; k++)
        ;
    if (bpm != 0 && k > i && k > j) {
        exact = ((u32)(beats < 0 ? -beats : beats) * 126000000u + bpm / 2u) / bpm;
        exact = beats < 0 ? here - exact : here + exact;
        d = exact > want ? exact - want : want - exact;
        if (d <= 42u)                /* within 2 ms: the same place */
            want = exact;
    }
    *target = (want + 20u) / 40u;
    *left = (s32)(want - *target * 40u);
    return 0;
}

static void bj_write_rec(u32 rec, u32 frame, u16 track, const u16 *msf, u16 sector)
{
    C350_U32(rec) = frame;
    C350_U16(rec + 6) = track;
    C350_U16(rec + 8) = msf[0];
    C350_U16(rec + 10) = msf[1];
    C350_U16(rec + 12) = msf[2];
    C350_U16(rec + 16) = sector;
}

/* quant_loops.c */
int quant_loops_loop_at(u32 in, u32 out, int beats, u32 *new_in, u32 *new_out) __attribute__((weak, noinline));
int quant_loops_loop_at(u32 in, u32 out, int beats, u32 *new_in, u32 *new_out)
{
    (void)in; (void)out; (void)beats; (void)new_in; (void)new_out;
    return 0;
}
void quant_loops_shift(int by) __attribute__((weak, noinline));
void quant_loops_shift(int by) { (void)by; }

static void bj_loop_move(int dir, u32 n, u32 k)
{
    u32 in = C350_LOOP_IN_FRAME;
    u32 out = C350_LOOP_OUT_REQUEST > in ? C350_LOOP_OUT_REQUEST : C350_LOOP_OUT_RECORD;
    u32 t, why, pos, sr, in_s, out_s, in1_s, out1_s, cur, to;
    s32 none = 0, left = bj_left;
    s32 d, d_out, in1;
    u32 in_at, out_at;
    int beats = dir > 0 ? (int)n : -(int)n;
    u16 tin, tout, msf_in[3], msf_out[3];

    if (out <= in || C350_AUDIO_LOOP_PLAYING != 1u || C350_AUDIO_CD_MODE != 0u) {
        bj_refuse(BJ_WHY_LOOP);
        return;
    }
    why = bj_target(in * C350_BLOCKS_PER_FRAME, beats, &t, &none);
    if (why) {
        bj_refuse(why);
        return;
    }
    in1 = (s32)((t + C350_BLOCKS_PER_FRAME / 2u) / C350_BLOCKS_PER_FRAME);
    d = d_out = in1 - (s32)in;
    if (quant_loops_loop_at(in, out, beats, &in_at, &out_at)) {
        in1 = (s32)in_at;
        d = in1 - (s32)in;
        d_out = (s32)out_at - (s32)out;
    }
    if (in1 <= 0 || d == 0 || out + (u32)d_out >= C350_TRACK_LENGTH) {
        bj_refuse(BJ_WHY_RANGE);
        return;
    }
    c350_frame_msf((u32)in1, &tin, msf_in, 0);
    c350_frame_msf(out + (u32)d_out, &tout, msf_out, 0);

    sr = c350_irq_save();
    in_s = C350_LOOP_IN_SECTOR;
    out_s = C350_LOOP_OUT_SECTOR_A;
    in1_s = (u32)c350_ring_add((int)in_s, (int)d);
    out1_s = (u32)c350_ring_add((int)out_s, (int)d_out);
    pos = c350_read_pos();
    cur = C350_RING_READ_INDEX;
    if (c350_ring_sector_to_frame((int)in1_s) != (u32)in1 ||
        c350_ring_sector_to_frame((int)out1_s) != out + (u32)d_out ||
        c350_sector_track((int)in1_s) != c350_sector_track((int)cur) ||
        c350_sector_track((int)out1_s) != c350_sector_track((int)cur)) {
        c350_irq_restore(sr);
        bj_refuse(BJ_WHY_FAR);
        return;
    }
    /* The loop moves by whole frames (13 ms), the play by the exact beats. */
    if (bj_target(pos, beats, &to, &left))
        to = pos + (u32)(d * (s32)C350_BLOCKS_PER_FRAME);
    if (!c350_ring_jump(to)) {
        c350_irq_restore(sr);
        bj_refuse(BJ_WHY_FAR);
        return;
    }
    quant_loops_shift((int)(to - pos));
    bj_write_rec(0x0C7E4D4Cu, (u32)in1, tin, msf_in, (u16)in1_s);
    bj_write_rec(C350_LOOP_OUT_A, out + (u32)d_out, tout, msf_out, (u16)out1_s);
    bj_write_rec(C350_LOOP_OUT_B, out + (u32)d_out, tout, msf_out, (u16)out1_s);
    C350_LOOP_OUT_REQUEST = out + (u32)d_out;
    C350_LOOP_OUT_CMD = out + (u32)d_out;
    C350_LOOP_D1C0 = out + (u32)d_out;
    c350_irq_restore(sr);

    (void)BJ_WRITE_MARGIN;
    bj_left = left;
    beat_jump_last_beats = beats;
    beat_jump_loop_moves++;
    beat_jump_last_why = 0;
    c350_ui_flash(dir > 0 ? bj_msg_lmove_fwd[k] : bj_msg_lmove_back[k]);
}

static void bj_do(int dir)
{
    u32 n = beat_jump_size, k = bj_index(n), pos, target, why;
    int beats = dir > 0 ? (int)n : -(int)n;
    s32 left = bj_left;

    beat_jump_presses++;
    if (C350_IS_USB_MODE != 1u) {
        bj_refuse(BJ_WHY_STATE);
        return;
    }
    if (C350_LOOP_ACTIVE != 0u || C350_PLAYER_STATE == C350_STATE_LOOPING) {
        bj_loop_move(dir, n, k);
        return;
    }
    if (C350_PLAYER_STATE != C350_STATE_PLAYING) {
        bj_refuse(BJ_WHY_STATE);
        return;
    }
    pos = c350_read_pos();
    why = bj_target(pos, beats, &target, &left);
    if (why) {
        bj_refuse(why);
        return;
    }
    if (target / C350_BLOCKS_PER_FRAME >= C350_TRACK_LENGTH) {
        bj_refuse(BJ_WHY_RANGE);
        return;
    }
    beat_jump_last_from = pos;
    beat_jump_last_to = target;
    beat_jump_last_beats = beats;
    if (!c350_ring_jump(target)) {
        bj_refuse(BJ_WHY_FAR);
        return;
    }
    bj_left = left;
    beat_jump_jumps++;
    beat_jump_last_why = 0;
    c350_ui_flash(dir > 0 ? bj_msg_fwd[k] : bj_msg_back[k]);
}

#define BJ_RAW_W7           C350_U16(0x0CD484A2)  /* 0x4000=DIV-, 0x8000=DIV+, 0x0001=BPM LOCK */
#define BJ_RAW_W8           C350_U16(0x0CD484A4)  /* 0x0800=SEARCH-, 0x1000=SEARCH+ */
#define BJ_W7_LOOP_IN       0x0800u
#define BJ_W7_KEYS          (0xC000u | BJ_W7_LOOP_IN)
#define BJ_W8_KEYS          0x1800u

/* The K0 bits of these panel keys. */
static u16 bj_k0(u16 w7, u16 w8)
{
    u16 k = 0;

    if (w7 & 0x8000u)
        k |= C350_K0_LOOP_DIV_PLUS;
    if (w7 & 0x4000u)
        k |= C350_K0_LOOP_DIV_MINUS;
    if (w7 & BJ_W7_LOOP_IN)
        k |= C350_K0_LOOP_IN;
    if (w8 & 0x1000u)
        k |= C350_K0_SEARCH_FWD;
    if (w8 & 0x0800u)
        k |= C350_K0_SEARCH_REV;
    return k;
}

#define BJ_RAW_W9           C350_U16(0x0CD484A6)  /* 0x0200=BACK */
#define BJ_W9_BACK          0x0200u

static u16 bj_prev_w7;
static u16 bj_prev_w8;
static u16 bj_prev_w9;
static u8 bj_back_used;         /* BACK went to a combo: hide it until it is released */

/* browse.c: the next list filter (the message to show, 0 if none), and a message that came up while a list was built. */
const char *c350_browse_next_filter(void) __attribute__((weak, noinline));
const char *c350_browse_next_filter(void) { return 0; }
const char *c350_browse_message(void) __attribute__((weak, noinline));
const char *c350_browse_message(void) { return 0; }

int c350_beat_jump_keys(void)
{
    u16 w7 = BJ_RAW_W7, w8 = BJ_RAW_W8;
    u16 w9 = BJ_RAW_W9, p9 = bj_prev_w9;
    u16 p7 = bj_prev_w7, p8 = bj_prev_w8;
    const char *late;

    bj_prev_w7 = w7;
    bj_prev_w8 = w8;
    bj_prev_w9 = w9;

    if (C350_PLAYER_STATE != C350_STATE_PLAYING && C350_PLAYER_STATE != C350_STATE_LOOPING)
        bj_left = 0;                 /* paused or cued: a new start */
    if (!beat_jump_on)
        return 0;

    if (w7 & 0x0001u) {
        bj_taken_w7 |= w7 & BJ_W7_KEYS;
        bj_taken_w8 |= w8 & BJ_W8_KEYS;
    }
    bj_taken_w7 &= w7;
    bj_taken_w8 &= w8;
    C350_KEY_K0 = (u16)(C350_KEY_K0 & ~bj_k0(bj_taken_w7, bj_taken_w8));
    if (bj_back_used) {
        if (w9 & BJ_W9_BACK)
            C350_KEY_K1 = (u16)(C350_KEY_K1 & ~C350_K1_BACK);
        else
            bj_back_used = 0;
    }
    late = c350_browse_message();
    if (late)
        c350_ui_flash(late);

    if (bj_replay_tap) {
        bj_replay_tap = 0;
        C350_KEY_K2 = (u16)(C350_KEY_K2 | C350_K2_BPM_LOCK);
        C350_KEY_PREV_K2 = (u16)(C350_KEY_PREV_K2 & ~C350_K2_BPM_LOCK);
        return 0;
    }

    if (w7 & 0x0001u) {
        C350_KEY_K2 = (u16)(C350_KEY_K2 & ~C350_K2_BPM_LOCK);
        if (!bj_shift_held) {
            bj_shift_held = 1u;
            bj_shift_used = 0;
        }
        if ((w9 & BJ_W9_BACK) && !(p9 & BJ_W9_BACK)) {
            const char *msg = c350_browse_next_filter();

            if (msg) {
                bj_shift_used = 1u;
                bj_back_used = 1u;
                C350_KEY_K1 = (u16)(C350_KEY_K1 & ~C350_K1_BACK);
                c350_ui_flash(msg);
            }
        } else if ((w8 & 0x1000u) && !(p8 & 0x1000u)) {
            bj_shift_used = 1u;
            bj_do(1);
        } else if ((w8 & 0x0800u) && !(p8 & 0x0800u)) {
            bj_shift_used = 1u;
            bj_do(-1);
        } else if ((w7 & 0x8000u) && !(p7 & 0x8000u)) {
            bj_shift_used = 1u;
            beat_jump_size = beat_jump_size >= 32u ? 32u : beat_jump_size << 1;
            c350_ui_flash(bj_msg_size[bj_index(beat_jump_size)]);
        } else if ((w7 & 0x4000u) && !(p7 & 0x4000u)) {
            bj_shift_used = 1u;
            beat_jump_size = beat_jump_size <= 1u ? 1u : beat_jump_size >> 1;
            c350_ui_flash(bj_msg_size[bj_index(beat_jump_size)]);
        } else if ((w7 & BJ_W7_LOOP_IN) && !(p7 & BJ_W7_LOOP_IN)) {
            bj_shift_used = 1u;
            c350_quick_quantize();
        }
        return 1;
    } else if (bj_shift_held) {
        bj_shift_held = 0;
        if (!bj_shift_used && !c350_bpm_lock_taken())
            bj_replay_tap = 1u;  /* plain tap: pass through to stock BPM LOCK */
        bj_shift_used = 0;
    }
    return 0;
}

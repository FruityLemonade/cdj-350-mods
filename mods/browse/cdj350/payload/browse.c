/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * browse (CDJ-350 MAIN 1.14): played markers and BPM / key order of every
 * USB track list (TRACK, playlists, an album's tracks, ...) in the
 * rekordbox USB browser (see ../patch.py and docs/cdj350.md, "Browse").
 *
 * The rekordbox DB client is the same library as the CDJ-850's, so the
 * played table and the sort hooks follow mods/browse/cdj850/payload/browse.c.
 * With track_list a track title shows what the list is sorted by ("128 Title",
 * "8A Title"). On the USB link a '=' comes first when its key mixes with the
 * track on the master deck.
 * What differs on the CDJ-350: the played time counts in the 1 ms key tick
 * (no display-pass hook), the sort order is a UTILITY item (SORT DEFAULT /
 * BPM / KEY, saved; the CDJ-350's MENU key is DISPLAY), and the sort hooks
 * a span inside finish_results (called with bsr, not through a pool word).
 */
#include "c350_ui.h"

#define PLAYED_MS       60000u      /* counted in steps of PLAYED_STEP */
#define HISTORY_SIZE    1024u
#define TITLE_WORDS     128
#define DB_ID_COL       0u
#define DB_BPM_COL      8u
#define DB_KEY_COL      0x14u
#define DB_USB_DRIVE    3u
#define DB_USB_TRACKS   0x0301u                 /* drive 3, rekordbox DB kind 1 */
/* selection byte 2: 1 the list on the display, 3 and 4 the player's own copy
 * of the list a track was loaded from */
#define IN_BROWSER(sel) (((sel) >> 16 & 0xFFu) == 1u)
#define PLAYER_LIST(sel) (((sel) >> 16 & 0xFFu) == 3u || ((sel) >> 16 & 0xFFu) == 4u)
#define CACHE_TITLE_OFF 0x14u                   /* UTF-16 title after a cache entry's track id */
#define DB_REQUEST_SPARE_ARG 7u                 /* menu cache key word, zero in USB browse requests */
#define PLAYED_STAR     0x0526u                 /* the display's filled star (0x84) as a title has it */
#define DB_ITEM_TRACK   0x04u

/* finish_results' results object and its 0x14-byte rows (as the CDJ-850's) */
#define RESULTS_COUNT(r)     C350_U16((r) + 2)
#define RESULTS_REQUEST(r)   C350_U16((r) + 0xA)
#define RESULTS_ARG(r, n)    C350_U32((r) + 0xC + 4 * (n))     /* argument words 1..7 */
#define RESULTS_SELECTION(r) C350_U32((r) + 0xC)
#define RESULTS_INDEX(r)     C350_U32((r) + 0x2C)  /* u16 row numbers in display order */
#define RESULTS_ROWS(r)      C350_U32((r) + 0x44)
#define RESULTS_NUMBERED(r)  C350_U8((r) + 7)      /* finish_results numbers the rows (+0x0A) */
#define RESULTS_MAGIC_OFF    0x48u
#define RESULTS_MAGIC        0xAFD837B9u           /* checked by finish_results (0x0C0AFCEC) */
#define ROW_SIZE             0x14u
#define ROW_ID(row)          C350_U32(row)          /* content ID of a track row */
#define ROW_TYPE(row)        C350_U8((row) + 0x0C)  /* item type, 4 = track */

#define TICK_MS         C350_U32(0x0CD2DCC0)    /* +1 per 1 ms tick */
#define VIEW_SHOWN      C350_U8(0x0CD48534)     /* 1: the track view shows 0x0CD48546 */
#define VIEW_TRACK_A    C350_S16(0x0CD48546)
#define VIEW_TRACK_B    C350_S16(0x0C9B8162)

#define STOCK_KEYS_TICK     C350_FN(0x0C0C6EBC, void, (void))
#define STOCK_ADD_ITEM      C350_FN(0x0C02B900, int, (u32, u32, u32, u32))
#define STOCK_SORT_MENU     C350_FN(0x0C06CC04, void, (u32))
#define STOCK_UNMOUNT       C350_FN(0x0C04CA9C, int, (u32, u32))
#define STOCK_MENU_CACHE    C350_FN(0x0C0B083C, int, (u32, u32, u32, volatile u32 *))
#define STOCK_TRACK_QUERY   C350_FN(0x0C073C68, u32, (u32, u32, u32, u32, u32, u32))
#define STOCK_MEMCMP        C350_FN(0x0C0FA384, int, (const void *, const void *, u32))
#define STOCK_BROWSE_REDRAW C350_FN(0x0C036902, void, (void))  /* display side: cmd 3 / 0, current level */
#define BROWSE_VIEW         C350_U8(0x0CD48BE1)                 /* 1 = browsing, 0 = playback screen */
#define BROWSE_UI_STATE     C350_U32(0x0C9998F0)                /* 4 idle, 2 waiting for a reply */
#define STOCK_CURSOR_NEXT   C350_FN(0x0C107712, u32, (u32, u32 *))
#define STOCK_ROW_COLUMN    C350_FN(0x0C107786, u32 *, (u32, u32, u8 *))
#define STOCK_CURSOR_CLOSE  C350_FN(0x0C10753C, int, (u32))
#define STOCK_MALLOC        C350_FN(0x0C07F49C, void *, (u32))   /* edbmalloc */
#define STOCK_FREE          C350_FN(0x0C07F508, void, (void *))  /* edbfree, NULL ok */

volatile u32 browse_on = 1;

/* track_list.c: 1 when that mod is in the build. Without it the titles only
 * get the '*' and KEY sorts by key ID. */
int track_list_on(void) __attribute__((weak, noinline));
int track_list_on(void) { return 0; }

/* info_order.c; without that mod no key shows and KEY sorts by key ID. */
const u8 *info_order_track_key(u32 id) __attribute__((weak, noinline));
const u8 *info_order_track_key(u32 id) { (void)id; return 0; }
void info_order_key_ascii(const volatile u16 *t, u8 *out) __attribute__((weak, noinline));
void info_order_key_ascii(const volatile u16 *t, u8 *out) { (void)t; out[0] = 0; }
int info_order_camelot(const u8 *t, int *minor) __attribute__((weak, noinline));
int info_order_camelot(const u8 *t, int *minor) { (void)t; (void)minor; return 0; }
int info_order_camelot_shift(int number, int semitones) __attribute__((weak, noinline));
int info_order_camelot_shift(int number, int semitones) { (void)semitones; return number; }
int info_order_semitones(s32 pitch) __attribute__((weak, noinline));
int info_order_semitones(s32 pitch) { (void)pitch; return 0; }

/* usbb_link's link.c */
extern u32 usbb_master_key(void) __attribute__((weak));
extern u32 usbb_sync_bpm(void) __attribute__((weak));
extern int usbb_sync_pitch(u32 bpm100, s32 *pitch) __attribute__((weak));
extern int usbb_shared_mark_played(u32 id) __attribute__((weak));
extern int usbb_shared_was_played(u32 id) __attribute__((weak));
extern u32 usbb_shared_played_revision(void) __attribute__((weak));

struct played_track {
    u32 id;
    u32 elapsed;
};

/* The 1 ms tick is the only writer of the table. The database task
 * publishes the mount generation and reads the table to format replies. */
static volatile struct played_track played[HISTORY_SIZE];
static volatile u32 mount_generation;
static volatile u8 export_mounted;
static volatile u32 history_generation;
static u32 pending_played;

volatile u32 browse_marked;             /* evidence: titles prefixed */
volatile u32 browse_sorted;             /* evidence: sorted USB track lists */
volatile u32 browse_resorted;           /* evidence: open lists reordered by a SORT change */
volatile u32 browse_labelled;           /* evidence: titles with a BPM, key or match mark */
static u32 open_results;                /* the open track list (track list sort, below) */
static u32 open_request;                /* its request; 0: none */
static u32 open_args[6];                /* ... and argument words 1..6 */

/* Pool 0x0C053D94 (read at 0x0C053CAC): the successful export.pdb open
 * loads the sort menu; a new USB export clears the played table. */
void browse_mount_export(u32 drive)
{
    STOCK_SORT_MENU(drive);
    if (drive == DB_USB_DRIVE) {
        mount_generation++;
        export_mounted = 1;
    }
}

/* Pool 0x0C0542E4 (read at 0x0C05409A): the DB closes a drive. */
int browse_unmount_export(u32 db, u32 drive)
{
    if (drive == DB_USB_DRIVE) {
        export_mounted = 0;
        open_results = 0;
        open_request = 0;
    }
    return STOCK_UNMOUNT(db, drive);
}

static volatile struct played_track *history_slot(u32 id)
{
    u32 start = (id ^ (id >> 10)) & (HISTORY_SIZE - 1);
    u32 index = start;

    do {
        if (!played[index].id || played[index].id == id)
            return &played[index];
        index = (index + 1) & (HISTORY_SIZE - 1);
    } while (index != start);
    return 0;
}

/* The rekordbox id of the loaded USB track, 0 if none. */
static u32 loaded_id(void)
{
    int track = VIEW_SHOWN == 1 ? VIEW_TRACK_A : VIEW_TRACK_B;
    u32 rec;

    if (track == 0 || track == -1)
        return 0;
    rec = c350_record_of_track(track);
    return rec ? C350_REC_ID(rec) : 0;
}

/* Pool 0x0C0AE44C (read at 0x0C0AE422 in the 1 ms tick): keys_tick_1ms,
 * then the time of the loaded track while it plays or loops. Every 8th tick
 * counts 8 ms: looking the track up is slow, and this is an interrupt. */
#define PLAYED_STEP     8u

void browse_tick(void)
{
    static u8 ticks;
    volatile struct played_track *slot;
    u32 generation = mount_generation;
    u32 state, id, i;

    STOCK_KEYS_TICK();
    if (generation != history_generation) {
        for (i = 0; i < HISTORY_SIZE; i++) {
            played[i].id = 0;
            played[i].elapsed = 0;
        }
        pending_played = 0;
        history_generation = generation;
    }
    if (++ticks % PLAYED_STEP)
        return;
    if (!browse_on || !export_mounted || C350_SOURCE_INDEX != 2 || C350_IS_USB_MODE != 1)
        return;
    if (pending_played && usbb_shared_mark_played && usbb_shared_mark_played(pending_played))
        pending_played = 0;
    state = C350_PLAYER_STATE;
    if (state != C350_STATE_PLAYING && state != C350_STATE_LOOPING)
        return;
    id = loaded_id();
    if (id) {
        slot = history_slot(id);
        if (slot && slot->elapsed < PLAYED_MS) {
            slot->id = id;
            slot->elapsed += PLAYED_STEP;
            if (slot->elapsed >= PLAYED_MS) {
                slot->elapsed = PLAYED_MS;
                if (usbb_shared_mark_played && !usbb_shared_mark_played(id))
                    pending_played = id;
            }
        }
    }
}

int browse_played(u32 id)
{
    volatile struct played_track *slot = history_slot(id);

    return (slot && slot->id == id && slot->elapsed >= PLAYED_MS) ||
           (usbb_shared_was_played && usbb_shared_was_played(id));
}

/* Pool 0x0C02CE98 (read at 0x0C02CDF2): the browse reply adds its header
 * and each item through this routine (r5 item type, r7 the UTF-16 title in
 * the 0x114-byte cache entry). A played track's title gets a mark. */
static int title_label(u16 *out, int n, u32 id);

int browse_add_item(u32 reply, u32 type, u32 attr, u32 title)
{
    static u16 marked_title[TITLE_WORDS];
    const volatile u16 *t = (const volatile u16 *)title;
    u32 id;
    int n, i;

    type &= 0xFFu;
    if (!browse_on || !export_mounted || history_generation != mount_generation ||
        C350_SOURCE_INDEX != 2 || (type != 0x04 && type != 0x5A && type != 0x5D) ||
        !title || (title & 1))
        return STOCK_ADD_ITEM(reply, type, attr, title);
    id = C350_U32(title - CACHE_TITLE_OFF);
    if (!id || id == 0xFFFFFFFFu || !t[0])
        return STOCK_ADD_ITEM(reply, type, attr, title);
    n = 0;
    if (browse_played(id)) {
        marked_title[n++] = track_list_on() ? PLAYED_STAR : '*';
        browse_marked++;
    }
    n = title_label(marked_title, n, id);
    if (n == 0)
        return STOCK_ADD_ITEM(reply, type, attr, title);
    for (i = 0; n < TITLE_WORDS - 1 && t[i]; i++)
        marked_title[n++] = t[i];
    if (marked_title[n - 1] >= 0xD800 && marked_title[n - 1] <= 0xDBFF)
        n--;
    marked_title[n] = 0;
    return STOCK_ADD_ITEM(reply, type, attr, (u32)marked_title);
}

/* ---- track list sort ---- */

enum sort_mode { SORT_DEFAULT, SORT_BPM, SORT_KEY };

static u8 request_sort;     /* database task: the order of the request being served */
static volatile u32 sort_generation;    /* +1 per SORT change: older cached lists never match */

struct id_row {
    u32 id;
    u32 row;
};

/* The open track list: the results finish_results last built for a USB
 * track list, with its stock index (the list's own order) and each row's
 * BPM and key, so a SORT change can reorder it in place without the
 * database. Buffers from edbmalloc, in the database task. */
static u32 open_rows;
static u32 open_index;
static u32 open_count;
static u16 *open_stock;
static u32 *open_bpm;       /* by row number */
static u32 *open_key;
static void *open_work;     /* count struct id_row for order_index */
static struct id_row *open_ids;     /* by content ID, for the titles */

static u32 selected_sort(void)
{
    u32 s = c350_ui_field(C350_UI_FLAG_SORT_MASK, C350_UI_FLAG_SORT_SHIFT);

    return s <= SORT_KEY ? s : SORT_DEFAULT;
}

static int usb_request(u32 selection)
{
    return browse_on && export_mounted && (selection & 0xFFFFu) == DB_USB_TRACKS;
}

/* The player's own copy of a list, one per player number, has a cache compare
 * of its own (0x0C0B10C8) that stops at argument word 5, so it does not see
 * the order in word 7. After a SORT change the picked row was looked up in the
 * old order: the display showed the picked title and the deck played the track
 * that stood on that row before. A copy made in another order is marked empty
 * (request 0), so stock makes it anew. If the open list is the one asked for,
 * the request gets the word 7 that list is stored under: stock then copies it
 * in the order on the display (0x0C0AFE28) without asking the database.
 *
 * Found and fixed by irvingjrrr-debug (cdjs-350-mod, src/library/right-song). */
#define PLAYER_COPY(cache, player)  C350_U32((cache) + 4180u + 4u * (player))

static volatile u32 copies_renewed;     /* +1 per copy made in a new order */

static int is_open_list(u32 request, const volatile u32 *arguments)
{
    u32 r = open_results;
    u32 i;

    if (!r || C350_U32(r + RESULTS_MAGIC_OFF) != RESULTS_MAGIC ||
        RESULTS_ROWS(r) != open_rows || RESULTS_REQUEST(r) != (request & 0xFFFFu))
        return 0;
    for (i = 1; i < DB_REQUEST_SPARE_ARG; i++)
        if (RESULTS_ARG(r, i) != arguments[i])
            return 0;
    return 1;
}

static void renew_copy(u32 cache, u32 selection, u32 request, volatile u32 *arguments)
{
    static u32 copy_order[5];
    u32 player = selection >> 24;
    u32 order = arguments[DB_REQUEST_SPARE_ARG];
    u32 copy;

    if (player >= 5u)
        return;
    if (is_open_list(request, arguments))
        arguments[DB_REQUEST_SPARE_ARG] = RESULTS_ARG(open_results, DB_REQUEST_SPARE_ARG);
    if (copy_order[player] == order)
        return;
    copy_order[player] = order;
    if (C350_BROWSE_KNOWN_TRACKS)       /* no known tracks yet: nothing to forget before the first load */
        copies_renewed++;
    copy = PLAYER_COPY(cache, player);
    if (copy && !(copy & 3u))
        RESULTS_REQUEST(copy) = 0;
}

/* Pool 0x0C037700 (read at 0x0C037698): the browser keeps the tracks it knows
 * of the player's list by row number and drops them when the list differs (16
 * bytes: selection, request, arguments). The order is not among them, so the
 * loaded track was found on its old row and its neighbours never came. Report
 * a difference once after a copy was made in a new order. */
int browse_known_tracks(const void *known, const void *list, u32 size)
{
    static u32 seen;
    u32 now = copies_renewed;

    if (now != seen) {
        seen = now;
        return 1;
    }
    return STOCK_MEMCMP(known, list, size);
}

/* Pool 0x0C04F478 (read at 0x0C04F434): every database request passes the
 * menu cache, which compares the request, the selection's media byte and
 * argument words 1..7 (0x0C0AF370). Word 7 is zero in every USB browse
 * request, so it carries the order: a list cached in one order is never
 * reused in another, and with the SORT generation above it no list cached
 * before a SORT change is reused after it. Playlists (0x1105) skip the cache
 * and are rebuilt.
 *
 * A track list from the cache would not pass finish_results, so the open list
 * below would still be the one before it. A request known to give track lists
 * therefore gets a word 7 of its own unless it asks for the open list again. */
#define TRACK_REQUESTS  16u
static u16 track_requests[TRACK_REQUESTS];
static u32 track_request_next;
static u32 track_nonce;
static u32 request_now;
static u32 request_args[6];
static u32 shared_revision_seen, shared_stamp;

static int gives_tracks(u32 request)
{
    u32 i;

    for (i = 0; i < TRACK_REQUESTS; i++)
        if (track_requests[i] == request)
            return 1;
    return 0;
}

static int is_open_request(void)
{
    u32 i;

    if (!open_results || open_request != request_now)
        return 0;
    for (i = 0; i < 6; i++)
        if (open_args[i] != request_args[i])
            return 0;
    return 1;
}

int browse_track_cache(u32 cache, u32 selection, u32 request, volatile u32 *arguments)
{
    request_sort = SORT_DEFAULT;
    if (usb_request(selection)) {
        u32 i;

        request_sort = (u8)selected_sort();
        request_now = IN_BROWSER(selection) ? request & 0xFFFFu : 0;
        for (i = 0; i < 6; i++)
            request_args[i] = arguments[i + 1];
        {
            u32 shared = usbb_shared_played_revision ? usbb_shared_played_revision() : 0;

            /* Word 7: bits 0..1 sort, 2..7 shared played-mark stamp, 8..19
             * SORT generation, 20..30 track-list nonce, 31 track-list flag.
             * The stamp moves once per shared played-journal revision so a
             * list cached before a played mark is never reused after it. */
            if (shared != shared_revision_seen) {
                shared_revision_seen = shared;
                shared_stamp = (shared_stamp + 1u) & 0x3Fu;
            }
            arguments[DB_REQUEST_SPARE_ARG] = request_sort |
                (sort_generation & 0xFFFu) << 8 | (shared_stamp << 2);
        }
        if (track_list_on() && request_now && gives_tracks(request_now)) {
            if (!is_open_request())
                track_nonce = (track_nonce + 1u) & 0x7FFu;
            arguments[DB_REQUEST_SPARE_ARG] |= 0x80000000u | track_nonce << 20;
        }
        if (PLAYER_LIST(selection))
            renew_copy(cache, selection, request, arguments);
    }
    return STOCK_MENU_CACHE(cache, selection, request, arguments);
}

static void sort_id_rows(struct id_row *v, u32 n)
{
    u32 gap, i, j;

    for (gap = n / 2; gap; gap /= 2)
        for (i = gap; i < n; i++) {
            struct id_row t = v[i];

            for (j = i; j >= gap && t.id < v[j - gap].id; j -= gap)
                v[j] = v[j - gap];
            v[j] = t;
        }
}

static const struct id_row *find_id(const struct id_row *v, u32 n, u32 id)
{
    u32 lo = 0, hi = n;

    while (lo < hi) {
        u32 mid = (lo + hi) / 2;

        if (v[mid].id < id)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo < n && v[lo].id == id ? &v[lo] : 0;
}

static u32 column_u32(u32 row, u32 column)
{
    u8 converted = 0;
    u32 *value = STOCK_ROW_COLUMN(row, column, &converted);
    u32 v = value ? *value : 0;

    if (converted)
        STOCK_FREE(value);
    return v;
}

/* One pass over djdbContent: the BPM and key of every result row, by the
 * row's content ID (ids sorted by ID). Rows whose ID the table lacks keep
 * 0xFFFFFFFF (last). */
static int content_values(u32 selection, const struct id_row *ids, u32 count, u32 *bpm, u32 *key)
{
    u32 cursor, row, error = 0, i;

    for (i = 0; i < count; i++)
        bpm[i] = key[i] = 0xFFFFFFFFu;
    cursor = STOCK_TRACK_QUERY(0, 4, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, selection);
    if (!cursor)
        return 0;
    while ((row = STOCK_CURSOR_NEXT(cursor, &error)) != 0) {
        const struct id_row *hit = find_id(ids, count, column_u32(row, DB_ID_COL));

        if (hit) {
            u32 b = column_u32(row, DB_BPM_COL), k = column_u32(row, DB_KEY_COL);
            const struct id_row *first = hit;

            /* a playlist may hold the same track twice */
            while (first > ids && first[-1].id == hit->id)
                first--;
            for (; first < ids + count && first->id == hit->id; first++) {
                bpm[first->row] = b;
                key[first->row] = k;
            }
        }
    }
    STOCK_CURSOR_CLOSE(cursor);
    return 1;
}

/* Reorder the index by value, keeping the stock order (title, playlist
 * position, ...) among equal values. The index holds the stock order on
 * entry. No database call, no allocation: also safe from the key task. */
static void order_index(volatile u16 *index, u32 count, const u32 *values, struct id_row *work)
{
    u32 gap, i, j;

    for (i = 0; i < count; i++) {
        work[i].id = values[index[i]];
        work[i].row = (i << 16) | index[i];
    }
    for (gap = count / 2; gap; gap /= 2)
        for (i = gap; i < count; i++) {
            struct id_row t = work[i];

            for (j = i; j >= gap && (t.id < work[j - gap].id ||
                 (t.id == work[j - gap].id && t.row < work[j - gap].row)); j -= gap)
                work[j] = work[j - gap];
            work[j] = t;
        }
    for (i = 0; i < count; i++)
        index[i] = (u16)work[i].row;
}

static int track_list(u32 results)
{
    u32 rows = RESULTS_ROWS(results);
    u32 count = RESULTS_COUNT(results);
    u32 i;

    if (!RESULTS_INDEX(results) || !rows || !count)
        return 0;
    for (i = 0; i < count; i++)
        if (ROW_TYPE(rows + i * ROW_SIZE) != DB_ITEM_TRACK)
            return 0;   /* not a track list (artists, playlists, keys, ...) */
    return 1;
}

static void forget_open(void)
{
    open_results = 0;           /* first: title_label reads the arrays while it is set */
    open_request = 0;
    STOCK_FREE(open_ids);
    STOCK_FREE(open_stock);
    STOCK_FREE(open_bpm);
    STOCK_FREE(open_key);
    STOCK_FREE(open_work);
    open_stock = 0;
    open_bpm = open_key = 0;
    open_work = 0;
    open_ids = 0;
}

/* Camelot order: 2 * number, + 1 for major ("8A" 16, "8B" 17). */
#define KEY_RANK_MAX    25u

static u32 key_rank(const u8 *text)
{
    int minor = 0, n = info_order_camelot(text, &minor);

    return n ? (u32)n * 2u + (minor ? 0u : 1u) : 0u;
}

/* Key IDs to Camelot ranks, so KEY sorts around the wheel. A key that is no
 * Camelot key comes after those, by its ID; a track without one last. */
static void rank_keys(u32 *key, u32 count)
{
    static struct { u32 id, rank; } seen[32];
    u32 used = 0, i, k;

    if (!track_list_on())
        return;

    for (i = 0; i < count; i++) {
        u32 id = key[i], rank = 0, text = 0;
        u8 name[8];

        if (id == 0 || id == 0xFFFFFFFFu) {
            key[i] = 0xFFFFFFFFu;
            continue;
        }
        for (k = 0; k < used && seen[k].id != id; k++)
            ;
        if (k < used) {
            rank = seen[k].rank;
        } else {
            if (c350_db_key_name(id, &text) == 0 && text) {
                info_order_key_ascii((const volatile u16 *)text, name);
                rank = key_rank(name);
            }
            if (used < 32u) {
                seen[used].id = id;
                seen[used++].rank = rank;
            }
        }
        key[i] = rank ? rank : (id & 0x7FFFFFFFu) + KEY_RANK_MAX + 1u;
    }
}

/* Keep the new list: its stock index and each row's BPM and key. */
static int remember_open(u32 results)
{
    const volatile u16 *index = (const volatile u16 *)RESULTS_INDEX(results);
    u32 rows = RESULTS_ROWS(results);
    u32 count = RESULTS_COUNT(results);
    struct id_row *ids;
    u32 i;

    if (request_now && !gives_tracks(request_now)) {
        track_requests[track_request_next] = (u16)request_now;
        track_request_next = (track_request_next + 1u) % TRACK_REQUESTS;
    }
    forget_open();
    open_stock = STOCK_MALLOC(count * sizeof *open_stock);
    open_bpm = STOCK_MALLOC(count * sizeof *open_bpm);
    open_key = STOCK_MALLOC(count * sizeof *open_key);
    open_work = STOCK_MALLOC(count * sizeof *ids);
    open_ids = ids = STOCK_MALLOC(count * sizeof *ids);
    if (!open_stock || !open_bpm || !open_key || !open_work || !ids) {
        forget_open();
        return 0;
    }
    for (i = 0; i < count; i++) {
        open_stock[i] = index[i];
        ids[i].id = ROW_ID(rows + i * ROW_SIZE);
        ids[i].row = i;
    }
    sort_id_rows(ids, count);
    if (!content_values(RESULTS_SELECTION(results), ids, count, open_bpm, open_key)) {
        forget_open();
        return 0;
    }
    rank_keys(open_key, count);
    for (i = 0; i < 6; i++)
        open_args[i] = request_args[i];
    open_request = request_now;
    open_rows = rows;
    open_index = (u32)index;
    open_count = count;
    open_results = results;
    return 1;
}

/* A track list that is not on the display: the player builds its own copy of
 * the list a track was loaded from, for TRACK SEARCH. It gets the same order,
 * and the list on the display stays the open one. */
static void sort_other(u32 results)
{
    volatile u16 *index = (volatile u16 *)RESULTS_INDEX(results);
    u32 rows = RESULTS_ROWS(results);
    u32 count = RESULTS_COUNT(results);
    struct id_row *ids;
    u32 *bpm, *key;
    u32 i;

    if (request_sort == SORT_DEFAULT || count < 2)
        return;
    ids = STOCK_MALLOC(count * sizeof *ids);
    bpm = STOCK_MALLOC(count * sizeof *bpm);
    key = STOCK_MALLOC(count * sizeof *key);
    if (ids && bpm && key) {
        for (i = 0; i < count; i++) {
            ids[i].id = ROW_ID(rows + i * ROW_SIZE);
            ids[i].row = i;
        }
        sort_id_rows(ids, count);
        if (content_values(RESULTS_SELECTION(results), ids, count, bpm, key)) {
            rank_keys(key, count);
            order_index(index, count, request_sort == SORT_BPM ? bpm : key, ids);
            browse_sorted++;
        }
    }
    STOCK_FREE(key);
    STOCK_FREE(bpm);
    STOCK_FREE(ids);
}

/* Hook on finish_results (0x0C0AFA30, called with bsr) at 0x0C0AFB5A, the
 * success path after the index (+0x2C) is built in the list's own order and
 * before the rows are numbered from it. results_hook.s passes the results
 * (r12 there) as the third argument. Track lists are reordered by BPM or
 * key: TRACK, playlists, an artist's or album's tracks, a key's tracks, ... */
void browse_sort_results(u32 *regs, u32 *sp, u32 results)
{
    (void)regs;
    (void)sp;
    if (!results || !usb_request(RESULTS_SELECTION(results)) || !track_list(results))
        return;
    if (!IN_BROWSER(RESULTS_SELECTION(results))) {
        sort_other(results);
        return;
    }
    if (!remember_open(results))
        return;
    if (request_sort != SORT_DEFAULT && open_count > 1) {
        order_index((volatile u16 *)open_index, open_count,
                    request_sort == SORT_BPM ? open_bpm : open_key, open_work);
        browse_sorted++;
    }
}

/* A SORT change reorders the open list where it is: the browser reads its
 * rows from these results on every redraw (request 0x3000) and sends no new
 * request while the list stays open. Only while the results still hold that
 * list (magic, rows, index and count unchanged). Runs in the key task: it
 * only rewrites the u16 index (each entry a valid row at every moment) and
 * the row numbers. */
static void resort_open(u32 order)
{
    u32 r = open_results;
    volatile u16 *index;
    u32 i;

    sort_generation++;
    if (!r || !export_mounted)
        return;
    if (C350_U32(r + RESULTS_MAGIC_OFF) != RESULTS_MAGIC ||
        RESULTS_ROWS(r) != open_rows || RESULTS_INDEX(r) != open_index ||
        RESULTS_COUNT(r) != open_count || !usb_request(RESULTS_SELECTION(r))) {
        /* Another list, or this one reopened from the menu cache with new
         * buffers. The browser asks for it again: with the new order in the
         * request a track list is built anew, sorted. */
        if (BROWSE_UI_STATE == 4)
            STOCK_BROWSE_REDRAW();
        return;
    }
    index = (volatile u16 *)open_index;
    for (i = 0; i < open_count; i++)
        index[i] = open_stock[i];
    if (order != SORT_DEFAULT && open_count > 1)
        order_index(index, open_count, order == SORT_BPM ? open_bpm : open_key, open_work);
    if (RESULTS_NUMBERED(r))
        for (i = 0; i < open_count; i++)
            C350_U16(open_rows + index[i] * ROW_SIZE + 0x0A) = (u16)(i + 1);
    browse_resorted++;
    /* Have the browser fetch the visible rows again (it keeps its own copy
     * of the window), as the stock refresh 0x0C036924 does: only when idle.
     * Busy, the next request it sends reads the reordered results anyway. */
    if (BROWSE_UI_STATE == 4)
        STOCK_BROWSE_REDRAW();
}

/* ---- what a title shows in front ---- */

/* The BPM x100 and key rank of a track of the open list. The browser's task
 * asks while the database task may replace the list, so interrupts are off
 * for the few steps of the search. */
static int open_values(u32 id, u32 *bpm, u32 *key)
{
    u32 sr = c350_irq_save();
    const struct id_row *hit = open_results ? find_id(open_ids, open_count, id) : 0;

    if (hit) {
        *bpm = open_bpm[hit->row];
        *key = open_key[hit->row];
    }
    c350_irq_restore(sr);
    return hit != 0;
}

static volatile s32 shown_pitch;        /* 1/100 %, sync included, read in the state tick */

/* What the marks of a list go by. */
struct key_marks {
    u32 key;            /* the key heard on the master deck, 0: no marks */
    s32 semitones;      /* this deck's tempo moves a key by */
    u32 sync_bpm;       /* the tempo sync would give a track, x 25; 0 without */
};

/* The key you hear, by info_order's rule for the INFO screen, so both agree:
 * with MASTER TEMPO off the pitch moves it by whole semitones. */
static u32 heard_key(u32 key, s32 pitch)
{
    if (key < 2u || key > KEY_RANK_MAX || C350_MASTER_TEMPO == 1)
        return key;
    return (u32)info_order_camelot_shift((int)(key / 2u), info_order_semitones(pitch)) * 2u + (key & 1u);
}

/* Keys that mix on the Camelot wheel: the same, one step around it, or the
 * same number's other letter. */
int browse_keys_fit(u32 a, u32 b)
{
    u32 d;

    if (a < 2u || b < 2u || a > KEY_RANK_MAX || b > KEY_RANK_MAX)
        return 0;
    if (a / 2u == b / 2u)
        return 1;
    d = (a / 2u + 12u - b / 2u) % 12u;
    return (a & 1u) == (b & 1u) && (d == 1u || d == 11u);
}

static struct key_marks marks_now(void)
{
    struct key_marks m = { 0, 0, 0 };

    if (!track_list_on() || !usbb_master_key || !(m.key = usbb_master_key()))
        return m;
    if (C350_MASTER_TEMPO != 1) {
        m.semitones = info_order_semitones(shown_pitch);
        m.sync_bpm = usbb_sync_bpm();
    }
    return m;
}

/* A track with this key and BPM (x 100) mixes with the master's. With sync on
 * it would play at the master's tempo, if the tempo range reaches that, else
 * at this deck's. */
static int track_mixes(u32 key, u32 bpm)
{
    u32 master = track_list_on() && usbb_master_key ? usbb_master_key() : 0;
    s32 pitch;

    if (!master)
        return 0;
    if (!usbb_sync_pitch(bpm, &pitch))
        pitch = shown_pitch;
    return browse_keys_fit(heard_key(key, pitch), master);
}

/* The open list's marks no longer hold: another key, or a tempo that moves
 * some of them, for half a second. */
#define MARKS_SETTLE_MS 500u
static int marks_outdated(const struct key_marks *shown, const struct key_marks *now)
{
    static u32 since;
    s32 bpm = (s32)(now->sync_bpm - shown->sync_bpm);

    if (now->key == shown->key && now->semitones == shown->semitones &&
        (u32)(bpm < 0 ? -bpm : bpm) * 200u <= now->sync_bpm) {
        since = C350_TICK_MS;
        return 0;
    }
    return C350_TICK_MS - since >= MARKS_SETTLE_MS;
}

/* The key of a track the player knows as it sounds now, 0 if unknown. The USB
 * link sends it to the other decks (usbb_link's link.c). */
u32 browse_track_key(int track)
{
    static u32 known_id, known_rank;
    u32 rec = track && track != -1 && track != 0xFFFF ? c350_record_of_track(track) : 0;
    u32 id = rec ? C350_REC_ID(rec) : 0;
    const u8 *text = id ? info_order_track_key(id) : 0;

    if (text) {
        known_id = id;
        known_rank = key_rank(text);
    }
    return id && known_id == id ? heard_key(known_rank, shown_pitch) : 0;
}

/* The marks of the open list changed, or a deck on the USB link marked a track
 * as played: have the browser ask for its rows
 * again. From the shared state tick (common/c350_tick.c). */
void browse_key_tick(void)
{
    static struct key_marks shown;
    struct key_marks now;
    static u32 shown_revision;
    u32 revision = shown_revision;
    int outdated;

    /* Rows asked for behind the playback screen don't reach the list. */
    if (usbb_shared_played_revision && BROWSE_VIEW == 1)
        revision = usbb_shared_played_revision();

    shown_pitch = c350_effective_pitch();
    now = marks_now();
    outdated = marks_outdated(&shown, &now);
    if (!browse_on || (!outdated && revision == shown_revision))
        return;
    if (!export_mounted || !open_results) {
        shown = now;                    /* the next list is made with them */
        shown_revision = revision;
    } else if (BROWSE_UI_STATE == 4) {
        shown = now;
        shown_revision = revision;
        STOCK_BROWSE_REDRAW();
    }
}

static int put_number(u16 *out, int n, u32 v)
{
    if (v >= 100u)
        out[n++] = (u16)('0' + v / 100u % 10u);
    if (v >= 10u)
        out[n++] = (u16)('0' + v / 10u % 10u);
    out[n++] = (u16)('0' + v % 10u);
    return n;
}

static int title_label(u16 *out, int n, u32 id)
{
    u32 bpm = 0, key = 0, sort = selected_sort();
    int from = n;

    if (!track_list_on() || !open_values(id, &bpm, &key))
        return n;
    if (track_mixes(key, bpm < 99950u ? bpm : 0))
        out[n++] = '=';
    if (sort == SORT_BPM && bpm && bpm < 99950u) {
        n = put_number(out, n, (bpm + 50u) / 100u);
        out[n++] = ' ';
    } else if (sort == SORT_KEY && key >= 2u && key <= KEY_RANK_MAX) {
        n = put_number(out, n, key / 2u);
        out[n++] = key & 1u ? 'B' : 'A';
        out[n++] = ' ';
    }
    if (n != from)
        browse_labelled++;
    return n;
}

/* UTILITY: SORT DEFAULT / BPM / KEY (c350_ui.c owns the list). */
static const char *br_sort_value(void)
{
    static const char *const names[] = { "DEFAULT", "BPM", "KEY" };

    if (!browse_on)
        return 0;
    return names[selected_sort()];
}

static void br_sort_select(void)
{
    u32 order = (selected_sort() + 1u) % 3u;

    c350_ui_set_field(C350_UI_FLAG_SORT_MASK, C350_UI_FLAG_SORT_SHIFT, order);
    resort_open(order);
}

static const c350_ui_utility_item br_sort_item = {
    30u, "SORT", br_sort_value, br_sort_select,
};
C350_UI_UTILITY_ITEM(br_sort_item);

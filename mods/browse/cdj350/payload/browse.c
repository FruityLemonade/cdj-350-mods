/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * browse (CDJ-350 MAIN 1.14): played markers and BPM / key order of every
 * USB track list (TRACK, playlists, an album's tracks, ...) in the
 * rekordbox USB browser (see ../patch.py and docs/cdj350.md, "Browse").
 *
 * The rekordbox DB client is the same library as the CDJ-850's, so the
 * played table and the sort hooks follow mods/browse/cdj850/payload/browse.c.
 * With track_list a track title shows what the list is sorted by ("128 Title", "8A Title"),
 * after a '=' when its key fits the loaded track's, a ':' when its BPM is
 * near the playing one, or a '+' when both do. The filter (BPM LOCK + BACK)
 * leaves only such tracks in the list.
 * What differs on the CDJ-350: the played time counts in the 1 ms key tick
 * (no display-pass hook), the sort order is a UTILITY item (SORT DEFAULT /
 * BPM / KEY, saved; the CDJ-350's MENU key is DISPLAY), and the sort hooks
 * a span inside finish_results (called with bsr, not through a pool word).
 */
#include "c350_ui.h"

#define PLAYED_MS       20000u      /* counted in steps of PLAYED_STEP */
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
#define STOCK_REPLY         C350_FN(0x0C054500, int, (u32, u32, u32, u32))
#define STOCK_TRACK_QUERY   C350_FN(0x0C073C68, u32, (u32, u32, u32, u32, u32, u32))
#define STOCK_MEMCMP        C350_FN(0x0C0FA384, int, (const void *, const void *, u32))
#define STOCK_BROWSE_REDRAW C350_FN(0x0C036902, void, (void))  /* display side: cmd 3 / 0, current level */
#define BROWSE_UI_STATE     C350_U32(0x0C9998F0)                /* 4 idle, 2 waiting for a reply */
/* The browse client (docs/cdj350.md, "The browser keeps its own window"): source, level, saved place */
#define CLIENT              C350_U32(0x0C991F54)
#define CLIENT_SOURCE(c)    C350_U32((c) + 4)
#define CLIENT_LEVEL(c, s)  C350_U32((c) + 0x2BDC + (s) * 4)
#define CLIENT_PLACE(c, s, l) ((c) + 0x9EC8 + (s) * 0x1920 + (l) * 0x218)   /* count, top, cursor */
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
        history_generation = generation;
    }
    if (++ticks % PLAYED_STEP)
        return;
    if (!browse_on || !export_mounted || C350_SOURCE_INDEX != 2 || C350_IS_USB_MODE != 1)
        return;
    state = C350_PLAYER_STATE;
    if (state != C350_STATE_PLAYING && state != C350_STATE_LOOPING)
        return;
    id = loaded_id();
    if (id) {
        slot = history_slot(id);
        if (slot && slot->elapsed < PLAYED_MS) {
            slot->id = id;
            slot->elapsed += PLAYED_STEP;
        }
    }
}

int browse_played(u32 id)
{
    volatile struct played_track *slot = history_slot(id);

    return slot && slot->id == id && slot->elapsed >= PLAYED_MS;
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

enum filter_mode { FILTER_OFF, FILTER_BPM, FILTER_KEY, FILTER_BOTH };

/* A BPM this close to the playing one fits: the reach of a +-6 % fader. */
#define FIT_BPM_PERCENT 6u
#define FOLLOW_MS       300u

static volatile u8 filter_mode;         /* not saved: a deck starts with whole lists */
static volatile u8 filter_empty;        /* a list had no track that fits; to be shown */
static volatile u8 list_shown;          /* the browser's last request was for the open list */
static volatile u8 filter_renew;        /* key task: compare the open list anew */
static u32 reply_rows;                  /* database task: rows left of the list just built, 0 if whole */
static u32 filter_id;                   /* the loaded track the lists are compared with, */
static u32 filter_bpm, filter_key;      /* ... its playing BPM x100 and key rank */
volatile u32 browse_filtered;           /* evidence: lists shortened */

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
static u32 open_count;      /* rows */
static u32 open_shown;      /* rows in the index: fewer when filtered */
static u16 *open_stock;
static u16 *open_place;     /* a row's position in the whole list, by row number */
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

static void compare_with_loaded(void);

int browse_track_cache(u32 cache, u32 selection, u32 request, volatile u32 *arguments)
{
    request_sort = SORT_DEFAULT;
    reply_rows = 0;
    if (usb_request(selection)) {
        u32 i;

        request_sort = (u8)selected_sort();
        request_now = IN_BROWSER(selection) ? request & 0xFFFFu : 0;
        for (i = 0; i < 6; i++)
            request_args[i] = arguments[i + 1];
        if (IN_BROWSER(selection)) {
            compare_with_loaded();
            list_shown = (u8)is_open_request();
        }
        arguments[DB_REQUEST_SPARE_ARG] = request_sort | (sort_generation & 0xFFFu) << 8;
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

/* Pool 0x0C04F650 (read at 0x0C04F58C): the reply to a list request. The
 * stock handlers count the rows while they make them, before the filter takes
 * some out: the browser would scroll past the end of the shorter list. */
int browse_reply(u32 client, u32 request, u32 count, u32 flag)
{
    if (reply_rows && (s32)count > (s32)reply_rows)
        count = reply_rows;
    reply_rows = 0;
    return STOCK_REPLY(client, request, count, flag);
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
    list_shown = 0;
    open_results = 0;           /* first: title_label reads the arrays while it is set */
    open_request = 0;
    STOCK_FREE(open_ids);
    STOCK_FREE(open_stock);
    STOCK_FREE(open_place);
    STOCK_FREE(open_bpm);
    STOCK_FREE(open_key);
    STOCK_FREE(open_work);
    open_stock = 0;
    open_place = 0;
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

static u32 filter_rows(u32 rows, u16 *index, u32 count, const u32 *bpm, const u32 *key);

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
    open_place = STOCK_MALLOC(count * sizeof *open_place);
    open_bpm = STOCK_MALLOC(count * sizeof *open_bpm);
    open_key = STOCK_MALLOC(count * sizeof *open_key);
    open_work = STOCK_MALLOC(count * sizeof *ids);
    open_ids = ids = STOCK_MALLOC(count * sizeof *ids);
    if (!open_stock || !open_place || !open_bpm || !open_key || !open_work || !ids) {
        forget_open();
        return 0;
    }
    for (i = 0; i < count; i++) {
        open_stock[i] = index[i];
        open_place[index[i]] = (u16)i;
        ids[i].id = ROW_ID(rows + i * ROW_SIZE);
        ids[i].row = i;
    }
    sort_id_rows(ids, count);
    if (!content_values(RESULTS_SELECTION(results), ids, count, open_bpm, open_key)) {
        forget_open();
        return 0;
    }
    rank_keys(open_key, count);
    open_shown = filter_rows(rows, open_stock, count, open_bpm, open_key);
    if (open_shown != count) {
        for (i = 0; i < open_shown; i++)
            ((volatile u16 *)RESULTS_INDEX(results))[i] = open_stock[i];
        RESULTS_COUNT(results) = (u16)open_shown;
    }
    for (i = 0; i < 6; i++)
        open_args[i] = request_args[i];
    open_request = request_now;
    open_rows = rows;
    open_index = (u32)index;
    open_count = count;
    open_results = results;
    list_shown = 1;
    return 1;
}

/* The player looks for its place in its copy by the position that the track
 * was loaded from, so the copy of a filtered list gets the same tracks in the
 * same order. Its rows can be stored in another order than the open list's,
 * so they are matched by their position in the whole list. Returns the rows
 * left, 0 if this is not a copy of the open list. */
static u32 follow_open(volatile u16 *index, u32 rows, u32 count)
{
    struct id_row *work;
    u16 *whole;
    u32 i, n = 0;

    if (!open_results || count != open_count || open_shown == open_count)
        return 0;
    for (i = 0; i < count; i++)
        if (ROW_ID(rows + index[open_place[open_ids[i].row]] * ROW_SIZE) != open_ids[i].id)
            return 0;
    work = STOCK_MALLOC(count * sizeof *work);
    whole = STOCK_MALLOC(count * sizeof *whole);
    if (work && whole) {
        n = open_shown;
        for (i = 0; i < count; i++)
            whole[i] = index[i];
        for (i = 0; i < n; i++)
            index[i] = open_stock[i];
        if (request_sort != SORT_DEFAULT && n > 1)
            order_index(index, n, request_sort == SORT_BPM ? open_bpm : open_key, work);
        for (i = 0; i < n; i++)
            index[i] = whole[open_place[index[i]]];
    }
    STOCK_FREE(whole);
    STOCK_FREE(work);
    return n;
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

    i = follow_open(index, rows, count);
    if (i) {
        RESULTS_COUNT(results) = (u16)i;
        reply_rows = i;
        return;
    }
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
    if (open_shown != open_count)
        reply_rows = open_shown;
    if (request_sort != SORT_DEFAULT && open_shown > 1) {
        order_index((volatile u16 *)open_index, open_shown,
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
        RESULTS_COUNT(r) != open_shown || !usb_request(RESULTS_SELECTION(r))) {
        /* Another list, or this one reopened from the menu cache with new
         * buffers. The browser asks for it again: with the new order in the
         * request a track list is built anew, sorted. */
        if (BROWSE_UI_STATE == 4)
            STOCK_BROWSE_REDRAW();
        return;
    }
    index = (volatile u16 *)open_index;
    for (i = 0; i < open_shown; i++)
        index[i] = open_stock[i];
    if (order != SORT_DEFAULT && open_shown > 1)
        order_index(index, open_shown, order == SORT_BPM ? open_bpm : open_key, open_work);
    if (RESULTS_NUMBERED(r))
        for (i = 0; i < open_shown; i++)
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

/* The loaded track's key rank, 0 if unknown. */
static u32 loaded_key(u32 id)
{
    static u32 known_id, known_rank;
    const u8 *text;

    if (!id)
        return 0;
    text = info_order_track_key(id);
    if (text) {
        known_id = id;
        known_rank = key_rank(text);
    }
    return known_id == id ? known_rank : 0;
}

/* Keys that mix: the same, one step around the wheel, or the same number's
 * other letter. */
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

/* A track's BPM x100 is within FIT_BPM_PERCENT of the playing one. */
int browse_bpm_fits(u32 bpm, u32 playing)
{
    u32 d = bpm > playing ? bpm - playing : playing - bpm;

    if (!bpm || !playing || bpm >= 99950u || playing >= 99950u)
        return 0;
    return d * 100u <= playing * FIT_BPM_PERCENT;
}

/* The BPM x100 the loaded track plays at, 0 if unknown. */
static u32 playing_bpm(void)
{
    int track = VIEW_SHOWN == 1 ? VIEW_TRACK_A : VIEW_TRACK_B;
    s32 pitch = C350_PITCH;
    u32 rec, bpm;

    if (track == 0 || track == -1)
        return 0;
    rec = c350_record_of_track(track);
    bpm = rec && C350_REC_BPM_OK(rec) ? C350_REC_BPM100(rec) : 0;
    if (!bpm || bpm >= 99950u || pitch <= -10000 || pitch > 10000)
        return 0;
    return (bpm * (u32)(10000 + pitch) + 5000u) / 10000u;
}

/* Which filters the loaded track allows: it needs a BPM, a key or both. */
static int filter_ready(u32 mode, u32 id, u32 bpm, u32 key)
{
    return id && (mode == FILTER_KEY || bpm) && (mode == FILTER_BPM || key);
}

/* Before each list request of the browser. The open list is asked for again
 * on every redraw: it stays compared with the same track until
 * follow_loaded() or a new filter says otherwise. */
static void compare_with_loaded(void)
{
    u32 id = loaded_id();

    if (!filter_renew && is_open_request())
        return;
    filter_renew = 0;
    filter_id = id;
    filter_bpm = playing_bpm();
    filter_key = loaded_key(id);
}

/* Leaves only the rows that fit in the index, in its order; returns how many.
 * The loaded track stays in. With none left, the list stays whole. */
static u32 filter_rows(u32 rows, u16 *index, u32 count, const u32 *bpm, const u32 *key)
{
    u32 mode = filter_mode, i, n = 0, pass;

    if (mode == FILTER_OFF || !filter_ready(mode, filter_id, filter_bpm, filter_key))
        return count;
    for (pass = 0; pass < 2; pass++) {
        for (i = n = 0; i < count; i++) {
            u32 row = index[i];

            if (ROW_ID(rows + row * ROW_SIZE) != filter_id &&
                ((mode != FILTER_KEY && !browse_bpm_fits(bpm[row], filter_bpm)) ||
                 (mode != FILTER_BPM && !browse_keys_fit(key[row], filter_key))))
                continue;
            if (pass)
                index[n] = (u16)row;
            n++;
        }
        if (n == 0) {
            filter_empty = 1;
            return count;
        }
    }
    browse_filtered++;
    return n;
}

/* Key task: the browser asks for its list again, compared with the track that
 * is loaded now, and shows it from the top: the old place means nothing. */
static void renew_list(void)
{
    u32 c = CLIENT, s = c ? CLIENT_SOURCE(c) : 0;

    filter_renew = 1;
    sort_generation++;
    if (BROWSE_UI_STATE != 4)
        return;                         /* busy: its next request is compared anew */
    if (c && list_shown && s < 4u && CLIENT_LEVEL(c, s) < 12u) {
        u32 place = CLIENT_PLACE(c, s, CLIENT_LEVEL(c, s));

        C350_U32(place + 4) = 0;
        C350_U32(place + 8) = 0;
    }
    STOCK_BROWSE_REDRAW();
}

/* BPM LOCK + BACK (beat_jump.c): the next filter. The browser asks for its
 * list again, and the database task leaves out what does not fit. */
const char *c350_browse_next_filter(void)
{
    static const char *const names[] = { "FILTER OFF", "FILTER BPM", "FILTER KEY", "FILTER BOTH" };
    u32 mode = filter_mode, id = loaded_id(), bpm = playing_bpm(), key = loaded_key(id);

    if (!track_list_on() || !browse_on || !export_mounted)
        return 0;
    if (mode == FILTER_OFF && !id)
        return "NO TRACK";
    do
        mode = (mode + 1u) % 4u;
    while (mode != FILTER_OFF && !filter_ready(mode, id, bpm, key));
    if (mode == FILTER_OFF && filter_mode == FILTER_OFF)
        return "NO BPM OR KEY";
    filter_mode = (u8)mode;
    filter_empty = 0;
    renew_list();
    return names[mode];
}

/* Another track was loaded: once the browser is back on the display, its
 * filtered list is compared with that one. Not before: the player makes its
 * copy of the list (follow_open) while the track loads. */
static void follow_loaded(void)
{
    static u32 since;
    u32 state = C350_PLAYER_STATE, id;

    if (filter_mode == FILTER_OFF || !export_mounted || VIEW_SHOWN == 1 || !list_shown ||
        BROWSE_UI_STATE != 4 || state < C350_STATE_PLAYING || state > C350_STATE_CUED ||
        (id = loaded_id()) == 0 || id == filter_id || filter_renew) {
        since = TICK_MS;
        return;
    }
    if (TICK_MS - since >= FOLLOW_MS)
        renew_list();
}

/* beat_jump.c asks on every pass of the key task. */
const char *c350_browse_message(void)
{
    follow_loaded();
    if (!filter_empty)
        return 0;
    filter_empty = 0;
    return "NONE FIT";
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
    u32 bpm = 0, key = 0, sort = selected_sort(), loaded = loaded_id();
    int from = n, fits;

    if (!track_list_on() || !open_values(id, &bpm, &key))
        return n;
    if (id != loaded) {
        fits = browse_keys_fit(key, loaded_key(loaded)) | browse_bpm_fits(bpm, playing_bpm()) << 1;
        if (fits)
            out[n++] = (u16)" =:+"[fits];
    }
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

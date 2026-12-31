/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Shared metadata over USBdjLink for CDJ-350 MAIN 1.14.
 *
 * Wire-compatible with the CDJ-850 shared_media.c: played marks, cue edits,
 * History and Tag List. The CDJ-350 has no MEMORY/DELETE/CALL keys and its
 * stock MAIN does not reference the ANLZ cue writers, so local memory-cue
 * edits are not possible here; the cue fields stay in the wire layout so the
 * protocol is unchanged, and the bridge's shared cue file serves the 350's
 * own ANLZ reads. Played marks, History and Tag List are shared as on the 850.
 */
#include "c350_ui.h"
#include "shared_media.h"
#include "tempo_sync.h"

enum {
    EDIT_QUEUE = 32, PLAYED_CAPACITY = 2048, PLAYED_PAGE = 16, MAX_CUES = 10,
    MARK_PLAYED = 1, SAVE_CUE = 2, DELETE_CUE = 3, RECORD_HISTORY = 4,
    TAG_ADD = 5, TAG_REMOVE = 6,
    HISTORY_USB = 3, /* the medium of drive C, which the link serves */
    TAG_PAGE = 16, TAG_INBOX = 64, TAG_CAPACITY = 1024, TAG_TRIES = 8, TAG_WAIT = 64,
    TAG_REMOVED = 0x80000000u,
};

/* Keep the 850 wire layout exactly: the bridge speaks this structure. */
struct cue {
    u32 flags, frame, end, position[4];
};
struct cue_list {
    u32 count;
    struct cue cue[MAX_CUES];
};
struct edit {
    u32 serial, operation, track;
    struct cue cue;
    struct cue_list before;
    u16 path[64];
};
static union {
    struct {
        u32 query;
        struct edit edit;
        u32 tag_cursor;
    } request;
    struct {
        u32 count, played[PLAYED_PAGE], revision;
        struct cue_list cues;
        u32 tag_count, tags[TAG_PAGE]; /* track, or track | TAG_REMOVED */
        u32 history; /* the bridge's HISTORY playlist, 0 while it has none */
    } response;
    u8 bytes[SHARED_MEDIA_BYTES];
} wire;

typedef char shared_media_request_fits[
    (sizeof(wire.request) <= SHARED_MEDIA_BYTES) ? 1 : -1];
typedef char shared_media_response_fits[
    (sizeof(wire.response) <= SHARED_MEDIA_BYTES) ? 1 : -1];

static struct edit edits[EDIT_QUEUE];
static volatile u32 head, tail;
static u32 serial;
static volatile u32 enabled;
static volatile u32 wanted_track;
static u32 requested_track, sent_serial;
static u32 played_cursor;
static volatile u32 played_revision;
static volatile u32 played_ids[PLAYED_CAPACITY];
static u16 current_anlz_path[64];
/* The bridge's Tag List event stream: how much of it this deck has taken,
 * events waiting for the UI task, and what this deck's list holds. */
static u32 tag_cursor;
static volatile u32 tag_inbox[TAG_INBOX];
static volatile u32 tag_in_head, tag_in_tail;
static u32 tag_tries, tag_wait;
static volatile u32 tagged[TAG_CAPACITY];
static volatile u32 tagged_count;
static volatile u32 tag_pending; /* the inbox event being applied */
/* The bridge's HISTORY playlist as this deck mounted the drive; -1 not told yet. */
static volatile u32 mounted_history;

void shared_media_reset(int active)
{
    unsigned i;
    u32 sr = c350_irq_save();

    enabled = 0;
    head = tail = 0;
    wanted_track = 0;
    played_cursor = 0;
    played_revision = 0;
    current_anlz_path[0] = 0;
    tag_cursor = tag_in_head = tag_in_tail = tag_tries = tag_wait = 0;
    tagged_count = 0;
    tag_pending = 0;
    mounted_history = 0xFFFFFFFFu;
    c350_irq_restore(sr);
    if (active) {
        for (i = 0; i < PLAYED_CAPACITY; i++)
            played_ids[i] = 0;
        enabled = 1;
    }
}

static volatile u32 *played_slot(u32 track)
{
    unsigned first = (track ^ (track >> 12)) & (PLAYED_CAPACITY - 1);
    unsigned index = first;

    do {
        if (!played_ids[index] || played_ids[index] == track)
            return &played_ids[index];
        index = (index + 1) & (PLAYED_CAPACITY - 1);
    } while (index != first);
    return 0;
}

int usbb_shared_was_played(u32 track)
{
    volatile u32 *slot;

    if (!enabled || !track)
        return 0;
    slot = played_slot(track);
    return slot && *slot == track;
}

u32 usbb_shared_played_revision(void)
{
    return enabled ? played_revision : 0;
}

static int enqueue(u32 operation, u32 track)
{
    struct edit *edit;
    unsigned i;
    u32 sr = c350_irq_save();

    if (!enabled || head - tail == EDIT_QUEUE) {
        c350_irq_restore(sr);
        return 0;
    }
    edit = &edits[head % EDIT_QUEUE];
    if (!++serial)
        ++serial;
    edit->serial = serial;
    edit->operation = operation;
    edit->track = track;
    for (i = 0; i < 64; i++)
        edit->path[i] = current_anlz_path[i];
    head++;
    c350_irq_restore(sr);
    return 1;
}

int usbb_shared_mark_played(u32 track)
{
    return !enabled || usbb_shared_was_played(track) || enqueue(MARK_PLAYED, track);
}

u8 *shared_media_prepare(u32 *cursor)
{
    unsigned i;
    u32 sr;

    if (!enabled)
        return 0;
    for (i = 0; i < SHARED_MEDIA_BYTES; i++)
        wire.bytes[i] = 0;
    sr = c350_irq_save();
    wire.request.query = requested_track = wanted_track;
    sent_serial = 0;
    if (head != tail) {
        wire.request.edit = edits[tail % EDIT_QUEUE];
        sent_serial = wire.request.edit.serial;
    } else {
        for (i = 0; i < 64; i++)
            wire.request.edit.path[i] = current_anlz_path[i];
    }
    *cursor = played_cursor;
    wire.request.tag_cursor = tag_cursor;
    c350_irq_restore(sr);
    return wire.bytes;
}

void shared_media_received(void)
{
    unsigned i, count = wire.response.count;
    u32 sr;

    if (count > PLAYED_PAGE || wire.response.cues.count > MAX_CUES ||
        wire.response.tag_count > TAG_PAGE)
        return;
    sr = c350_irq_save();
    if (mounted_history == 0xFFFFFFFFu)
        mounted_history = wire.response.history;
    if (count) {
        for (i = 0; i < count; i++) {
            u32 track = wire.response.played[i];
            volatile u32 *slot = played_slot(track);

            if (slot)
                *slot = track;
        }
        played_cursor += count;
        played_revision++;
    }
    /* Take the page only whole, so the cursor never skips an event. */
    if (TAG_INBOX - (tag_in_head - tag_in_tail) >= wire.response.tag_count) {
        for (i = 0; i < wire.response.tag_count; i++)
            tag_inbox[tag_in_head++ % TAG_INBOX] = wire.response.tags[i];
        tag_cursor += wire.response.tag_count;
    }
    if (head != tail && edits[tail % EDIT_QUEUE].serial == sent_serial)
        tail++;
    c350_irq_restore(sr);
}

int shared_media_pending(void)
{
    return enabled && head != tail;
}

static u32 current_track(void)
{
    const volatile u16 *src;
    unsigned i;
    u32 state, row, track;

    current_anlz_path[0] = 0;
    if (!enabled || C350_SOURCE_INDEX != 2 || !C350_IS_USB_MODE)
        return 0;
    state = C350_PLAYER_STATE;
    if (state < C350_STATE_PLAYING || state > C350_STATE_CUED)
        return 0;
    row = c350_record_of_track(USBB_LOADED_TRACK);
    track = row ? C350_REC_ID(row) : 0;
    if (track == 0xFFFFFFFFu)
        return 0;
    if (track) {
        src = (const volatile u16 *)(row + C350_DB_RECORD_ANLZ_PATH);
        for (i = 0; i < 63; i++) {
            current_anlz_path[i] = src[i];
            if (!src[i])
                break;
        }
        current_anlz_path[63] = 0;
    }
    return track;
}

static int tagged_index(u32 track)
{
    unsigned i;

    for (i = 0; i < tagged_count; i++)
        if (tagged[i] == track)
            return (int)i;
    return -1;
}

/* Record what this deck's list now holds. Callers hold interrupts off. */
static void note_tag(u32 track, int add)
{
    int index = tagged_index(track);

    if (add && index < 0 && tagged_count < TAG_CAPACITY) {
        tagged[tagged_count++] = track;
    } else if (!add && index >= 0) {
        for (; (u32)index + 1 < tagged_count; index++)
            tagged[index] = tagged[index + 1];
        tagged_count--;
    }
}

static u32 open_handle(u32 ctx)
{
    u32 i, handle;

    for (i = 0; ctx && i < C350_TAG_VIEWS; i++) {
        handle = C350_U32(ctx + C350_TAG_HANDLES_OFFSET + 4u * i);
        if (handle >= 0x0C000000u && handle < 0x0E000000u && !(handle & 3u) && C350_U32(handle))
            return handle;
    }
    return 0;
}

/* Apply one bridge event at a time through the stock client, as TAG TRACK
 * does, from the UI task that owns the clients. The DB server makes the
 * change later in its own task, so the event stays in flight until the
 * sector hook has recorded it in the mirror, and is sent again after
 * TAG_WAIT ticks, at most TAG_TRIES times. No client is open outside the
 * browser, so an event may wait for one. */
static void apply_tag(void)
{
    u32 event, track, handle, ctx, sr;
    int add;

    if (tag_in_head == tag_in_tail || C350_SOURCE_INDEX != 2 || !C350_IS_USB_MODE)
        return;
    sr = c350_irq_save();
    event = tag_inbox[tag_in_tail % TAG_INBOX];
    track = event & ~TAG_REMOVED;
    add = !(event & TAG_REMOVED);
    if (!track || (tagged_index(track) >= 0) == add || tag_tries >= TAG_TRIES) {
        int applied = track && tag_tries && (tagged_index(track) >= 0) == add;

        tag_in_tail++;
        tag_tries = tag_wait = 0;
        tag_pending = 0;
        c350_irq_restore(sr);
        if (applied) {
            ctx = C350_TAG_CONTEXT;
            if (ctx)
                C350_TAG_REFRESH(ctx);
        }
        return;
    }
    c350_irq_restore(sr);
    if (tag_wait) {
        tag_wait--;
        return;
    }
    ctx = C350_TAG_CONTEXT;
    handle = open_handle(ctx);
    if (!handle)
        return;
    tag_tries++;
    tag_wait = TAG_WAIT;
    tag_pending = event;
    C350_TAG_CLIENT(handle, 6, track, (u32)add);
}

void shared_media_tick(void)
{
    wanted_track = current_track();
    apply_tag();
}

/* DB message 0x3001, before the first play of a mount: the stock player begins a
 * HISTORY nnn of its own. Where the bridge's History was on the drive already,
 * that would be a second one with the same tracks, so the deck uses the
 * bridge's instead. */
u32 usbb_create_history(u32 db, u32 medium)
{
    u32 playlist = mounted_history;

    if (medium != HISTORY_USB || !enabled || !playlist || playlist == 0xFFFFFFFFu)
        return C350_FN_CREATE_HISTORY(db, medium);
    C350_U32(db + C350_DB_HISTORY_PLAYLISTS + medium * 4u) = playlist;
    return 0;
}

/* The bridge appends each play to one History for every linked deck and saves it
 * in export.pdb. A deck that uses that playlist reads the new row from the drive,
 * so a row of its own would show the track twice. */
u32 usbb_record_history(u32 playlist, u32 track, u32 medium)
{
    u32 result = 0;

    if (medium != HISTORY_USB || !enabled || playlist != mounted_history)
        result = C350_FN_RECORD_HISTORY(playlist, track, medium);
    if (medium == HISTORY_USB && track && track != 0xFFFFFFFFu)
        enqueue(RECORD_HISTORY, track);
    return result;
}

/* DB message 0x3002: the deck's DB server adds (add 1) or removes (add 0) one
 * track of a medium's Tag List. slot is 0x0008MM01, MM the medium. */
u32 usbb_prepare_toggle(u32 db, u32 slot, u32 track, u32 add)
{
    u32 result = C350_FN_PREPARE_TOGGLE(db, slot, track, add);
    u32 sr;
    int echo;

    if (!enabled || ((slot >> 8) & 0xFFu) != HISTORY_USB || !track || track == 0xFFFFFFFFu)
        return result;
    /* A change the bridge sent is the in-flight event; only a local one
     * goes back to the bridge. */
    sr = c350_irq_save();
    note_tag(track, (add & 0xFFu) != 0);
    echo = tag_pending == (track | ((add & 0xFFu) ? 0 : TAG_REMOVED));
    c350_irq_restore(sr);
    if (!echo)
        enqueue((add & 0xFFu) ? TAG_ADD : TAG_REMOVE, track);
    return result;
}

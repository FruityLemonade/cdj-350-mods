/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * peer_wave.c: the other deck's waveform and its place in the track, for the
 * stacked waveforms (waveform.c draws them).
 *
 * The bridge passes both on (USBdjLink src/wave.rs). A deck uploads the
 * detailed waveform that wave_ext.c read, and fetches the other deck's, in
 * 4 KB requests from the poll task, only while enough audio is buffered. The
 * place goes over EP0 about every 64 ms; in between it moves on with the speed.
 * On the wire it is moving << 31 | speed << 21 | revision << 17 | frame.
 */
#include "peer_wave.h"
#include "beat_clock.h"

/* waveform's; without that mod there is nothing to pass on or draw. */
int waveform_ext_ready(int track) __attribute__((weak));
u32 waveform_ext_export(u32 *frames, u32 *shift) __attribute__((weak));
extern u8 waveform_ext_bar[32] __attribute__((weak));
extern volatile u32 waveform_ext_gen __attribute__((weak));

/* Below wave_ext.c's part of the loader region, as large as it. */
#define PEER_DATA       0x0DF50000u
#define PEER_DATA_BYTES 0xF000u

const u32 payload_ceiling_usbb_link __attribute__((used)) = PEER_DATA;

enum {
    WAVE_PUT = 5, WAVE_GET = 6, SECTOR = 512, CHUNK = 4096, BAR_AT = 32,
    WAVE_MAGIC = 0x55444A57, REPLY_MAGIC = 0x55444A56,      /* UDJW, UDJV */
    NO_FRAME = 0x1FFFF, MOVING = 0x8000, PLACE_MAX_AGE_MS = 400,
    AHEAD = 75,                                             /* 1 s of audio */
};
#define LOADED_TRACK    C350_S16(0x0C7E4D38)
#define BUFFERED        C350_U16(0x0C7E4F36)    /* ring sectors ahead of playback */
#define delay_ms        C350_FN(0x0C0C2AF0, void, (u32 ms))

u8 usbb_peer_bar[32];
volatile u32 usbb_wave_puts, usbb_wave_gets;    /* evidence: whole waveforms sent and fetched */

static u8 head[SECTOR] __attribute__((aligned(4)));
static u32 put_gen, put_at, put_bytes;          /* the upload: put_at of put_bytes, 0 = none yet */
static s32 put_track = -1;
static u32 get_revision, get_at, get_bytes;     /* the same of the download */
static volatile u32 peer_revision, peer_frames, peer_shift;     /* revision 0 = none */
static volatile u32 place_wire = NO_FRAME, place_at;
static volatile u32 own_frame = ~0u, own_speed, own_at;

static void put32(u8 *p, u32 v)
{
    p[0] = v >> 24;
    p[1] = v >> 16;
    p[2] = v >> 8;
    p[3] = v;
}

static u32 get32(const u8 *p)
{
    return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
}

static u32 own_playing_speed(void)
{
    s32 speed = 10000 + c350_effective_pitch();

    return speed > 0 ? (u32)speed * PEER_SPEED_ONE / 10000u : 0u;
}

static int own_moving(void)
{
    u8 state = C350_PLAYER_STATE;

    return (state == C350_STATE_PLAYING || state == C350_STATE_LOOPING) && C350_AUDIO_STATE == 3u &&
           !C350_AUDIO_REVERSE && !C350_SPEED_SUBSTATE;
}

void usbb_wave_tick(void)
{
    u8 state = C350_PLAYER_STATE;
    u32 frame = ~0u, speed = own_playing_speed(), sr;

    if (C350_SOURCE_INDEX == 2u && C350_IS_USB_MODE == 1u && state >= C350_STATE_PLAYING && state < 10u)
        frame = usbb_play_ms() * 3u / 40u;
    if (own_moving())
        speed |= MOVING;
    sr = c350_irq_save();
    own_frame = frame;
    own_speed = speed;
    own_at = C350_TICK_MS;
    c350_irq_restore(sr);
}

void usbb_wave_serve(u32 wire, u8 *reply)
{
    u32 now = C350_TICK_MS;

    place_wire = wire;
    place_at = now;
    put32(reply, REPLY_MAGIC);
    put32(reply + 4, wire);
    put32(reply + 8, own_frame);
    put32(reply + 12, own_speed << 16 | C350_U16(0x0C7E4D38));
    put32(reply + 16, now - own_at);
}

void usbb_wave_reset(void)
{
    peer_revision = 0;
    place_wire = NO_FRAME;
    own_frame = ~0u;
    put_track = -1;
    put_bytes = put_at = 0;
    get_revision = get_bytes = get_at = 0;
}

/* The next request must not keep the decoder or the keys waiting. */
static int may_go_on(void)
{
    if (usbb_link_leaving() || (C350_PLAYER_STATE == C350_STATE_PLAYING && BUFFERED < AHEAD))
        return 0;
    delay_ms(3);                                /* the file task's turn on the link */
    return 1;
}

static u32 chunk(u32 left)
{
    left = (left + SECTOR - 1u) & ~(SECTOR - 1u);
    return left < CHUNK ? left : CHUNK;
}

static void upload(void)
{
    s32 track = LOADED_TRACK;
    u32 data, frames, shift, i, n;

    if (&waveform_ext_ready == 0 || !waveform_ext_ready(track))
        return;
    if (put_track != track || put_gen != waveform_ext_gen) {
        put_gen = waveform_ext_gen;
        data = waveform_ext_export(&frames, &shift);
        for (i = 0; i < SECTOR; i++)
            head[i] = 0;
        put_bytes = (frames + (1u << shift) - 1u) >> shift;
        put_at = 0;
        put32(head, WAVE_MAGIC);
        put32(head + 4, (u16)track);
        put32(head + 8, frames);
        put32(head + 12, shift);
        put32(head + 16, put_bytes);
        for (i = 0; i < 32u; i++)
            head[BAR_AT + i] = waveform_ext_bar[i];
        put_track = -1;
        if (put_bytes == 0 || !may_go_on() || usbb_link_xfer(WAVE_PUT, 1, 0, head, SECTOR))
            return;
        put_track = track;
    }
    data = waveform_ext_export(&frames, &shift);
    while (put_at < put_bytes && may_go_on()) {
        n = chunk(put_bytes - put_at);
        if (put_gen != waveform_ext_gen || !waveform_ext_ready(track) ||
            usbb_link_xfer(WAVE_PUT, 1, 1u + put_at / SECTOR, (u8 *)(data + put_at), n)) {
            put_track = -1;                     /* another track: start over */
            return;
        }
        put_at += n;
        if (put_at >= put_bytes)
            usbb_wave_puts++;
    }
}

static void download(void)
{
    u32 revision, i, n;

    if (!may_go_on() || usbb_link_xfer(WAVE_GET, 1, 0, head, SECTOR) || get32(head) != WAVE_MAGIC)
        return;
    revision = get32(head + 4) >> 16;
    if (revision == peer_revision)
        return;
    if (revision != get_revision) {
        get_revision = revision;
        get_at = 0;
        get_bytes = get32(head + 16);
    }
    if (revision == 0 || get_bytes == 0 || get_bytes > PEER_DATA_BYTES || get32(head + 12) > 8u)
        return;
    peer_revision = 0;                          /* the picture goes while its data changes */
    while (get_at < get_bytes) {
        if (!may_go_on())
            return;
        n = chunk(get_bytes - get_at);
        if (usbb_link_xfer(WAVE_GET, revision, 1u + get_at / SECTOR, (u8 *)(PEER_DATA + get_at), n)) {
            get_revision = 0;
            return;
        }
        get_at += n;
    }
    for (i = 0; i < 32u; i++)
        usbb_peer_bar[i] = head[BAR_AT + i] > 7u ? 7u : head[BAR_AT + i];
    peer_frames = get32(head + 8);
    peer_shift = get32(head + 12);
    peer_revision = revision;
    usbb_wave_gets++;
}

void usbb_wave_exchange(void)
{
    if (&waveform_ext_ready == 0)
        return;
    upload();
    download();
}

u8 usbb_peer_frame(u32 frame)
{
    if (frame >= peer_frames)
        return 0u;
    return C350_U8(PEER_DATA + (frame >> peer_shift));
}

int usbb_peer_view(c350_peer_view *v)
{
    u32 sr = c350_irq_save(), wire = place_wire, age = C350_TICK_MS - place_at, speed;

    c350_irq_restore(sr);
    v->local = (s32)(usbb_play_ms() * 24u / 5u);
    v->speed = own_playing_speed();
    if (v->speed == 0u)
        v->speed = 1u;
    v->gen = peer_revision;
    v->clock = usbb_phase_peer();
    if (peer_revision == 0u || age > PLACE_MAX_AGE_MS || (wire & NO_FRAME) == NO_FRAME ||
        (wire >> 17 & 15u) != (peer_revision & 15u))
        return v->clock ? PEER_BEATS : PEER_NONE;
    speed = wire >> 21 & 1023u;
    v->peer = (s32)((wire & NO_FRAME) * PEER_FRAME);
    if (wire >> 31)
        v->peer += (s32)(age * speed * 3u / 320u);
    v->ratio = speed * PEER_RATIO_ONE / v->speed;
    if (v->ratio == 0u)
        v->ratio = 1u;
    if (v->ratio > 8u * PEER_RATIO_ONE)
        v->ratio = 8u * PEER_RATIO_ONE;
    return PEER_WAVE;
}

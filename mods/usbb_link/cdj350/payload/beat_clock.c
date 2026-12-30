/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The beat clock of the CDJ-850's phase_meter.c, on the CDJ-350's grid and ring. */
#include "c350_ui.h"
#include "beat_clock.h"
#include "tempo_sync.h"

#define PM_GRID_VALID   C350_GRID_WINDOW_OK
#define DSP_SPEED_ONE  0x080000u
#define DSP_SPEED_MASK 0x3FFFFFu /* SHI word 1 without Master Tempo */

/* Read the resident PQTZ window without paging it in from the USB volume. */
static int pm_grid_position(u32 ms, u32 *window, u32 *count, u32 *index)
{
    u32 page = C350_GRID_WINDOW_INDEX;
    u32 first = page * 500u, total = C350_GRID_BEAT_COUNT;
    u32 n, lo, hi;

    if (C350_IS_USB_MODE != 1 || PM_GRID_VALID != 1u || total <= first)
        return 0;
    n = total - first;
    if (n > 1000u)
        n = 1000u;
    if ((ms < C350_GRID_TIME_MS(0) && page != 0u) ||
        (ms >= C350_GRID_TIME_MS(n - 1u) && first + n < total))
        return 0;

    lo = 0;
    hi = n;
    while (hi - lo > 1u) {
        u32 mid = (lo + hi) / 2u;
        if (C350_GRID_TIME_MS(mid) <= ms)
            lo = mid;
        else
            hi = mid;
    }
    *window = page;
    *count = n;
    *index = lo;
    return 1;
}

static u32 pm_beat_duration(u32 index, u32 count, u32 start)
{
    u32 next = index + 1u < count ? C350_GRID_TIME_MS(index + 1u) : 0;
    u32 bpm = C350_GRID_BPM100(index);
    u32 duration = next > start ? next - start : bpm ? 6000000u / bpm : 0;

    return duration >= 50u && duration <= 6000u ? duration : 0;
}

/* Playing: the block the feeder reads next (1.9 ms), which play_frame trails
 * by up to about 19 ms. Stopped, or with a pointer outside its sector: the
 * frame, because the pause stutter moves the pointer. */
static u32 pm_current_ms(void)
{
    u8 state = C350_PLAYER_STATE;

    if ((state == C350_STATE_PLAYING || state == C350_STATE_LOOPING) &&
        C350_AUDIO_STATE == 3u) {
        u32 sr, s, ptr, base, pos = 0u;
        int have = 0;

        sr = c350_irq_save();
        s = (u32)C350_RING_READ_INDEX;
        ptr = C350_PCM_READ_PTR;
        base = C350_PCM_RING_BASE + s * C350_PCM_SECTOR_BYTES;
        if (s < C350_PCM_RING_SLOTS && ptr >= base && ptr < base + C350_PCM_SECTOR_BYTES) {
            pos = c350_read_pos();
            have = pos < 0x10000000u;
        }
        c350_irq_restore(sr);
        if (have)
            return (pos / 21u) * 40u + ((pos % 21u) * 40u + 10u) / 21u;
    }
    return C350_PLAY_FRAME * 40u / 3u;
}

static u32 pm_grid_clock(u32 *base_bpm, u32 speed)
{
    u32 ms = pm_current_ms();
    u32 window, n, index, start, duration, beat, bpm;
    s32 offset;

    *base_bpm = 0;
    if (!pm_grid_position(ms, &window, &n, &index))
        return 0;
    start = C350_GRID_TIME_MS(index);
    beat = C350_GRID_BEAT_IN_BAR(index);
    if (beat < 1u || beat > 4u)
        return 0;
    duration = pm_beat_duration(index, n, start);
    if (!duration)
        return 0;
    bpm = C350_GRID_BPM100(index);
    if (PM_GRID_VALID != 1u || C350_GRID_WINDOW_INDEX != window)
        return 0;
    *base_bpm = bpm ? bpm : (6000000u + duration / 2u) / duration;
    offset = (s32)(ms - start) % (s32)(4u * duration);
    if (offset < 0)
        offset += 4u * duration;
    if (speed) {
        u32 period = (duration * DSP_SPEED_ONE + speed / 2u) / speed;
        u32 phase = ((beat - 1u) * PHASE_BEAT + (u32)offset * PHASE_BEAT / duration) & PHASE_MASK;
        if (period >= 100u && period <= 3000u)
            return phase << 16 | period;
    }
    return 0;
}

static int pm_snap_delta(u32 pos, u32 phase, u32 index, u32 count, s32 *delta)
{
    u32 start = C350_GRID_TIME_MS(index);
    u32 duration = pm_beat_duration(index, count, start);
    /* Seven PCM blocks per 75 Hz frame gives 21 blocks per 40 ms. */
    u32 scale = 40u * PHASE_BEAT;
    u32 target;

    if (!duration)
        return 0;
    target = start / 40u * 21u +
        (((start % 40u) * PHASE_BEAT + duration * phase) * 21u + scale / 2u) / scale;
    *delta = (s32)target - (s32)pos;
    return 1;
}

/* Find the closest occurrence of the master's fractional beat. Adjacent
 * intervals can have different lengths on a variable grid. */
int usbb_grid_snap_delta(u32 pos, u32 phase, s32 *delta)
{
    u32 ms = pos / 21u * 40u + pos % 21u * 40u / 21u;
    u32 window, n, index;
    s32 current, adjacent;

    if (!pm_grid_position(ms, &window, &n, &index) ||
        !pm_snap_delta(pos, phase, index, n, &current))
        return 0;
    if (((current < 0 && index + 1u < n) || (current > 0 && index > 0)) &&
        pm_snap_delta(pos, phase, current < 0 ? index + 1u : index - 1u, n, &adjacent)) {
        s32 distance = current < 0 ? -current : current;
        s32 other_distance = adjacent < 0 ? -adjacent : adjacent;
        if (other_distance < distance)
            current = adjacent;
    } else {
        /* Don't substitute a long jump when the nearest occurrence could
         * lie outside the resident grid or before the first beat. */
        u32 duration = pm_beat_duration(index, n, C350_GRID_TIME_MS(index));
        if ((u32)(current < 0 ? -current : current) > duration * 21u / 80u)
            return 0;
    }
    if (PM_GRID_VALID != 1u || C350_GRID_WINDOW_INDEX != window)
        return 0;
    *delta = current;
    return 1;
}

u32 usbb_grid_clock(void)
{
    u32 base;

    return pm_grid_clock(&base, DSP_SPEED_ONE);
}

u32 usbb_grid_bpm100(void)
{
    u32 base;

    pm_grid_clock(&base, DSP_SPEED_ONE);
    return base;
}

u32 usbb_phase_sample(u32 *bpm100)
{
    u8 state = C350_PLAYER_STATE;

    *bpm100 = 0;
    if ((state == C350_STATE_PLAYING || state == C350_STATE_LOOPING) &&
        C350_AUDIO_STATE == 3 && !C350_AUDIO_REVERSE && !C350_SPEED_SUBSTATE) {
        /* The phase estimate follows the stock DSP rate during a rim nudge.
         * Keep BPM at the underlying pitch so the follower's tempo stays put. */
        u32 base, clock = pm_grid_clock(&base, C350_DSP_TARGET_SPEED & DSP_SPEED_MASK);
        if (clock)
            *bpm100 = usbb_playing_bpm100(base);
        return clock;
    }
    return 0;
}

u32 usbb_beat_clock(void)
{
    u32 base;

    if (C350_AUDIO_STATE == 3 && !C350_AUDIO_REVERSE && !C350_SPEED_SUBSTATE &&
        !C350_JOG_TOUCHED && !(C350_KEY_K0 & (C350_K0_CUE | C350_K0_REV |
                                        C350_K0_SEARCH_REV | C350_K0_SEARCH_FWD)))
        return pm_grid_clock(&base, C350_DSP_TARGET_SPEED & DSP_SPEED_MASK);
    return 0;
}

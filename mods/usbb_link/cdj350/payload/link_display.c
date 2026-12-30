/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * link_display.c: what a deck on the USB link shows about sync, on the
 * CDJ-350's FL display and lamps. Called from the shared panel packer
 * (common/c350_ui.c) at the end of every display pass, after stock staged the
 * digits, lamps and dots and before they go to the panel.
 *
 *   BPM, TEMPO    while sync has the pitch: what the deck plays at, not the fader
 *   LOCK sign     on in Beat Sync, flashing in Tempo Sync and while sync waits
 *   PC lamp       lit on the sync master (stock keeps it dark in link mode)
 *   phase meter   the two rows of the stock page: the other deck's beats above,
 *                 this deck's below, one bar wide, now in the middle
 *
 * The staging record 0x0C9B8170 is copied by the packer 0x0C069058; digits are
 * coded with the stock table 0x0C140228 (index 10 = blank) as 0x0C0670F2 and
 * 0x0C067388 do.
 */
#include "c350_ui.h"
#include "beat_clock.h"
#include "tempo_sync.h"

#define STAGING(i)      C350_U8(0x0C9B8170u + (i))
#define DIGIT(d)        C350_U8(0x0C140228u + (d))
enum {
    TEMPO_UNITS = 16, TEMPO_TENS, TEMPO_HUNDREDS,           /* lowest digit first */
    BPM_TENTHS = 20, BPM_UNITS, BPM_TENS, BPM_HUNDREDS,
    POINTS = 28, SIGNS = 31, LAMPS = 32, BLANK = 10,
    POINT_BPM = 0x08, POINT_WIDE = 0x10, POINT_TEMPO = 0x20,
    SIGN_ON = 0x02, SIGN_PLUS = 0x01, SIGN_LOCK = 0x08, SIGN_THOUSAND = 0x80,
    LAMP_PC = 0x04,
};

/* 0x0C0670F2 shows something else in the TEMPO digits, or nothing. */
#define TEMPO_DIGITS_STOCK \
    (C350_U8(0x0CD48C02) != 1u && C350_U8(0x0CD48C1B) == 0u && C350_U8(0x0C9B8DC4) == 0u)

static void show_bpm(u32 tenths)
{
    u32 hundreds, tens;

    if (tenths > 9999u)
        tenths = 9999u;
    hundreds = tenths / 1000u;
    tens = tenths / 100u % 10u;
    STAGING(BPM_HUNDREDS) = DIGIT(hundreds ? hundreds : BLANK);
    STAGING(BPM_TENS) = DIGIT(hundreds || tens ? tens : BLANK);
    STAGING(BPM_UNITS) = DIGIT(tenths / 10u % 10u);
    STAGING(BPM_TENTHS) = DIGIT(tenths % 10u);
}

static void show_tempo(s32 pitch)
{
    u32 value = (u32)(pitch < 0 ? -pitch : pitch), wide = C350_PITCH_WIDE == 1u;
    u8 signs = STAGING(SIGNS) & (u8)~(SIGN_ON | SIGN_PLUS | SIGN_THOUSAND);

    if (wide)
        value /= 10u;
    if (pitch > 0)
        signs |= SIGN_ON | SIGN_PLUS;
    else if (pitch < 0)
        signs |= SIGN_ON;
    if (value >= 1000u) {
        signs |= SIGN_THOUSAND;
        value = (value - 1000u) % 1000u;
        STAGING(TEMPO_HUNDREDS) = DIGIT(value / 100u);
    } else {
        STAGING(TEMPO_HUNDREDS) = wide && value < 100u ? 0u : DIGIT(value / 100u);
    }
    STAGING(TEMPO_TENS) = DIGIT(value / 10u % 10u);
    STAGING(TEMPO_UNITS) = DIGIT(value % 10u);
    STAGING(SIGNS) = signs;
    STAGING(POINTS) = (STAGING(POINTS) & (u8)~(POINT_WIDE | POINT_TEMPO)) |
                      (wide ? POINT_WIDE : POINT_TEMPO);
}

/* ---- phase meter ---- */

#define METER_PAGE      C350_U8(0x0C9B8ABF)
#define CELLS_ROW1      ((volatile u8 *)0x0C9B89F4)
#define CELLS_ROW2      ((volatile u8 *)0x0C9B8A48)
enum { CELLS = 13, CELL_COLUMNS = 5, CELL_BYTES = 6, COLUMNS = CELLS * CELL_COLUMNS,
       NOW = COLUMNS / 2, BEATS = 4, DOTS = 7 };

extern volatile u32 waveform_view __attribute__((weak));    /* its views use the same page */

static int meter_shown(void)
{
    u32 utility = C350_U8(0x0C1CAF1A);

    return METER_PAGE == 1u && C350_U8(0x0C1CAF1D) != 1u && utility != 2u && utility != 3u &&
           C350_U8(0x0C9B8AEB) == 0u && (&waveform_view == 0 || waveform_view == 0u);
}

/* One row of 65 x 7 dots: a line for each beat of the bar around now, the
 * first beat over the whole row, the others from the edge the two rows share.
 * One dot marks now in the gaps. A cell is 5 x 7 dots, bottom row first. */
static void draw_beats(volatile u8 *cells, u32 clock, int upper)
{
    u8 columns[COLUMNS];
    unsigned i, c, row, beat;

    for (i = 0; i < COLUMNS; i++)
        columns[i] = 0;
    columns[NOW] = 1u << (upper ? 0 : DOTS - 1);
    for (beat = 0; beat < BEATS; beat++) {
        unsigned distance = (beat * PHASE_BEAT - (clock >> 16)) & PHASE_MASK;
        unsigned column = (NOW + (distance * COLUMNS + PHASE_BAR / 2u) / PHASE_BAR) % COLUMNS;

        columns[column] = beat == 0 ? 0x7Fu : upper ? 0x0Fu : 0x78u;
    }
    for (i = 0; i < CELLS; i++) {
        u8 out[CELL_BYTES] = {0};

        for (c = 0; c < CELL_COLUMNS; c++)
            for (row = 0; row < DOTS; row++)
                if (columns[i * CELL_COLUMNS + c] & (1u << row)) {
                    unsigned bit = row * CELL_COLUMNS + (CELL_COLUMNS - 1u - c);

                    out[bit / 8u] |= (u8)(1u << (bit % 8u));
                }
        for (c = 0; c < CELL_BYTES; c++)
            cells[i * CELL_BYTES + c] = out[c];
    }
}

void c350_usbb_link_readouts(void)
{
    u32 base, peer, local;
    unsigned flags;
    s32 pitch;

    if (usbb_tempo_on_display(&pitch)) {
        base = usbb_grid_bpm100();
        if (base && (STAGING(POINTS) & POINT_BPM))
            show_bpm((usbb_playing_bpm100(base) + 5u) / 10u);
        if (TEMPO_DIGITS_STOCK)
            show_tempo(pitch);
    }
    if (!usbb_link_mode())
        return;
    flags = usbb_tempo_flags();
    if ((flags & TEMPO_FLAGS_REQUESTED) &&
        ((flags & (TEMPO_FLAGS_FOLLOWING | TEMPO_FLAGS_BEAT_SYNC)) ==
             (TEMPO_FLAGS_FOLLOWING | TEMPO_FLAGS_BEAT_SYNC) || (C350_TICK_MS & 0x200u)))
        STAGING(SIGNS) |= SIGN_LOCK;
    if (usbb_sync_master)
        STAGING(LAMPS) |= LAMP_PC;
    if (meter_shown() && (peer = usbb_phase_peer()) != 0 && (local = usbb_grid_clock()) != 0) {
        draw_beats(CELLS_ROW1, peer, 1);
        draw_beats(CELLS_ROW2, local, 0);
    }
}

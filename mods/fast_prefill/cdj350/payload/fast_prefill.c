/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * fast_prefill (CDJ-350 MAIN 1.14): the audio task's prefill after a USB CALL
 * is fast_prefill_sectors (180, 2.4 s) instead of 400 (5.33 s). Pool
 * 0x0C0E19A4, see ../patch.py. Any other request passes unchanged.
 *
 * Context: AudioTask; no RTOS calls.
 */
#include "c350.h"

#define FP_REQUEST C350_FN(0x0C00980E, void, (int kind, int p2, u32 max, u32 pos, u32 count, u32 start, int p7))
#define FP_STOCK  400u
#define FP_SLOT   120u
/* The CDJ-850's floor: 160 sectors became ready there, 140 did not. */
#define FP_MIN    180u

volatile u32 fast_prefill_sectors = FP_MIN;  /* 0 or >= 400: stock */
volatile u32 fast_prefill_count_last;        /* count of the last 400-from-120 request */
volatile u32 fast_prefill_shortened;         /* requests shortened */
volatile u32 fast_prefill_tick;              /* 1 ms tick of the last shortened request */

void fast_prefill_request(int kind, int p2, u32 max, u32 pos, u32 count, u32 start, int p7)
{
    u32 n = fast_prefill_sectors;

    if (kind == 4 && count == FP_STOCK && start == FP_SLOT) {
        if (n != 0u && n < FP_STOCK) {
            count = n < FP_MIN ? FP_MIN : n;
            fast_prefill_shortened++;
            fast_prefill_tick = C350_TICK_MS;
        }
        fast_prefill_count_last = count;
    }
    FP_REQUEST(kind, p2, max, pos, count, start, p7);
}

/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * loop_load_reset (CDJ-350 MAIN 1.14): loading a track forgets the previous
 * track's loop (see ../patch.py). The stock loop exit at the end of
 * player_track_load keeps the points for RELOOP/EXIT, so RELOOP would start
 * the old loop on the new track.
 */
#include "c350.h"

#define LLR_LOOP_EXIT   C350_FN(0x0C0CBF68, void, (u32, u32, u32, u32))
#define LLR_LOOP_EXISTS C350_U8(0x0CD48BD0)     /* the CDJ-850's 0x0CE6D0EC */
#define LLR_LOOP_FLAG2  C350_U8(0x0CD48BD2)     /* the CDJ-850's 0x0CE6D0EE */

void loop_load_reset_exit(u32 r4, u32 r5, u32 r6, u32 r7)
{
    LLR_LOOP_EXIT(r4, r5, r6, r7);
    LLR_LOOP_EXISTS = 0;
    LLR_LOOP_FLAG2 = 0;
}

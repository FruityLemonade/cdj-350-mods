/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * c350_tick.c -- the player's state tick on CDJ-350 MAIN 1.14, shared by the
 * mods that work in it: pool 0x0C0DA240 (stock 0x0C0D9006, read at 0x0C0DA190,
 * the first call of the state tick 0x0C0DA18E). It runs before the key handler
 * 0x0C0C826E, with this cycle's K0..K2 already built. Name 'c350_tick' in
 * PAYLOAD_COMMON.
 */
#include "c350.h"

void waveform_tick(void) __attribute__((weak, noinline));
void waveform_tick(void) {}

void usbb_link_tick(void) __attribute__((weak, noinline));
void usbb_link_tick(void) {}

void browse_key_tick(void) __attribute__((weak, noinline));
void browse_key_tick(void) {}

void c350_tick(void)
{
    C350_FN(0x0C0D9006, void, (void))();
    usbb_link_tick();
    browse_key_tick();
    waveform_tick();
}

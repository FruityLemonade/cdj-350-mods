/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * c350_peer.h -- the other deck on the USB link, for the stacked waveforms
 * (waveform.c). Implemented by usbb_link (peer_wave.c); weak stand-ins in
 * waveform.c serve a build without it.
 */
#ifndef C350_PEER_H
#define C350_PEER_H

#include "c350.h"

/* Places are in 1/64 of a 1/75 s frame of their own track. */
#define PEER_FRAME      64u
#define PEER_RATIO_ONE  1024u
#define PEER_SPEED_ONE  512u

enum { PEER_NONE, PEER_BEATS, PEER_WAVE };

typedef struct {
    s32 local;          /* where this deck plays */
    s32 peer;           /* where the other deck plays (PEER_WAVE) */
    u32 ratio;          /* the other deck's frames per frame of this one, 1024 = 1 (PEER_WAVE) */
    u32 gen;            /* changes with the other deck's waveform */
    u32 clock;          /* the other deck's beat clock (beat_clock.h, PEER_BEATS) */
    u32 speed;          /* this deck's speed, 512 = 1.0x */
} c350_peer_view;

int usbb_link_mode(void);
/* What is known of the other deck: PEER_*. v->local and v->speed always hold. */
int usbb_peer_view(c350_peer_view *v);
u8 usbb_peer_frame(u32 frame);      /* like waveform_ext_frame */
extern u8 usbb_peer_bar[32];        /* like waveform_ext_bar */

#endif

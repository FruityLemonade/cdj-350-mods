/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef USBB_PEER_WAVE_H
#define USBB_PEER_WAVE_H

#include "c350_peer.h"

enum { WAVE_BYTES = 20 };                   /* the EP0 exchange */

/* link.c */
int usbb_link_xfer(u32 type, unsigned drive, u32 sector, u8 *buf, u32 bytes);
int usbb_link_leaving(void);

/* peer_wave.c */
void usbb_wave_tick(void);                  /* state tick, every 10 ms while mounted */
void usbb_wave_exchange(void);              /* poll task, about once a second while mounted */
void usbb_wave_reset(void);                 /* the export is gone: forget both waveforms */
void usbb_wave_serve(u32 wire, u8 *reply);  /* EP0 interrupt: the peer's place in, ours out */

#endif

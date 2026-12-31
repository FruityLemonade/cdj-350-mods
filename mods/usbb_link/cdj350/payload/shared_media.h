/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef USBB_SHARED_MEDIA_H
#define USBB_SHARED_MEDIA_H

#include "c350.h"

enum { SHARED_MEDIA_BYTES = 512 };

void shared_media_reset(int enabled);
u8 *shared_media_prepare(u32 *cursor);
void shared_media_received(void);
int shared_media_pending(void);
void shared_media_tick(void);

int usbb_shared_mark_played(u32 track);
int usbb_shared_was_played(u32 track);
u32 usbb_shared_played_revision(void);

u32 usbb_create_history(u32 db, u32 medium);
u32 usbb_record_history(u32 playlist, u32 track, u32 medium);
u32 usbb_prepare_toggle(u32 db, u32 slot, u32 track, u32 add);

#endif

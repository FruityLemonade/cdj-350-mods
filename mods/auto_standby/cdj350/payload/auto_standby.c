/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * auto_standby (CDJ-350 MAIN 1.14): the stock standby timer also runs while a
 * USB track is paused or cued (see ../patch.py). The stock idle test clears
 * its counter then, so the payload keeps a millisecond count of its own and
 * makes the stock request at the time set in UTILITY (AUTO STANDBY).
 */
#include "c350.h"

#define AS_STOCK_GET    C350_FN(0x0C085554, u32, (void))        /* 0 OFF, 1..3: 20/40/60 min */
#define AS_REQUEST      C350_FN(0x0C0DC992, u32, (u32 state))
#define AS_COMMIT       C350_FN(0x0C0DC93C, u32, (void))
#define AS_COUNT_ENABLE C350_U8(0x0C1CAF4D)                     /* stock: 0 = no countdown */
#define AS_LIMIT(mode)  C350_U16(0x0C177A88 + 2u * (mode))      /* seconds */
#define AS_SOURCE_USB   2u

volatile u32 auto_standby_usb_ms;       /* idle ms with a USB track paused or cued */
volatile u32 auto_standby_usb_requests; /* standby requests made from that count */

static u32 as_usb_idle(void)
{
    u8 st = C350_PLAYER_STATE;

    return C350_SOURCE_INDEX == AS_SOURCE_USB && (st == C350_STATE_PAUSED_CDJ || st == C350_STATE_CUED);
}

/* Pool 0x0C0DC820: once per 1 ms tick. */
u32 auto_standby_get_mode(void)
{
    u32 mode = AS_STOCK_GET(), index = mode & 0xFFu, ms = 0u;

    if (index != 0u && index <= 3u && AS_COUNT_ENABLE != 0u && as_usb_idle()) {
        ms = auto_standby_usb_ms + 1u;
        if (ms >= (u32)AS_LIMIT(index) * 1000u) {
            ms = 0u;
            auto_standby_usb_requests++;
            AS_REQUEST(2u);
            AS_COMMIT();
        }
    }
    auto_standby_usb_ms = ms;
    return mode;
}

/* Pool 0x0C0DCA04: every key press. */
u32 auto_standby_activity(void)
{
    auto_standby_usb_ms = 0u;
    return AS_STOCK_GET();
}

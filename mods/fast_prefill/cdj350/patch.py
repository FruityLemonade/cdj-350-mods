# SPDX-License-Identifier: GPL-2.0-or-later
"""fast_prefill on the CDJ-350 MAIN 1.14: a shorter ring prefill after a CALL.

The audio task's CALL restart (0x0C0E182E..0x0C0E1880) is the CDJ-850's: it
asks the reader for 400 sectors from ring slot 120 through pool 0x0C0E19A4
(FUN_0C00980E, read only at 0x0C0E186C). The payload asks for 180. The pool
word is inside the boot-critical closure, so it is gated
(players/cdj350.GATED_BOOT_POOLS). See ../README.md.
"""
from sigpatch import Anchor, PoolRedirect

MODS = {
    # 0x0C0E1866: mov.l @(..),r4; mov.b @r4,r5; mov.l @(..),r7; mov.l @(0x0C0E19A4),r2; jsr @r2; mov #4,r4; add #12,r15
    'fast_prefill': PoolRedirect(
        what='USB CALL: the ring prefill is 180 sectors instead of 400 (gated, audio task)',
        target='main', fw_versions=('1.14',),
        anchor=Anchor(sig=[0xD44E, 0x6540, 0xD74B, 0xD24D, 0x420B, 0xE404, 0x7F0C], index=3, literal=True),
        old=0x0C00980E, routine='payload:fast_prefill_request'),
}

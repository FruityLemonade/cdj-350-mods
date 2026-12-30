# SPDX-License-Identifier: GPL-2.0-or-later
"""auto_standby on the CDJ-350 MAIN 1.14: a paused USB track no longer keeps the deck on.

The stock deck offers AUTO STANDBY OFF / 20 / 40 / 60 minutes in UTILITY, but
its idle test (0x0C0DC662) is true only with no track loaded. With a track
paused or cued it clears the count on every tick. Two pool words, both outside
the boot-critical closure:

* auto_standby: pool 0x0C0DC820, the setting read once per 1 ms tick by the
  standby counter (0x0C0DC6D2). The payload counts while a USB track is paused
  or cued and makes the stock standby request at the chosen time.
* auto_standby_activity: pool 0x0C0DCA04, the setting read by the reset that
  every key press runs (0x0C0DC96E): restarts that count too.

No UTILITY item: the stock one sets the time. See ../README.md.
"""
from sigpatch import Anchor, PoolRedirect


def _get_mode(what, sig, index, routine):
    return PoolRedirect(what=what, target='main', fw_versions=('1.14',),
                        anchor=Anchor(sig=sig, index=index, literal=True),
                        old=0x0C085554, routine='payload:' + routine)


MODS = {
    # 0x0C0DC6D2: movmu.l r14,@-r15; mov.l @(0x0C0DC820),r2; jsr/n @r2; mov.l ..,r5; extu.b r0,r14; mov.b @r5,r0
    'auto_standby': _get_mode(
        'auto standby: also counts while a USB track is paused or cued',
        [0x4EF0, 0xD252, 0x424B, 0xD552, 0x6E0C, 0x6050], 1, 'auto_standby_get_mode'),
    # 0x0C0DC96E: sts.l pr,@-r15; mov.l @(0x0C0DCA04),r1; jsr/n @r1; extu.b r0,r4; tst r4,r4
    'auto_standby_activity': _get_mode(
        'auto standby: a key press restarts that count',
        [0x4F22, 0xD124, 0x414B, 0x640C, 0x2448, 0x8909], 1, 'auto_standby_activity'),
}

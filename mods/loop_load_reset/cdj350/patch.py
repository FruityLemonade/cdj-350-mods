# SPDX-License-Identifier: GPL-2.0-or-later
"""loop_load_reset on the CDJ-350 MAIN 1.14: a loaded track does not inherit the old loop.

player_track_load (0x0C0C985E) ends with player_loop_exit (0x0C0CBF68) through
pool 0x0C0C9EC0 (read only at 0x0C0C9C7E), which keeps the loop points for a
later RELOOP. The payload calls it and then clears the "loop exists" bytes.
The word is outside the boot-critical closure. See ../README.md.
"""
from sigpatch import Anchor, PoolRedirect

MODS = {
    # 0x0C0C9C74: mov.b r1,@(r0,r14); mov #0,r1; mov.l ..,r2; mov.l ..,r6; mov.b r1,@r2; mov.l @(0x0C0C9EC0),r3; jsr @r3; mov.b r1,@r6
    'loop_load_reset': PoolRedirect(
        what='loop load reset: loading a track clears the previous loop (RELOOP)',
        target='main', fw_versions=('1.14',),
        anchor=Anchor(sig=[0x0E14, 0xE100, 0xD28F, 0xD690, 0x2210, 0xD390, 0x430B, 0x2610], index=5, literal=True),
        old=0x0C0CBF68, routine='payload:loop_load_reset_exit'),
}

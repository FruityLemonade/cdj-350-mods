# SPDX-License-Identifier: GPL-2.0-or-later
"""track_list on the CDJ-350 MAIN 1.14: BPM, key and match marks in the track lists.

Needs browse, whose routine this is (the same word and symbol as browse_rows):
the mod's payload only switches it on. See ../README.md.
"""
from sigpatch import Anchor, PoolRedirect

MODS = {
    'track_list': PoolRedirect(
        what='Prefix track titles with BPM, key and match marks (needs browse)',
        target='main', fw_versions=('1.14',),
        anchor=Anchor(sig=[0x6493, 0xED00, 0xDB29, 0x4B0B], index=2, literal=True),
        old=0x0C02B900, routine='payload:browse_add_item'),
}

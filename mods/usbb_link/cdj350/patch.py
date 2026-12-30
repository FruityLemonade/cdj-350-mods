# SPDX-License-Identifier: GPL-2.0-or-later
"""CDJ-350 MAIN 1.14: USBdjLink core (USB+PC selects an export over USB-B).

Ports the SH7263 USB-B function-mode link, MSC mount/unmount flow, USB+PC
entry, the 2-row FL drive list, and two-deck Tempo and Beat Sync with BPM LOCK
as the sync button. Shared metadata (cues, History, Tag List) is not ported.
"""
from sigpatch import Anchor, PoolRedirect

PAYLOAD_COMMON = ('c350_ui', 'c350_ring', 'c350_tick')

MODS = {
    'usbb_link': PoolRedirect(
        what='USBdjLink: fetch the drive list and mount the selected export from the MSC poll task',
        target='main', fw_versions=('1.14',),
        anchor=Anchor(sig=[0xD21A, 0x424B, 0xA002, 0x0009, 0xA001, 0xE000],
                      index=12, literal=True),
        old=0x0C01C9BA,
        routine='payload:usbb_link_poll',
    ),
    'usbb_link_irq': PoolRedirect(
        what='USBdjLink: the link interface, its EP0 requests and its two bulk pipes',
        target='main', fw_versions=('1.14',),
        anchor=Anchor(sig=[0x6062, 0x8801, 0x8B02, 0xD263, 0x422B, 0x0009],
                      index=10, literal=True),
        old=0x0C0F7BF8,
        routine='payload:usbb_link_irq',
    ),
    'usbb_link_source': PoolRedirect(
        what='USBdjLink: keep USB-B connected when the USB source is entered',
        target='main', fw_versions=('1.14',),
        anchor=Anchor(sig=[0x6673, 0xD273, 0x420B, 0x6573, 0x7F10, 0xA002],
                      index=12, literal=True),
        old=0x0C0F6386,
        routine='payload:usbb_link_enter_source',
    ),
    'usbb_link_keys': PoolRedirect(
        what='USBdjLink: recognize USB+PC and handle the drive list controls (shared c350_ui_keys)',
        target='main', fw_versions=('1.14',),
        anchor=Anchor(sig=[0x3061, 0x9000, 0x3500, 0x8903, 0x0529, 0xE41B],
                      index=12, literal=True),
        old=0x0C0DC9B4,
        routine='payload:c350_ui_keys',
    ),
    'usbb_link_display': PoolRedirect(
        what='USBdjLink: show drive names and status on the 2-row FL display',
        target='main', fw_versions=('1.14',),
        anchor=Anchor(sig=[0x4F26, 0xD62E, 0x6260, 0x2228, 0x8909, 0xD32D],
                      index=12, literal=True),
        old=0x0C0679CC,
        routine='payload:usbb_link_display',
    ),
    'usbb_link_tick': PoolRedirect(
        what='USBdjLink: run sync in the state tick, before the key handler (shared c350_tick)',
        target='main', fw_versions=('1.14',),
        # 0x0C0DA18E: movmu.l r10,@-r15; mov.l @(0x0C0DA240),r3; jsr/n @r3; mov.l; mov.b @r6,r0; cmp/eq #1,r0
        anchor=Anchor(sig=[0x4AF0, 0xD32B, 0x434B, 0xD62B, 0x6060, 0x8801], index=1, literal=True),
        old=0x0C0D9006,
        routine='payload:c350_tick',
    ),
    'usbb_tempo_pitch': PoolRedirect(
        what='USBdjLink: supply the linked pitch to the stock playback speed calculation',
        target='main', fw_versions=('1.14',),
        # 0x0C0C7DFA: mov #9,r4; mov.l @(0x0C0C7FAC),r7; jsr @r7; mov r6,r5; mov.l; mov #0,r2; mov.w r0,@r4
        # (the pitch). Two more calls of 0x0C0C62F8 read the word; the payload passes their commands on.
        anchor=Anchor(sig=[0xE409, 0xD76B, 0x470B, 0x6563, 0xD46B, 0xE200, 0x2401], index=1, literal=True),
        old=0x0C0C62F8,
        routine='payload:usbb_tempo_pitch',
    ),
    'usbb_tempo_flash': PoolRedirect(
        what='USBdjLink: sync messages, readouts, LOCK sign, PC lamp and phase meter (shared c350_ui)',
        target='main', fw_versions=('1.14',),
        # 0x0C0653BA: jsr/n @r3; bsr; nop; mov.l @(0x0C0654F4),r3; jsr/n @r3; mov #0,r2; mov #20,r4
        anchor=Anchor(sig=[0x434B, 0xBFA2, 0x0009, 0xD34C, 0x434B, 0xE200, 0xE414], index=3, literal=True),
        old=0x0C069058,
        routine='payload:c350_ui_panel_pack',
    ),
}

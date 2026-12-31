# SPDX-License-Identifier: GPL-2.0-or-later
"""CDJ-350 MAIN 1.14: USBdjLink core (USB+PC selects an export over USB-B).

Ports the SH7263 USB-B function-mode link, MSC mount/unmount flow, USB+PC
entry, the 2-row FL drive list, and two-deck Tempo and Beat Sync with BPM LOCK
as the shift button (+ TEMPO RANGE sync, + MASTER TEMPO master), and eject with
USB STOP. Played marks and History are shared. The
CDJ-350 has no keys for memory cues or a Tag List.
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
    'usbb_link_tick': PoolRedirect(
        what='USBdjLink: USB+PC, the drive list and sync in the state tick, before the key handler (shared c350_tick)',
        target='main', fw_versions=('1.14',),
        # 0x0C0DA18E: movmu.l r10,@-r15; mov.l @(0x0C0DA240),r3; jsr/n @r3; mov.l; mov.b @r6,r0; cmp/eq #1,r0
        anchor=Anchor(sig=[0x4AF0, 0xD32B, 0x434B, 0xD62B, 0x6060, 0x8801], index=1, literal=True),
        old=0x0C0D9006,
        routine='payload:c350_tick',
    ),
    'usbb_tempo_pitch': PoolRedirect(
        what='USBdjLink: supply the linked pitch to the stock playback speed calculation',
        target='main', fw_versions=('1.14',),
        # 0x0C0D6250: mov #0,r6; mov #9,r4; mov.l @(0x0C0D6460),r2; jsr @r2; mov r6,r5; mov.l; mov.w r0,@r1
        # (the pitch the speed is worked out from, each state tick).
        anchor=Anchor(sig=[0xE600, 0xE409, 0xD282, 0x420B, 0x6563, 0xD182, 0x2101], index=2, literal=True),
        old=0x0C0C62F8,
        routine='payload:usbb_tempo_pitch',
    ),
    'usbb_tempo_flash': PoolRedirect(
        what='USBdjLink: drive list, sync messages, readouts, LOCK sign, PC lamp and phase meter (shared c350_ui)',
        target='main', fw_versions=('1.14',),
        # 0x0C0653BA: jsr/n @r3; bsr; nop; mov.l @(0x0C0654F4),r3; jsr/n @r3; mov #0,r2; mov #20,r4
        anchor=Anchor(sig=[0x434B, 0xBFA2, 0x0009, 0xD34C, 0x434B, 0xE200, 0xE414], index=3, literal=True),
        old=0x0C069058,
        routine='payload:c350_ui_panel_pack',
    ),
    'usbb_create_history': PoolRedirect(
        what='USBdjLink: add to the shared HISTORY instead of a second one',
        target='main', fw_versions=('1.14',),
        # DB message 0x3001 handler 0x0C050A34 creates the deck's HISTORY nnn
        # through pool 0x0C050C1C (r4 DB, r5 medium), read nowhere else.
        anchor=Anchor(sig=[0x00EE, 0x88FF, 0x8B05, 0x64A3, 0xD25F, 0x420B, 0x65B3],
                      index=4, literal=True),
        old=0x0C04C8D0, routine='payload:usbb_create_history',
    ),
    'usbb_record_history': PoolRedirect(
        what='USBdjLink: share each History entry with the bridge',
        target='main', fw_versions=('1.14',),
        # The same handler inserts a play through pool 0x0C050C20
        # (r4 History playlist, r5 track ID, r6 medium), read nowhere else.
        anchor=Anchor(sig=[0x5591, 0x60D3, 0x04EE, 0xD25C, 0x420B, 0x66B3],
                      index=3, literal=True),
        old=0x0C07CB96, routine='payload:usbb_record_history',
    ),
    'usbb_prepare_toggle': PoolRedirect(
        what='USBdjLink: share Tag List adds and removals with the bridge',
        target='main', fw_versions=('1.14',),
        # DB message 0x3002 handler 0x0C050B98 adds or removes one Tag List
        # track through pool 0x0C050C38 (r4 DB, r5 0x0008MM01, r6 track, r7 add),
        # read nowhere else.
        anchor=Anchor(sig=[0x5742, 0x5641, 0xD116, 0x410B, 0x64C3, 0x3B69, 0x300E],
                      index=2, literal=True),
        old=0x0C07B19C, routine='payload:usbb_prepare_toggle',
    ),
}

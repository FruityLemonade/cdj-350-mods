# SPDX-License-Identifier: GPL-2.0-or-later
"""cue_points on the CDJ-350 MAIN 1.14: rekordbox cues on the browse knob.

Hold BPM LOCK, turn the knob to choose a cue, push the knob to play from it.
See payload/cue_points.c for how the cues are read and how the deck jumps.

* cue_points: pool 0x0C015820 (0x0C0023FA, loads the beat grid of the loaded
  track). DjControlTask calls it on every pass while USB is the source, so the
  mod's work on that task runs here. Boot-critical: the service-mode gate must
  reach the stock function (GATED_BOOT_POOLS).
* cue_points_keys: the shared key filter (c350_ui_keys), as beat_jump's.
* cue_points_start: pool 0x0C0B4274 (0x0C0DCA0E, sets the ring sector a decode
  pass starts at), read once per decode job: a job of this mod is turned away
  from the ring here.
* cue_points_write: pool 0x0C0B4CD8 (0x0C0DCA1A, writes decoded audio to the
  ring), shared with pcm_zero_copy (c350_pcm_write).
* cue_points_table: pool 0x0C0B4F04 (0x0C0859C0, file offset of a frame in a
  VBR file), called once per sector of a VBR file.
* cue_points_rows: the panel packer (c350_ui_panel_pack), which draws the list
  over both text rows.

Written by irvingjrrr-debug for the CDJ-350 (cdjs-350-mod, GPL-2.0-or-later);
adapted here to draw at the panel packer.
"""
from sigpatch import Anchor, PoolRedirect

PAYLOAD_COMMON = ('c350_ui', 'c350_ring', 'c350_pcm')


def _redirect(what, sig, index, old, routine):
    return PoolRedirect(what='cue points: ' + what, target='main', fw_versions=('1.14',),
                        anchor=Anchor(sig=sig, index=index, literal=True), old=old, routine='payload:' + routine)


MODS = {
    # 0x0C015768: movu.w @(0,r13),r5; mov.l ctx,r4; mov.l @(0x0C015820),r2; jsr/n @r2; cmp/eq #1,r0; bf
    'cue_points': _redirect('read the cues, load the chosen one, jump',
        [0x35D1, 0x9000, 0xD4CD, 0xD22C, 0x424B, 0x8801, 0x8B58], 3, 0x0C0023FA, 'cue_points_tick'),
    'cue_points_keys': _redirect('BPM LOCK + knob (shared c350_ui_keys)',
        [0x3061, 0x9000, 0x3500, 0x8903, 0x0529, 0xE41B], 12, 0x0C0DC9B4, 'c350_ui_keys'),
    # 0x0C0B4124: mov #0,r11; mov.l,r2; mov.w @r2,r4; mov.l @(0x0C0B4274),r10; jsr @r10; mov r15,r12
    'cue_points_start': _redirect('decode a cue beside the ring',
        [0xEB00, 0xD252, 0x6421, 0xDA52, 0x4A0B, 0x6CF3], 3, 0x0C0DCA0E, 'cue_points_start'),
    'cue_points_write': _redirect('store the decoded cue (shared c350_pcm)',
        [0x8B1D, 0x64C3, 0xD27B, 0x420B, 0x65D3, 0xD67A], 2, 0x0C0DCA1A, 'c350_pcm_write'),
    # 0x0C0B4BC0: mov.l @(28,r15),r4; mov.l @(32,r15),r7; mov.l @(0x0C0B4F04),r13; jsr @r13; mov.l @r1,r6
    'cue_points_table': _redirect('file offsets of a cue in a VBR file',
        [0x54F7, 0x57F8, 0xDDCF, 0x4D0B, 0x6612, 0x7F0C], 2, 0x0C0859C0, 'cue_points_table'),
    # as beat_jump_flash
    'cue_points_rows': _redirect('the list on the display (shared c350_ui_panel_pack)',
        [0x434B, 0xBFA2, 0x0009, 0xD34C, 0x434B, 0xE200, 0xE414], 3, 0x0C069058, 'c350_ui_panel_pack'),
}

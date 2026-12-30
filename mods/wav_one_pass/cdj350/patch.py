# SPDX-License-Identifier: GPL-2.0-or-later
"""wav_one_pass on the CDJ-350 MAIN 1.14: the USB WAV decoder in one pass.

wav_decode_block (0x0C0563EA, called only by the bsr at 0x0C0560E6) is the
CDJ-850's routine at other addresses, with two track record offsets moved
(channels +826, bits +73). Stock copies each block into the uncached decode
buffer 0x2DFE0000 and byte-swaps it there in place, over twice the block
(wav_swap_half). The payload reads the cached source once and writes each
frame with one 32-bit store; formats other than 16/24-bit mono/stereo go to the
moved entry, i.e. stock. See ../README.md.
"""
from sigpatch import Anchor, EntryRedirect

ENTRY = 0x0C0563EA
REC_LITERAL = 0x0C05671C            # the pool word the moved mov.l reads
REC_POINTER = 0x0C9B4670
ENTRY_BYTES = bytes.fromhex("49f07ff8d7cb61726c53")

MODS = {
    "wav_one_pass": EntryRedirect(
        what="WAV decode in one pass: read once, write big-endian 16-bit stereo, one store per frame",
        target="main", fw_versions=("1.14",),
        # 0x0C0563F4: mov r4,r10; mov #0,r9; movu.b @(826,r1),r0; mov.l @r1,r2; mov.l @(16,r1),r5
        anchor=Anchor(sig=[0x6A43, 0xE900, 0x3011, 0x833A, 0x6212, 0x5514], index=-5, literal=False),
        old=ENTRY_BYTES,
        routine="payload:wav_one_pass_decode_block",
        stock="payload:wav_one_pass_stock",
        pcrel=((2, REC_POINTER),)),
}

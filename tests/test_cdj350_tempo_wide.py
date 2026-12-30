# SPDX-License-Identifier: GPL-2.0-or-later
"""tempo_wide on the CDJ-350 MAIN 1.14: every WIDE edit is switched on and lands
on its instruction.

Live (QEMU, by hand): at WIDE -50% a USB track plays at half speed.
"""
import struct
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
from emu import EMU  # noqa: E402
sys.path.insert(0, str(ROOT / "mods"))

import modelfw  # noqa: E402
import patch_main  # noqa: E402

MAIN = EMU / "extract" / "cdj350" / "main_unpacked.bin"
BASE = 0x0C000000
# (address, stock instruction, patched instruction)
EDITS = [
    (0x0C0C6492, 0x8B0D, 0xA00D),      # bf -> bra, overflow-safe multiplier (fallback path)
    (0x0C0C65F6, 0x8935, 0x0009),      # bt -> nop, the same (ramp path)
]


def test_mod_conf_switches_on_every_cdj350_patch():
    conf = dict(line.split("=", 1) for line in (ROOT / "mods/tempo_wide/mod.conf").read_text(encoding="utf-8").splitlines()
                if "=" in line and not line.startswith("#"))
    on = conf.get("MOD_ENV_CDJ350", conf["MOD_ENV"]).split("+")
    assert {"CDJ_MAIN_" + name.upper() for name in modelfw.mod_patch("tempo_wide", "cdj350").MODS} == set(on)


@pytest.mark.skipif(not MAIN.is_file(), reason="extract/cdj350/main_unpacked.bin is not present (needs CDJ_EMULATOR)")
def test_both_pitch_paths_use_the_overflow_safe_multiplier():
    stock, report = MAIN.read_bytes(), {}
    image = patch_main.patch(stock, ["tempowide", "tempowidemath1", "tempowidemath2"], "cdj350", report)
    assert {r[0] for r in report.values()} == {"applied"}
    for address, old, new in EDITS:
        at = address - BASE
        assert struct.unpack_from(">H", stock, at)[0] == old, hex(address)
        assert struct.unpack_from(">H", image, at)[0] == new, hex(address)

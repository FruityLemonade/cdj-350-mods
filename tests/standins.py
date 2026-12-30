# SPDX-License-Identifier: GPL-2.0-or-later
"""Stand-ins for MAIN routines, assembled for the SH-2A interpreter (sh2a.py)."""
import os
import subprocess
import tempfile
from pathlib import Path

import payloadbuild


def _asm(addr, src):
    """Assemble SH-2A source at addr with the toolchain (stand-ins for MAIN routines)."""
    pre = payloadbuild.tool_prefix()
    with tempfile.TemporaryDirectory() as tmp:
        s, o, e, b = (os.path.join(tmp, n) for n in ("s.s", "s.o", "s.elf", "s.bin"))
        Path(s).write_text(src)
        subprocess.run([pre + "as", "-isa=sh2a", "-big", "-o", o, s], check=True)
        subprocess.run([pre + "ld", "-EB", "-Ttext=%#x" % addr, "-o", e, o], check=True, capture_output=True)
        subprocess.run([pre + "objcopy", "-O", "binary", "-j", ".text", e, b], check=True)
        return Path(b).read_bytes()


def _stub(mem, addr, body):
    """A stand-in at addr; addr may be 2 mod 4 (the routine then starts after a nop)."""
    pad = addr & 2
    code = _asm(addr - pad, ("nop\n" if pad else "") + body)
    mem.add(addr - pad, code)

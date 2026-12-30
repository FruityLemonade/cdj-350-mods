# SPDX-License-Identifier: GPL-2.0-or-later
"""The 1.5 s messages over the title, row 1 (c350_ui_flash) on the CDJ-350 MAIN 1.14.

The panel gets dots, so these tests look at the cells and the panel pages, never at the text slot.

* static: the display pass's word for the panel packer has one reader, is boot-critical and gated;
  every mod that calls c350_ui_flash redirects it; all CDJ-350 mods together pass the validator;
* the payload on the SH-2A interpreter: the message is in the row 1 cells when the packer runs, for
  1.5 s, padded or cut to 13 characters, leaves row 2 alone, and is not in the
  UTILITY and drive lists or a service screen;
* live (QEMU + baken stick): the panel pages MAIN sends, recorded over beat jumps on INFO pages 0,
  1 and 2, and a loop resize; row 2 stays the page's own throughout, and row 1
  is the page's own again afterwards. The UTILITY rows of c350_ui reach the panel too.
"""
import os
import re
import struct
import subprocess
import sys
import time
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
import emu  # noqa: E402
sys.path.insert(0, str(ROOT / "mods"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import patch_main  # noqa: E402
import payloadbuild  # noqa: E402
from emu import EMU  # noqa: E402
from sh2a import Memory, Sh2a  # noqa: E402
from standins import _stub  # noqa: E402

MAIN = EMU / "extract" / "cdj350" / "main_unpacked.bin"
BASE = 0x0C000000
ROW1, ROW2 = 0x0C9B89F4, 0x0C9B8A48
FONT = 0x0C13EB3A
PAGE = 0x0CD48BE2
LOG = 0x0DDFE000
POOL, PACKER, READER = 0x0C0654F4, 0x0C069058, 0x0C0653C0
TICK = 0x0CD2DCC0
LEVEL, EDITING, PANEL_TEST = 0x0C1CAF1A, 0x0C1CAF1D, 0x0C1CAF42
MSG = 0x0DDFD000                                          # strings of the interpreter tests
BEAT_JUMP = ["beat_jump_keys", "beat_jump_utility_scroll", "beat_jump_utility_select",
             "beat_jump_utility_draw", "beat_jump_flash"]
LOOP_RESIZE = ["loop_resize", "loop_resize_flash"]

needs_toolchain = pytest.mark.skipif(not payloadbuild.have_toolchain(), reason="sh-elf toolchain not installed")
needs_main = pytest.mark.skipif(not MAIN.is_file(),
                                reason="extract/cdj350/main_unpacked.bin is not present (needs CDJ_EMULATOR)")


def _all_patches():
    """Every patch the CDJ-350 mods switch on, as patch_update applies them."""
    import patch_update
    known = patch_update.registry("cdj350")
    return [n for names in patch_update.conf_rows("cdj350").values() for n in names if n in known]


# ---- static ----

@needs_main
def test_packer_word_has_one_reader_and_is_gated():
    import bootcrit
    from players.cdj350 import GATED_BOOT_POOLS
    img = MAIN.read_bytes()
    assert struct.unpack_from(">I", img, POOL - BASE)[0] == PACKER
    readers = [pc for pc in range(BASE, BASE + len(img) - 1, 2)
               if (w := struct.unpack_from(">H", img, pc - BASE)[0]) & 0xF000 == 0xD000
               and (pc & ~3) + 4 + (w & 0xFF) * 4 == POOL]
    assert readers == [READER]
    assert bootcrit.closure(img, BASE, byteorder=">").hit(POOL - BASE, POOL - BASE + 4)
    assert POOL in GATED_BOOT_POOLS


def test_every_mod_with_messages_redirects_the_packer():
    mods = {src.parents[2].name for src in (ROOT / "mods").glob("*/cdj350/payload/*.c")
            if re.search(r"\bc350_ui_flash\(", src.read_text())}
    assert mods == {"beat_jump", "loop_resize", "quant_loops", "usbb_link"}
    mods.remove("quant_loops")      # only beat_jump's BPM LOCK + LOOP IN makes it write one
    patches = _all_patches()
    for mod in mods:
        name = "usbb_tempo_flash" if mod == "usbb_link" else mod + "_flash"
        assert name in patches
        assert patch_main.mods_for("cdj350")[name].routine == "payload:c350_ui_panel_pack"


@needs_main
@needs_toolchain
@pytest.mark.parametrize("names", [BEAT_JUMP, LOOP_RESIZE, None], ids=["beat_jump", "loop_resize", "all mods"])
def test_redirect_applies_and_validates(names):
    import c850loader
    import validate
    from players.cdj350 import GATED_BOOT_POOLS, LOADER_STARTUP, MAIN_PROFILE
    names = names or _all_patches()
    stock = MAIN.read_bytes()[:LOADER_STARTUP.image_len]
    report, spans = {}, {}
    out = patch_main.patch(stock, patch_main.with_loader(names, "cdj350"), "cdj350", report, spans)
    assert {report[n][0] for n in names} <= {"applied", "already applied"}, report
    p = payloadbuild.build(patch_main.payload_folders(names, "cdj350"), "cdj350")
    gate = payloadbuild.lookup(p.symbols, payloadbuild.gate_name("c350_ui_panel_pack"))
    assert struct.unpack_from(">I", out, POOL - BASE)[0] == gate
    assert c850loader.verify(stock, out, startup=LOADER_STARTUP) == []
    rep = validate.Report()
    validate.check_main_image(stock, out, MAIN_PROFILE, spans, rep, startup=LOADER_STARTUP,
                              gated_boot_pools=GATED_BOOT_POOLS)
    assert rep.exit_code == 0, rep.text()


# ---- interpreter ----

@pytest.fixture(scope="module")
def p():
    if not payloadbuild.have_toolchain():
        pytest.skip("sh-elf toolchain not installed")
    return payloadbuild.build(["beat_jump", "loop_resize"], "cdj350")


def _sym(p, name):
    a = payloadbuild.lookup(p.symbols, name)
    assert a is not None, name
    return a


def _call(p, m, name, *args):
    cpu = Sh2a(m)
    cpu.r[15] = 0x0DDFFF00
    for i, a in enumerate(args):
        cpu.r[4 + i] = a & 0xFFFFFFFF
    cpu.run(_sym(p, name), Sh2a.RET, 1000000)
    return cpu.r[0]


def _mem(p):
    """The payload, the display's memory, and a packer that copies the row 1 cells it was given to LOG + 0x100."""
    m = Memory()
    m.add(0x0DE00020, p.blob)
    m.add(0x0DDFD000, bytes(0x3000))
    m.add(0x0C9B8500, bytes(0x600))
    m.add(FONT, b"".join(bytes([c, 1, 2, 3, 4, 5]) for c in range(256)))
    m.add(0x0C1CAF00, bytes(0x40))
    m.add(0x0CD48400, bytes(0xA00))
    m.add(TICK, bytes(4))
    m.add(PANEL_TEST, bytes(1))
    _stub(m, PACKER, """
        mov.l   1f,r1
        mov.l   2f,r2
        mov     #20,r3
3:      mov.l   @r1+,r0
        mov.l   r0,@r2
        dt      r3
        bf/s    3b
        add     #4,r2
        mov.l   4f,r1
        mov.l   @r1,r0
        add     #1,r0
        rts
        mov.l   r0,@r1
        .align 2
1:      .long   %#x
2:      .long   %#x
4:      .long   %#x
""" % (ROW1, LOG + 0x100, LOG + 0x1F0))
    m.put32(TICK, 5000)
    return m


def _flash(p, m, text, slot=0):
    m.write(MSG + 0x40 * slot, text.encode() + b"\0")
    _call(p, m, "c350_ui_flash", MSG + 0x40 * slot)


def _pack(p, m, under=b"\x55" * 80):
    """One end of a display pass; the cells the packer saw. `under`: what the pass had drawn."""
    m.write(ROW1, under)
    n = m.u32(LOG + 0x1F0)
    _call(p, m, "c350_ui_panel_pack")
    assert m.u32(LOG + 0x1F0) == n + 1                    # always packed, once
    return bytes(m.read(LOG + 0x100, 78))


def _cells(text):
    return b"".join(bytes([c, 1, 2, 3, 4, 5]) for c in text.encode())       # the font of _mem


UNDER = b"\x55" * 78


def test_message_is_in_the_cells_when_they_are_packed(p):
    m = _mem(p)
    m.write(ROW2, b"\x66" * 80)
    assert _pack(p, m) == UNDER
    _flash(p, m, "BJUMP +4")
    for ms in (0, 20, 1499):
        m.put32(TICK, 5000 + ms)
        assert _pack(p, m) == _cells("BJUMP +4     "), ms
    assert bytes(m.read(ROW1 + 78, 2)) == b"\x55\x55"     # nothing past the 13 cells
    assert bytes(m.read(ROW2, 80)) == b"\x66" * 80
    m.put32(TICK, 6500)
    assert _pack(p, m) == UNDER
    assert m.u32(_sym(p, "c350_ui_flash_passes")) == 3


def test_long_text_is_cut_and_a_new_message_replaces_the_old(p):
    m = _mem(p)
    _flash(p, m, "ABCDEFGHIJKLMNOP")
    assert _pack(p, m) == _cells("ABCDEFGHIJKLM")
    m.put32(TICK, 6000)
    _flash(p, m, "LOOP 8", 1)
    m.put32(TICK, 7499)
    assert _pack(p, m) == _cells("LOOP 8       ")
    m.put32(TICK, 7500)
    assert _pack(p, m) == UNDER


def test_tick_wrap(p):
    m = _mem(p)
    m.put32(TICK, 0xFFFFFF00)
    _flash(p, m, "LOOP 8")
    m.put32(TICK, 0xFFFFFF00 + 1499 & 0xFFFFFFFF)
    assert _pack(p, m) == _cells("LOOP 8       ")
    m.put32(TICK, 0xFFFFFF00 + 1500 & 0xFFFFFFFF)
    assert _pack(p, m) == UNDER


def test_key_task_forgets_an_old_message(p):
    """Without this a message would be back 24.8 days later, when the signed difference turns over."""
    m = _mem(p)
    _stub(m, 0x0C0DC9B4, "rts\n mov #1,r0")               # the stock keys check
    _flash(p, m, "LOOP 8")
    assert _call(p, m, "c350_ui_keys") == 1
    assert _pack(p, m) == _cells("LOOP 8       ")         # still running: kept
    m.put32(TICK, 6500)
    assert _call(p, m, "c350_ui_keys") == 1
    m.put32(TICK, 5000 + 0x80000000 + 1600)
    assert _pack(p, m) == UNDER


@pytest.mark.parametrize("addr,value", [(LEVEL, b"\2"), (LEVEL, b"\3"), (EDITING, b"\1"), (PANEL_TEST, b"\1")],
                         ids=["utility list", "utility value", "utility edit", "service screen"])
def test_lists_are_not_covered(p, addr, value):
    m = _mem(p)
    _flash(p, m, "JUMP SIZE 8")
    m.write(addr, value)
    assert _pack(p, m) == UNDER
    m.write(addr, bytes(len(value)))
    assert _pack(p, m) == _cells("JUMP SIZE 8  ")


def test_the_drive_list_covers_a_message(p):
    """usbb_link's drive list has both rows; the message is back once an export is mounted."""
    q = payloadbuild.build(["beat_jump", "loop_resize", "usbb_link"], "cdj350")
    m = _mem(q)
    m.add(0x0C7E4D00, bytes(0x400))
    _flash(q, m, "JUMP SIZE 8")
    m.put32(_sym(q, "usbb_link_status"), 3)               # LIST, no computer yet
    assert _pack(q, m) == _cells("USB LINK     ")
    m.put32(_sym(q, "usbb_link_status"), 1)               # OFF
    assert _pack(q, m) == _cells("JUMP SIZE 8  ")


# ---- live ----

def _panel_rows(deck):
    """Both rows of cells from panel pages 1..6, as MAIN's packer (0x0C069058) lays them out."""
    slots, again = None, deck.mem(0x0C9B850C, 6 * 32)
    while slots != again:                                 # not while the packer is writing them
        slots, again = again, deck.mem(0x0C9B850C, 6 * 32)
    rows = [bytearray(78), bytearray(78)]
    for page in range(6):
        first = page * 5 if page < 2 else 10 + (page - 2) * 4
        for i, off in enumerate((1, 6, 11, 17, 22)[:5 if page < 2 else 4]):
            n = first + i
            rows[n % 2][n // 2 * 6:n // 2 * 6 + 5] = slots[page * 32 + off:page * 32 + off + 5]
    return rows

class Recorder:
    """Samples of the panel pages with MAIN's ms tick, INFO page and the payload's counters."""

    def __init__(self, deck, symbols):
        self.deck, self.s, self.log = deck, lambda n: payloadbuild.lookup(symbols, n), []
        font = MAIN.read_bytes()[FONT - BASE:][:256 * 6]
        # ASCII wins where two codes have the same dots
        self.chars = {font[c * 6:c * 6 + 5]: chr(c) for c in [*range(256), *range(126, 31, -1)]}

    def text(self, row):
        """The characters of a row of cells; None when one is not a character (the phase meter).
        '#' stands for the icon stock draws in the first cell of a title, artist or album."""
        out = [self.chars.get(bytes(row[i * 6:i * 6 + 5])) for i in range(13)]
        out[0] = out[0] or "#"
        return None if None in out else "".join(out).rstrip()

    def count(self):
        return self.deck.w(self.s("beat_jump_jumps")) + self.deck.w(self.s("loop_resize_count"))

    def sample(self):
        d = self.deck
        count, before = self.count(), None
        while count != before:      # the deck runs on: count and rows from the same side of a jump
            before = count
            row1, row2 = _panel_rows(d)
            count = self.count()
        self.log.append(dict(ms=d.w(TICK), page=d.b(PAGE), count=count,
                             util=d.b(LEVEL), title=self.text(row1), text=self.text(row2)))
        return self.log[-1]

    def until(self, ms, timeout=240):
        end = time.monotonic() + timeout
        while self.sample()["ms"] < ms:
            assert time.monotonic() < end, self.log[-1]
            assert self.deck.proc.poll() is None


def _own_title(page, text):
    """Is this row 1 what the INFO page itself draws?"""
    return text == "#GRID128" if page < 2 else text in ("L_L_L_L_", "#_L_L_L_", None)     # with a loop: the second


def _own_row(page, text):
    """Is this row 2 what the INFO page itself draws (Recorder.text)?"""
    if page < 2:
        return text is not None and text.startswith("#")
    return text in (None, "#-------", "#------- LOOP")    # the meter, both of its patterns


@pytest.mark.parametrize("everything", [False, True], ids=["beat_jump loop_resize", "all mods"])
def test_live_messages_on_the_panel(tmp_path, everything):
    import test_cdj350_quant_loops as tq
    qemu = emu.qemu_eb() or ""
    if not (os.path.isfile(qemu) and tq.FLASH.is_file() and tq.BAKEN.is_file() and payloadbuild.have_toolchain()):
        pytest.skip("cdj350 qemu, flash_cdj350.bin, baken or the toolchain not available (live tests need CDJ_EMULATOR)")
    names = _all_patches() if everything else BEAT_JUMP + LOOP_RESIZE
    flash = tmp_path / "flash.bin"
    subprocess.run([sys.executable, str(ROOT / "mods" / "patch_main.py"), "--flash", "--model", "cdj350",
                    str(tq.FLASH), str(flash), *names], cwd=str(ROOT), check=True)
    symbols = payloadbuild.build(patch_main.payload_folders(names, "cdj350"), "cdj350").symbols

    def jump(ms):
        return f"{ms}:+bpm_lock,{ms + 300}:search_next:200,{ms + 700}:-bpm_lock"

    # info_order's rating sub-page takes one more click between page 1 and the meter
    to_meter = "30000:rot+1,30500:rot+1" if everything else "30000:rot+1"
    deck = tq.live_deck(tmp_path, flash, qemu, ",".join([
        "9000:usb:1500,13000:rot+2,15000:push:200,17000:push:200",
        jump(22000), "25500:rot+1", jump(27000), to_meter, jump(32000),
        "41000:beat_loop:200,43000:loop_divide_plus:200",
        "47000:utility:2500,51000:rot+5,53000:push:200"]))
    try:
        rec = Recorder(deck, symbols)
        deck.wait(lambda: deck.w(TICK) > 19000, 240)
        rec.until(56000)
    finally:
        deck.close()

    log = rec.log
    (tmp_path / "panel.log").write_text("".join(
        "%(ms)d page %(page)d count %(count)d util %(util)d %(title)r %(text)r\n" % s for s in log))
    starts = [i for i in range(1, len(log)) if log[i]["count"] != log[i - 1]["count"]]
    seen = []
    for n, i in enumerate(starts):
        t0 = log[i]["ms"]
        during = [s for s in log[i:] if t0 + 60 <= s["ms"] < t0 + 1400]
        before = [s for s in log[:i] if t0 - 1200 <= s["ms"]]
        after = [s for s in log[i:] if t0 + 1600 <= s["ms"] < t0 + 2400]
        assert len(during) >= 5 and before and after, (n, len(during), len(before), len(after))
        text = during[0]["title"]
        assert text and {s["title"] for s in during} == {text}, (n, {s["title"] for s in during})
        for s in before + after:
            assert _own_title(s["page"], s["title"]), (n, s)
        for s in before + during + after:
            assert _own_row(s["page"], s["text"]), (n, s)       # row 2 is never covered
        seen.append((log[i]["page"], text))
    assert seen == [(0, "BJUMP +4"), (1, "BJUMP +4"), (2, "BJUMP +4"), (2, "LOOP 8")], seen

    # UTILITY: its rows are drawn in the display pass, and the JUMP SIZE push does not cover the list
    rows = [s["text"] for s in log if s["title"] == "UTILITY"]
    rows = [t for i, t in enumerate(rows) if i == 0 or t != rows[i - 1]]
    assert rows == (["A.CUE LEVEL", "QUANTIZE   ON", "QUANTIZE  OFF"] if everything else
                    ["A.CUE LEVEL", "JUMP SIZE   4", "JUMP SIZE   8"])

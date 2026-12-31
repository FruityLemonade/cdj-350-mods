# SPDX-License-Identifier: GPL-2.0-or-later
"""cue_points on the CDJ-350 MAIN 1.14: rekordbox cues on the browse knob.

* static: every redirect applies, alone and beside the mods that share its hooks, and the image
  passes the validator;
* the payload on the SH-2A interpreter: the cues of a track are read from ANLZ0000.EXT and
  ANLZ0000.DAT (hot cues first, memory cues after them, 8 in all), BPM LOCK + knob opens the list
  and moves through it without the browser seeing the turn, and letting go closes it.
How a jump sounds (WAV, FLAC, MP3, AAC) was measured in the emulator, by hand.
"""
import struct
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
from emu import EMU  # noqa: E402
sys.path.insert(0, str(ROOT / "mods"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import patch_main  # noqa: E402
import payloadbuild  # noqa: E402
from sh2a import Memory, Sh2a  # noqa: E402
from standins import _stub  # noqa: E402

MAIN = EMU / "extract" / "cdj350" / "c350_main_unpacked.bin"
CUES = ["cue_points", "cue_points_keys", "cue_points_start", "cue_points_write", "cue_points_table", "cue_points_rows"]
SHARED = ["beat_jump", "pcm_zero_copy"]
CTX, FILES, DATA = 0x0F000000, 0x0F001000, 0x0F002000
RAW_W7, RAW_W6, KNOB, KNOB_SEEN, TICK = 0x0CD484A2, 0x0CD484A0, 0x0CD48524, 0x0CD48526, 0x0CD2DCC0

pytestmark = pytest.mark.skipif(not payloadbuild.have_toolchain(), reason="sh-elf toolchain not installed")


@pytest.mark.skipif(not MAIN.is_file(), reason="extract/cdj350/c350_main_unpacked.bin is not present (needs CDJ_EMULATOR)")
@pytest.mark.parametrize("others", [(), SHARED])
def test_redirects_apply_and_validate(others):
    import c850loader
    import validate
    from players.cdj350 import GATED_BOOT_POOLS, LOADER_STARTUP, MAIN_PROFILE
    stock = MAIN.read_bytes()[:LOADER_STARTUP.image_len]
    report, spans = {}, {}
    names = CUES + [n for n in patch_main.mods_for("cdj350") if n.split("_keys")[0] in others] if others else CUES
    out = patch_main.patch(stock, patch_main.with_loader(names, "cdj350"), "cdj350", report, spans)
    assert {report[n][0] for n in names} == {"applied"}, report
    assert c850loader.verify(stock, out, startup=LOADER_STARTUP) == []
    rep = validate.Report()
    validate.check_main_image(stock, out, MAIN_PROFILE, spans, rep, startup=LOADER_STARTUP,
                              gated_boot_pools=GATED_BOOT_POOLS)
    assert rep.exit_code == 0, rep.text()


def tag(name, body, head):
    return name + struct.pack(">II", 12 + head, 12 + len(body)) + body


def pcob(hot, cues):
    """A PCOB section: (number, ms) per cue."""
    body = struct.pack(">IHHI", hot, 0, len(cues), 0)
    for number, ms in cues:
        body += b"PCPT" + struct.pack(">III", 0x1C, 0x38, number) + bytes(0x10) + struct.pack(">I", ms) + bytes(0x14)
    return tag(b"PCOB", body, 12)


def pco2(hot, cues):
    """A PCO2 section: (number, ms, comment) per cue."""
    body = struct.pack(">IHH", hot, len(cues), 0)
    for number, ms, text in cues:
        t = text.encode("utf-16-be") + b"\0\0"
        body += b"PCP2" + struct.pack(">IIIII", 0x10, 0x2C + len(t), number, 0, ms) + bytes(0x10) + struct.pack(">I", len(t)) + t
    return tag(b"PCO2", body, 8)


def anlz(*tags):
    body = b"".join(tags)
    return b"PMAI" + struct.pack(">II", 0x1C, 0x1C + len(body)) + bytes(16) + body


class Deck:
    def __init__(self, p, ext=b"", dat=b""):
        self.p, self.mem = p, Memory()
        m = self.mem
        m.add(0x0DE00020, p.blob)
        m.add(0x0DDFD000, bytes(0x3000))
        m.add(0x0F000000, bytes(0x10000))
        m.add(0x0CD48480, bytes(0x100))
        m.add(0x0CD48B80, bytes(0x200))
        m.add(TICK, bytes(4))
        m.add(0x0C1CAF1A, b"\0")
        m.add(0x0C7E4D00, bytes(0x400))
        m.write(0x0CD48D0E, b"\1")                          # USB
        for k, data in enumerate((ext, dat)):
            m.write(DATA + 0x2000 * k, data)
            m.put32(FILES + 4 + 4 * k, DATA + 0x2000 * k)
        m.put32(FILES, FILES + 4)                           # the next handle: a word with the read position
        m.put32(CTX + 4, 7)
        m.put32(CTX + 8, 1)
        m.write(CTX + 12, "/P/ANLZ0000.DAT".encode("utf-16-be"))
        _stub(m, 0x0C0023FA, "rts\n mov #1,r0\n")
        _stub(m, 0x0C0F8990, "mov.l 1f,r1\n mov.l @r1,r0\n mov r0,r2\n add #4,r2\n rts\n mov.l r2,@r1\n .align 2\n1: .long %#x\n" % FILES)
        _stub(m, 0x0C0F8A98, "mov.l @r7,r1\n mov r6,r0\n2: tst r6,r6\n bt 3f\n mov.b @r1+,r2\n mov.b r2,@r4\n add #1,r4\n"
                             " bra 2b\n add #-1,r6\n3: rts\n mov.l r1,@r7\n")
        _stub(m, 0x0C0F8BD4, "mov.l @r4,r1\n add r5,r1\n mov.l r1,@r4\n rts\n mov #0,r0\n")
        _stub(m, 0x0C0F8A1C, "rts\n mov #0,r0\n")

    def addr(self, name):
        a = payloadbuild.lookup(self.p.symbols, name)
        assert a is not None, name
        return a

    def get(self, name):
        return self.mem.u32(self.addr(name))

    def put16(self, addr, v):
        self.mem.write(addr, struct.pack(">H", v & 0xFFFF))

    def call(self, name, *args):
        cpu = Sh2a(self.mem)
        cpu.r[15] = 0x0DDFF000
        cpu.r[4:4 + len(args)] = [a & 0xFFFFFFFF for a in args]
        cpu.run(self.addr(name), stop=Sh2a.RET, limit=400000)
        return cpu.r[0]

    def read_cues(self):
        for _ in range(60):
            self.call("cue_points_tick", CTX, 7)
            if self.get("cue_points_reads"):
                break
        n, at = self.get("cue_points_n"), self.addr("cue_points_list")
        out = []
        for i in range(n):
            e = self.mem.read(at + 20 * i, 20)
            out.append((chr(e[4]), struct.unpack(">I", e[:4])[0], e[5:].split(b"\0")[0].decode()))
        return out

    def keys(self, held, turn=0, ms=10):
        self.put16(RAW_W7, held)
        self.put16(KNOB, self.mem.u16(KNOB) + turn)
        self.mem.put32(TICK, self.mem.u32(TICK) + ms)
        self.call("c350_cue_points_keys")

    def rows(self):
        a, b = 0x0F00F000, 0x0F00F100
        if not self.call("c350_cue_points_rows", a, b):
            return None
        return tuple(self.mem.read(x, 18).split(b"\0")[0].decode("latin-1").rstrip() for x in (a, b))


@pytest.fixture(scope="module")
def p():
    return payloadbuild.build(["cue_points"], "cdj350")


@pytest.fixture
def deck(p):
    ext = anlz(b"PXXX" + struct.pack(">II", 12, 20) + bytes(8), pco2(1, [(2, 65290, "Drop"), (4, 90000, "")]), pcob(1, [(4, 90000)]))
    dat = anlz(pcob(1, [(1, 15000), (2, 65290)]), pcob(0, [(0, 120000), (0, 30000)]))
    return Deck(p, ext, dat)


def test_cues_come_from_both_analysis_files(deck):
    assert deck.read_cues() == [("A", 15000, ""), ("B", 65290, "Drop"), ("D", 90000, ""), ("M", 30000, ""), ("M", 120000, "")]


def test_no_more_than_eight_hot_cues_first(p):
    dat = anlz(pcob(0, [(0, 1000 * k) for k in range(1, 9)]), pcob(1, [(k, 5000 * k) for k in (3, 1, 2)]))
    cues = Deck(p, anlz(), dat).read_cues()
    assert [c[0] for c in cues] == list("ABCMMMMM") and [c[1] for c in cues[3:]] == [1000, 2000, 3000, 4000, 5000]


@pytest.mark.parametrize("ext, dat", [(b"", b""), (b"PMAI\xff\xff\xff\xff", anlz(b"PCOB" + bytes(8))), (anlz(), anlz())],
                         ids=["no files", "broken files", "no cues"])
def test_files_without_cues(p, ext, dat):
    assert Deck(p, ext, dat).read_cues() == []


def test_the_knob_moves_through_the_list_while_bpm_lock_is_held(deck):
    deck.read_cues()
    deck.keys(0, 1)
    assert deck.rows() is None and deck.mem.u16(KNOB) != deck.mem.u16(KNOB_SEEN)    # stock gets the turn
    deck.put16(KNOB_SEEN, deck.mem.u16(KNOB))
    deck.keys(1)
    assert deck.rows() is None
    deck.keys(1, 1)                                         # the first click only opens the list
    assert deck.mem.u16(KNOB) == deck.mem.u16(KNOB_SEEN)
    row1, row2 = deck.rows()
    assert row1.startswith("A 1/5") and row2 == "0:15 HOT CUE"
    deck.keys(1, 1)
    assert deck.rows()[1] == "1:05 Drop"
    deck.keys(1, 9)
    assert deck.rows()[0].startswith("M 5/5") and deck.rows()[1] == "2:00 MEMORY"
    deck.keys(1, -20)
    assert deck.rows()[0].startswith("A 1/5")
    for _ in range(300):
        deck.keys(0)
    assert deck.rows() is None


def test_a_track_without_cues_says_so(p):
    deck = Deck(p, anlz(), anlz())
    deck.read_cues()
    deck.keys(1, 1)
    assert deck.rows() == ("CUE POINTS", "NONE ON TRACK")


def test_nothing_on_a_cd(deck):
    deck.read_cues()
    deck.mem.write(0x0CD48D0E, b"\0")
    deck.keys(1, 1)
    assert deck.rows() is None and deck.mem.u16(KNOB) != deck.mem.u16(KNOB_SEEN)

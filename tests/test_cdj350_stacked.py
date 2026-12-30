# SPDX-License-Identifier: GPL-2.0-or-later
"""The stacked waveforms of two linked CDJ-350s, on the SH-2A interpreter: the other deck hangs from
the top of row 1, this deck stands on the bottom of row 2, and both show the same stretch of time."""
import struct
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent))

import payloadbuild  # noqa: E402
import test_cdj350_waveform as tw  # noqa: E402
from standins import _stub  # noqa: E402

pytestmark = pytest.mark.skipif(not payloadbuild.have_toolchain(), reason="sh-elf toolchain not installed")

PEER_DATA, FADER, MOUNTED, OFF = 0x0DF50000, 0x0CD4853E, 0, 1
ONE, MOVING, NOW = 512, 1 << 31, 5000
STACKED, REVISION = 4, 5
HEAD = tw.PLAYHEAD


@pytest.fixture(scope="module")
def p():
    return payloadbuild.build(["waveform", "usbb_link"], "cdj350")


def _place(frame, speed=ONE, moving=0, revision=REVISION):
    return moving | speed << 21 | (revision & 15) << 17 | frame


def _linked(p, frame=300, height=lambda f: 31 if f % 30 == 0 else 1, frames=3000):
    """This deck at `frame` with a kick every 30 frames; the other deck's waveform at the same place."""
    m = tw._mem(p)
    sym = lambda name: tw._sym(p, name)
    m.add(PEER_DATA, bytes(0x80 | height(f) for f in range(frames)) + bytes(0xF000 - frames))
    m.add(0x0C7E4E00, bytes(0x200))
    m.add(tw.TICK_MS, struct.pack(">I", NOW))
    m.add(0x0C0D6460, struct.pack(">I", 0x0C0C62F8))
    _stub(m, 0x0C0C62F8, "mov.l 1f,r1\nmov.w @r1,r0\nrts\nnop\n.align 2\n1: .long %#x\n" % FADER)
    _stub(m, 0x0C0BAF62, "rts\nmov #0,r0")
    _stub(m, 0x0C0BAF6C, "rts\nnop")
    tw._fill(m, 0, 900, lambda f: tw.LOUD if f % 30 == 0 else tw.SOFT)
    tw._at(m, frame, 0, 900)
    m.write(0x0C7E4ED7, b"\5")                            # not playing: the place is the frame
    m.put32(sym("usbb_link_status"), MOUNTED)
    m.put32(sym("host_ready"), 1)
    m.put32(sym("waveform_view"), STACKED)
    m.put32(sym("peer_revision"), REVISION)
    m.put32(sym("peer_frames"), frames)
    m.write(sym("usbb_peer_bar"), bytes([1] + [2 + h * 5 // 31 for h in range(1, 32)]))
    m.put32(sym("place_wire"), _place(frame))
    m.put32(sym("place_at"), NOW)
    return m


def _peer(m):
    """Dots per column of row 1, None beside and at the playhead; every bar hangs from the top."""
    out = []
    for col in range(65):
        dots = "".join(line[col] for line in tw._bitmap(m, tw.ROW1))
        if abs(col - HEAD) <= 1:
            assert dots == ("#" if col == HEAD else ".") * 7
            out.append(None)
            continue
        n = dots.count("#")
        assert dots == "#" * n + "." * (7 - n), (col, dots)
        out.append(n)
    return out


def _kicks(row):
    return [c for c, n in enumerate(row) if n == 7]


def test_peaks_point_at_each_other_and_line_up(p):
    m = _linked(p)
    tw._draw(p, m)
    assert _kicks(_peer(m)) == _kicks(tw._heights(m)) == [2, 12, 32, 42, 52, 62]
    assert {n for n in _peer(m) if n is not None} == {2, 7}
    assert m.u32(tw.LOG) == 0                             # the stock meter did not draw


@pytest.mark.parametrize("late", [-9, 6, 15])
def test_a_deck_that_is_off_shows_off(p, late):
    m = _linked(p)
    m.put32(tw._sym(p, "place_wire"), _place(300 - late))
    tw._draw(p, m)
    want = [c for c in range(65) if (c - HEAD - late // 3) % 10 == 0 and abs(c - HEAD) > 1]
    assert _kicks(_peer(m)) == want


def test_both_rows_show_the_same_time(p):
    """The other deck's track has its kicks 33 frames apart and plays 10 % faster: they still line up."""
    m = _linked(p, height=lambda f: 31 if f % 33 == 0 else 1)
    m.put32(tw._sym(p, "place_wire"), _place(330, 563))
    tw._draw(p, m)
    got, want = _kicks(_peer(m)), _kicks(tw._heights(m))
    assert all(min(abs(g - w) for w in want) <= 1 for g in got) and len(got) >= len(want)


def test_a_playing_deck_moves_on_between_reports(p):
    m = _linked(p)
    m.put32(tw._sym(p, "place_wire"), _place(300, moving=MOVING))
    m.put32(tw._sym(p, "place_at"), NOW - 80)             # 6 frames, 2 columns
    tw._draw(p, m)
    assert _kicks(_peer(m)) == [0, 10, 20, 30, 40, 50, 60]


def test_reports_that_jitter_leave_the_picture_still(p):
    m = _linked(p, height=lambda f: f * 7919 % 32)
    tw._draw(p, m)
    before = _peer(m)
    for off in (1, -1, 0):
        m.put32(tw._sym(p, "place_wire"), _place(300 + off))
        tw._draw(p, m, 1)
        assert _peer(m) == before
    m.put32(tw._sym(p, "place_wire"), _place(303))
    tw._draw(p, m, 1)
    assert _peer(m) != before


def test_before_and_after_the_other_track_is_empty(p):
    m = _linked(p, frames=390)
    m.put32(tw._sym(p, "place_wire"), _place(30))
    tw._draw(p, m)
    assert set(_peer(m)[:HEAD - 10]) == {0}
    m.put32(tw._sym(p, "place_wire"), _place(360))
    tw._draw(p, m)
    assert set(_peer(m)[HEAD + 10:]) == {0} and _peer(m)[HEAD + 9]


@pytest.mark.parametrize("name,value", [("place_wire", 0x1FFFF), ("place_wire", 300 | 6 << 17 | ONE << 21),
                                        ("place_at", NOW - 1000), ("peer_revision", 0)])
def test_without_a_waveform_the_beats_hang_there(p, name, value):
    """128 BPM, half a beat past the downbeat."""
    m = _linked(p)
    m.put32(tw._sym(p, name), value)
    tw._draw(p, m)
    assert {n for n in _peer(m) if n is not None} == {0}  # nothing known of the other deck
    m.put32(tw._sym(p, "phase_peer"), 512 << 16 | 480)
    m.put32(tw._sym(p, "phase_peer_at"), NOW)
    m.put32(tw._sym(p, "tempo_reference"), 0x10000)
    tw._draw(p, m)
    row = _peer(m)
    assert {c: n for c, n in enumerate(row) if n} == {4: 4, 16: 7, 28: 4, 40: 4, 52: 4, 64: 7}


def test_rotary(p):
    """On the link: meter, stacked, CLOSE, MID, MEDIUM; without it stacked is left out."""
    m = _linked(p)
    view = tw._sym(p, "waveform_view")

    def turn(way):
        tw._call(p, m, "c350_info_scroll", way, 1)
        return m.u32(view)

    m.put32(view, 0)
    assert [turn(1) for _ in range(5)] == [4, 1, 2, 3, 3]
    assert [turn(0) for _ in range(5)] == [2, 1, 4, 0, 0]
    m.put32(tw._sym(p, "usbb_link_status"), OFF)
    assert [turn(1), turn(0)] == [1, 0]
    m.put32(view, STACKED)                                # the link was left on it
    tw._draw(p, m, 1)
    assert m.u32(tw.LOG) == 1                             # the stock meter
    assert turn(0) == 0


def test_the_place_goes_out_with_speed_and_track(p):
    m = _linked(p)
    m.write(0x0CD48D0E, b"\1")
    m.write(0x0C7E4D38, b"\0\x0c")
    m.write(FADER, struct.pack(">h", 1000))
    m.write(0x0C7E4ED7, b"\3")
    m.write(0x0C7E4D24, bytes(4))
    tw._call(p, m, "usbb_wave_tick")
    m.put32(tw.TICK_MS, NOW + 7)
    tw._call(p, m, "usbb_wave_serve", 0x12345678, tw.LOG + 64)
    assert bytes(m.read(tw.LOG + 64, 20)) == b"UDJV" + struct.pack(">IIHHI", 0x12345678, 300, 0x8000 | 563, 12, 7)

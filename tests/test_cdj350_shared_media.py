# SPDX-License-Identifier: GPL-2.0-or-later
"""USBdjLink shared metadata on the CDJ-350: played marks, History, Tag List,
the link lifecycle and the browse integration (SH-2A interpreter)."""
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
import test_cdj350_browse as tb  # noqa: E402
import test_cdj350_quant_loops as tq  # noqa: E402
from sh2a import Memory  # noqa: E402
from standins import _stub  # noqa: E402

MAIN = EMU / "extract" / "cdj350" / "c350_main_unpacked.bin"
BASE = 0x0C000000
DB = 0x0F004000
CURSOR = 0x0F007000
CTX_PTR = 0x0C991F54
CTX = 0x0C9B0000
HANDLE = 0x0C9B1000
LOG_CTX = 0x0C9B2000

# wire.response offsets (shared with the CDJ-850 layout)
R_COUNT, R_PLAYED, R_REV = 0, 4, 68
R_TAG_COUNT, R_TAGS, R_HISTORY = 356, 360, 424
# wire.request
Q_TAG_CURSOR = 456
REQ_OP, REQ_TRACK = 8, 12

SHARED_PATCHES = ["usbb_create_history", "usbb_record_history", "usbb_prepare_toggle"]
SHARED_POOLS = {0x0C050C1C: 0x0C04C8D0, 0x0C050C20: 0x0C07CB96, 0x0C050C38: 0x0C07B19C}
SHARED_READERS = {0x0C050C1C: [0x0C050A9E], 0x0C050C20: [0x0C050AAE], 0x0C050C38: [0x0C050BDC]}

needs_toolchain = pytest.mark.skipif(not payloadbuild.have_toolchain(), reason="sh-elf toolchain not installed")
needs_main = pytest.mark.skipif(not MAIN.is_file(), reason="extract/cdj350/c350_main_unpacked.bin is not present (needs CDJ_EMULATOR)")


def _sym(p, name):
    a = payloadbuild.lookup(p.symbols, name)
    assert a is not None, name
    return a


def _call(p, m, name, *args):
    return tq._call(p, m, name, *args)


def _mem(p):
    m = Memory()
    m.add(payloadbuild.BASE, p.blob)
    m.add(0x0F000000, bytes(0x8000))                      # scratch, stack, db, cursor
    m.add(0x0CD48000, bytes(0x1000))                      # player state
    m.add(0x0C7E4D00, bytes(0x400))                       # loaded track
    m.add(0x0CD2D000, bytes(0x1000))                      # tick clock
    m.add(0x0C990000, bytes(0x4000))                      # tag context pointer
    m.add(0x0C9B0000, bytes(0x4000))                      # tag context / handles
    _stub(m, 0x0C0BAF62, "rts\n mov #0,r0\n")             # irq_save
    _stub(m, 0x0C0BAF6C, "rts\n nop\n")                   # irq_restore
    _stub(m, 0x0C04C8D0, "rts\n mov #0x44,r0\n")          # stock create_history
    _stub(m, 0x0C07CB96, "rts\n mov #0x5a,r0\n")          # stock record_history
    _stub(m, 0x0C07B19C, "rts\n mov #0x77,r0\n")          # stock 0x3002 toggle
    _stub(m, 0x0C02091E, "rts\n mov #0,r0\n")             # stock tag DB client
    _stub(m, 0x0C02A92A, "rts\n mov #0,r0\n")             # stock tag refresh
    _stub(m, 0x0C06BD38, "rts\n mov #0,r0\n")             # record_of_track: none
    return m


@pytest.fixture(scope="module")
def p():
    if not payloadbuild.have_toolchain():
        pytest.skip("sh-elf toolchain not installed")
    return payloadbuild.build(["usbb_link"], "cdj350")


def _reset(p, m, on=1):
    _call(p, m, "shared_media_reset", on)


def _prepare(p, m):
    m.put32(CURSOR, 0)
    return _call(p, m, "shared_media_prepare", CURSOR)


def _response(p, m, count=0, played=(), history=0, tags=(), tag_count=None, revision=0):
    buf = _prepare(p, m)
    m.write(buf, bytes(512))
    m.put32(buf + R_COUNT, count)
    for i, t in enumerate(played):
        m.put32(buf + R_PLAYED + 4 * i, t)
    m.put32(buf + R_REV, revision)
    m.put32(buf + R_TAG_COUNT, len(tags) if tag_count is None else tag_count)
    for i, t in enumerate(tags):
        m.put32(buf + R_TAGS + 4 * i, t)
    m.put32(buf + R_HISTORY, history)
    _call(p, m, "shared_media_received")
    return buf


# ---- payload core ----

def test_disabled_shared_media_does_nothing(p):
    m = _mem(p)
    _reset(p, m, 0)
    m.put32(CURSOR, 0x1234)
    assert _call(p, m, "shared_media_prepare", CURSOR) == 0
    assert m.u32(CURSOR) == 0x1234
    assert _call(p, m, "usbb_shared_mark_played", 7) == 1
    assert _call(p, m, "usbb_shared_was_played", 7) == 0
    assert _call(p, m, "usbb_shared_played_revision") == 0


def test_played_journal_and_cursor(p):
    m = _mem(p)
    _reset(p, m, 1)
    _response(p, m, count=2, played=[41, 42])
    assert _call(p, m, "usbb_shared_was_played", 41) == 1
    assert _call(p, m, "usbb_shared_was_played", 42) == 1
    assert _call(p, m, "usbb_shared_was_played", 43) == 0
    assert _call(p, m, "usbb_shared_played_revision") == 1
    assert _call(p, m, "usbb_shared_mark_played", 41) == 1
    _prepare(p, m)
    assert m.u32(CURSOR) == 2


def test_invalid_response_is_ignored(p):
    m = _mem(p)
    _reset(p, m, 1)
    _response(p, m, count=17, played=[7] * 17)
    assert _call(p, m, "usbb_shared_was_played", 7) == 0
    assert _call(p, m, "usbb_shared_played_revision") == 0
    _response(p, m, count=1, played=[7], tag_count=17)
    assert _call(p, m, "usbb_shared_was_played", 7) == 0
    assert _call(p, m, "usbb_shared_played_revision") == 0


def test_shared_played_mark_enqueues_once(p):
    m = _mem(p)
    _reset(p, m, 1)
    assert _call(p, m, "usbb_shared_mark_played", 43) == 1
    buf = _prepare(p, m)
    assert m.u32(buf + REQ_OP) == 1 and m.u32(buf + REQ_TRACK) == 43
    _call(p, m, "shared_media_received")                 # echoes the serial: dequeued
    buf = _prepare(p, m)
    assert m.u32(buf + REQ_OP) == 0
    assert _call(p, m, "usbb_shared_mark_played", 43) == 1   # already queued? no: mark again queues
    # the first mark was dequeued without a played page, so was_played is still 0


def test_tag_inbox_full_keeps_cursor(p):
    m = _mem(p)
    _reset(p, m, 1)
    for page in range(4):
        _response(p, m, tags=[100 + page * 16 + i for i in range(16)])
    buf = _prepare(p, m)
    assert m.u32(buf + Q_TAG_CURSOR) == 64
    _response(p, m, tags=[999])                          # inbox is full: not taken
    buf = _prepare(p, m)
    assert m.u32(buf + Q_TAG_CURSOR) == 64


def test_single_shared_history(p):
    m = _mem(p)
    _reset(p, m, 1)
    _response(p, m, history=0xCAFE)
    db = DB
    assert _call(p, m, "usbb_create_history", db, 3) == 0
    assert m.u32(db + 0x27E8 + 3 * 4) == 0xCAFE
    assert _call(p, m, "usbb_create_history", db, 2) == 0x44      # not USB: stock
    assert _call(p, m, "usbb_record_history", 0xCAFE, 42, 3) == 0  # shared History: no stock row
    buf = _prepare(p, m)
    assert m.u32(buf + REQ_OP) == 4 and m.u32(buf + REQ_TRACK) == 42
    _call(p, m, "shared_media_received")
    assert _call(p, m, "usbb_record_history", 0x1111, 42, 3) == 0x5A  # own History: stock row
    buf = _prepare(p, m)
    assert m.u32(buf + REQ_OP) == 4 and m.u32(buf + REQ_TRACK) == 42

    _reset(p, m, 1)
    _response(p, m, history=0)                              # mounted before bridge's History
    assert _call(p, m, "usbb_create_history", db, 3) == 0x44


def test_tag_toggle_dedupes_bridge_echo(p):
    m = _mem(p)
    _reset(p, m, 1)
    # local add: queued for the bridge
    assert _call(p, m, "usbb_prepare_toggle", DB, 0x00080301, 55, 1) == 0x77
    buf = _prepare(p, m)
    assert m.u32(buf + REQ_OP) == 5 and m.u32(buf + REQ_TRACK) == 55
    _call(p, m, "shared_media_received")
    buf = _prepare(p, m)
    assert m.u32(buf + REQ_OP) == 0

    # a bridge event applied through shared_media_tick is not echoed back
    m.put32(CTX_PTR, CTX)
    m.put32(CTX + 0x2BB8, HANDLE)
    m.put32(HANDLE, 1)
    m.write(0x0CD48D06, b"\x02")
    m.write(0x0CD48D0E, b"\x01")
    m.write(0x0CD48D11 + 2, b"\x03")
    _response(p, m, tags=[66])
    _call(p, m, "shared_media_tick")
    assert m.u32(_sym(p, "tag_pending")) == 66
    assert _call(p, m, "usbb_prepare_toggle", DB, 0x00080301, 66, 1) == 0x77
    buf = _prepare(p, m)
    assert m.u32(buf + REQ_OP) == 0


# ---- link wiring ----

def test_list_flags_parse_share_metadata(p):
    m = _mem(p)
    _call(p, m, "set_list_flags", 2)                     # SHARE_METADATA only
    assert m.read(_sym(p, "share_metadata"), 1) == b"\x02"
    assert m.u32(_sym(p, "live_list")) == 0
    _call(p, m, "set_list_flags", 1 | 2 | 4 | 8)
    assert m.read(_sym(p, "share_metadata"), 1) == b"\x02"
    assert m.u32(_sym(p, "live_list")) == 1
    assert m.u32(_sym(p, "can_eject")) == 4
    assert m.u32(_sym(p, "peer_waveform")) == 8


def test_metadata_poll_sends_nothing_when_disabled(p):
    m = _mem(p)
    _reset(p, m, 0)
    m.put32(_sym(p, "host_ready"), 1)
    m.put32(_sym(p, "usbb_link_drive"), 1)
    _call(p, m, "poll_shared_media")
    assert m.u32(_sym(p, "req")) == 0
    assert m.u32(_sym(p, "next_handle")) == 0


def test_metadata_poll_waits_for_a_busy_request_slot(p):
    m = _mem(p)
    _reset(p, m, 1)
    m.put32(_sym(p, "host_ready"), 1)
    m.put32(_sym(p, "usbb_link_drive"), 1)
    m.put32(_sym(p, "req"), 1)                            # PENDING: an audio read has the slot
    # The first wait ends with the computer gone, so xfer() gives up there.
    _stub(m, 0x0C0C2AF0, "mov.l 1f,r1\n mov #1,r0\n rts\n mov.l r0,@r1\n .align 2\n1: .long 0x%08X\n"
          % _sym(p, "lost_host"))                         # delay_ms
    _call(p, m, "poll_shared_media")
    assert m.u32(_sym(p, "lost_host")) == 1               # it waited instead of skipping the poll
    assert m.u32(_sym(p, "req")) == 1                     # and left the read alone
    assert m.u32(_sym(p, "next_handle")) == 0


def _finish_requests(p, m, result=0):
    """delay_ms as a computer that answers: the request is done, and an eject is allowed (2)."""
    _stub(m, 0x0C0C2AF0, """
        mov.l 1f,r1
        mov #3,r0
        mov.l r0,@r1
        mov.l 2f,r1
        mov.l 3f,r0
        mov.l r0,@r1
        mov.l 4f,r1
        mov #2,r0
        rts
        mov.l r0,@r1
        .align 2
    1:  .long %#x
    2:  .long %#x
    3:  .long %#x
    4:  .long %#x
    """ % (_sym(p, "req"), _sym(p, "req") + 28, result, _sym(p, "eject_reply")))


@pytest.mark.parametrize("plays", [0, 1, 3])
def test_eject_sends_the_waiting_plays_first(p, plays):
    m = _mem(p)
    _reset(p, m, 1)
    for name in ("host_ready", "usbb_link_drive", "eject_drive"):
        m.put32(_sym(p, name), 1)
    for track in range(plays):
        _call(p, m, "usbb_record_history", 5, 40 + track, 3)
    assert _call(p, m, "shared_media_pending") == (plays > 0)
    _finish_requests(p, m)
    assert _call(p, m, "eject_allowed") == 1
    assert _call(p, m, "shared_media_pending") == 0
    assert m.u32(_sym(p, "next_handle")) == 1 + plays      # the question, then one per play


# ---- browse integration ----

@needs_toolchain
def test_shared_played_mark_reaches_browse():
    pk = payloadbuild.build(["browse", "usbb_link"], "cdj350")
    m = tb._mem(pk)
    m.add(0x0F000000, bytes(0x8000))
    tb._call(pk, m, "browse_mount_export", 3)
    tb._call(pk, m, "browse_tick")
    _reset(pk, m, 1)
    buf = _prepare(pk, m)
    m.write(buf, bytes(512))
    m.put32(buf + R_COUNT, 1)
    m.put32(buf + R_PLAYED, 43)
    _call(pk, m, "shared_media_received")
    assert tb._call(pk, m, "browse_played", 43) == 1
    tb._entry(m, 43, "AAA")
    tb._call(pk, m, "browse_add_item", 0x77, 0x04, 0x10, tb.CACHE + 0x14)
    assert tb._arg(m, 1, 3) != tb.CACHE + 0x14
    assert tb._utf16(m, tb._arg(m, 1, 3)) == "*AAA"


@needs_toolchain
def test_shared_played_revision_changes_track_cache_key():
    pk = payloadbuild.build(["browse", "usbb_link"], "cdj350")
    m = tb._mem(pk)
    m.add(0x0F000000, bytes(0x8000))
    _reset(pk, m, 1)
    tb._call(pk, m, "browse_mount_export", 3)
    base = tb._request(pk, m, 1, request=0x1004)
    assert base & 0xFFFFF == 1                            # shared revision 0: unchanged low bits
    buf = _prepare(pk, m)
    m.write(buf, bytes(512))
    m.put32(buf + R_COUNT, 1)
    m.put32(buf + R_PLAYED, 43)
    _call(pk, m, "shared_media_received")
    key = tb._request(pk, m, 1, request=0x1004)
    assert key != base and (key & 0x3) == (base & 0x3)
    assert ((key >> 8) & 0xFFF) == ((base >> 8) & 0xFFF)


@needs_toolchain
def test_an_open_list_is_drawn_again_for_a_shared_played_mark():
    pk = payloadbuild.build(["browse", "usbb_link"], "cdj350")
    m = tb._mem(pk)
    m.add(0x0F000000, bytes(0x8000))
    _reset(pk, m, 1)
    tb._call(pk, m, "browse_mount_export", 3)
    m.put32(_sym(pk, "open_results"), 1)
    _stub(m, 0x0C0C62F8, "rts\n mov #0,r0\n")             # the pitch: the fader at 0
    m.add(0x0CD2D000, bytes(0x1000))                      # tick clock
    m.add(0x0CD48BE0, bytes(4))                           # the screen: playback
    m.add(0x0C0D6460, _sym(pk, "usbb_tempo_pitch").to_bytes(4, "big"))
    redraws = lambda: tb._calls(m, 11)
    tb._call(pk, m, "browse_key_tick")
    assert redraws() == 0
    m.put32(_sym(pk, "played_revision"), 1)
    tb._call(pk, m, "browse_key_tick")                    # behind the playback screen
    assert redraws() == 0
    m.write(0x0CD48BE1, b"\x01")
    m.put32(0x0C9998F0, 2)                                # the browser waits for a reply
    tb._call(pk, m, "browse_key_tick")
    assert redraws() == 0
    m.put32(0x0C9998F0, 4)
    tb._call(pk, m, "browse_key_tick")
    tb._call(pk, m, "browse_key_tick")
    assert redraws() == 1


# ---- static hooks ----

@needs_main
def test_shared_pool_words_have_one_reader_and_no_boot_closure():
    import bootcrit
    img = MAIN.read_bytes()
    bc = bootcrit.closure(img, BASE, byteorder=">")
    readers = {pool: [] for pool in SHARED_POOLS}
    for pc in range(BASE, BASE + len(img) - 1, 2):
        w = struct.unpack_from(">H", img, pc - BASE)[0]
        if (w & 0xF000) == 0xD000:
            pool = (pc & ~3) + 4 + (w & 0xFF) * 4
            if pool in readers:
                readers[pool].append(pc)
    for pool, old in SHARED_POOLS.items():
        assert struct.unpack_from(">I", img, pool - BASE)[0] == old, hex(pool)
        assert readers[pool] == SHARED_READERS[pool], (hex(pool), [hex(r) for r in readers[pool]])
        assert not bc.hit(pool - BASE, pool - BASE + 4), hex(pool)


@needs_main
@needs_toolchain
def test_shared_media_redirects_apply_and_validate():
    import c850loader
    import validate
    from players.cdj350 import GATED_BOOT_POOLS, LOADER_STARTUP, MAIN_PROFILE
    stock = MAIN.read_bytes()[:LOADER_STARTUP.image_len]
    report, spans = {}, {}
    out = patch_main.patch(stock, patch_main.with_loader(SHARED_PATCHES, "cdj350"), "cdj350", report, spans)
    assert {report[n][0] for n in SHARED_PATCHES} == {"applied"}, report
    assert c850loader.verify(stock, out, startup=LOADER_STARTUP) == []
    rep = validate.Report()
    validate.check_main_image(stock, out, MAIN_PROFILE, spans, rep, startup=LOADER_STARTUP,
                              gated_boot_pools=GATED_BOOT_POOLS)
    assert rep.exit_code == 0, rep.text()

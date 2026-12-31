# SPDX-License-Identifier: GPL-2.0-or-later
"""usbb_link's Tempo and Beat Sync on the CDJ-350, on the SH-2A interpreter: BPM LOCK is the sync
button in USB link mode only, sync stays on for the next track, the master role, quantized Play, the
beat clock, and what the display shows."""
import struct
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "mods"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import payloadbuild  # noqa: E402
import test_cdj350_quant_loops as tq  # noqa: E402
from sh2a import Memory, Sh2a  # noqa: E402
from standins import _stub  # noqa: E402

pytestmark = pytest.mark.skipif(not payloadbuild.have_toolchain(), reason="sh-elf toolchain not installed")

STATE, FEEDER, PANEL = 0x0CD48400, 0x0C7E4C00, 0x0C9B8000     # RAM blocks
TICK, TRACK, AUDIO = 0x0CD2DCC0, 0x0C7E4D38, 0x0C7E4ED7
W7, W8, JOG = 0x0CD484A2, 0x0CD484A4, 0x0CD4849C              # panel words
K0, K1, K2 = 0x0CD48508, 0x0CD4850A, 0x0CD4850C
TEMPO_RANGE, FADER, LOCK_ACTIVE, LOCK_EDIT = 0x0CD48BC5, 0x0CD4853E, 0x0CD4843C, 0x0CD4843D
PITCH_WIDE, PITCH_SCALE = 0x0CD4853A, 0x0CD4853C
PITCH_WORD, BPM_LOCK_CMD = 0x0C0D6460, 0x0C0C62F8
READ_INDEX, READ_PTR = 0x0C7E4D10, 0x0C7E4D24
RING, SECTOR, BLOCK = 0x0C1D7710, 0x930, 0x150
W7_PLAY, W7_LOCK, W8_MASTER_TEMPO, W8_RANGE = 0x0200, 0x0001, 0x0004, 0x0008
K0_PLAY, K1_MASTER_TEMPO, K1_RANGE, K2_LOCK = 0x2000, 0x0100, 0x0200, 0x0004
LOADING, PLAYING, LOOPING, PAUSED, CUED = 1, 3, 4, 5, 6
OFF, ARMED, FOLLOWING, PICKUP = range(4)
TEMPO, BEAT = "tempo", "beat"
LINK = 0x30000                       # supported, beat control
GRANTED, BUSY, MASTER = LINK | 0x8000, LINK | 0x4000, LINK | 0xC000
OFFER_BEAT = 0x80000
NUDGE = 0x100000                     # local TEMPO_REF_MASTER_NUDGE
BPM = 130 * 25                       # the other deck; this one's track is 128
CLAIM, YIELD = 16, 32
PITCH = 156                          # 128 -> 130 in 1/100 %
PERIOD = 469                         # ms a beat, 128 BPM
DIGITS = bytes(range(0x30, 0x3A)) + b"\0"


class Deck:
    def __init__(self, p):
        self.p = p
        self.mem = mem = Memory()
        mem.add(payloadbuild.BASE, p.blob)
        mem.add(0x0F000000, bytes(0x4000))
        mem.add(STATE, bytes(0xA00))
        mem.add(FEEDER, bytes(0x500))
        mem.add(PANEL, bytes(0x3000))
        mem.add(0x0C1CAF00, bytes(0x100))
        mem.add(0xFFFC1C00, bytes(0x100))                 # USB function registers (EP0 tests)
        mem.add(TICK, bytes(4))
        mem.add(0x0C9BE004, b"\xC3\x02\x10" + bytes(0x15))
        mem.add(tq.SECTOR_TABLE, b"".join(struct.pack(">4I", f, 0, 0, 0) for f in range(40)))
        mem.add(0x0C140228, DIGITS)
        mem.add(PITCH_WORD, payloadbuild.lookup(p.symbols, "usbb_tempo_pitch").to_bytes(4, "big"))
        _stub(mem, 0x0C0BAF62, "rts\nmov #0,r0")
        _stub(mem, 0x0C0BAF6C, "rts\nnop")
        _stub(mem, BPM_LOCK_CMD, "mov.l 1f,r1\nmov.w @r1,r0\nrts\nnop\n.align 2\n1: .long %#x\n" % FADER)
        _stub(mem, 0x0C0090D6, "shll2 r4\nshll2 r4\nmov.l 1f,r0\nadd r4,r0\nmov.l @r0,r0\nrts\nnop\n"
                               ".align 2\n1: .long %#x\n" % tq.SECTOR_TABLE)
        tq._put_grid(mem, tq.GRIDS["128 @0.35"])
        mem.write(tq.USB_MODE, b"\x01")
        mem.write(tq.SOURCE, b"\x02")
        mem.write(TEMPO_RANGE, b"\x01")                   # +-6 %
        mem.put32(tq.PLAY_FRAME, 237)                     # 3160 ms, 2 ms before beat 6
        mem.put32(0x0CD48468, 0x080000)
        self.put("usbb_link_status", 0)
        self.put("host_ready", 1)
        self.now = 10000
        self.track(1)
        self.play()

    def play(self, state=PLAYING):
        self.mem.write(tq.PLAYER_STATE, bytes([state] * 4))
        self.mem.write(AUDIO, b"\x03")

    def cue(self, state=CUED):
        self.mem.write(tq.PLAYER_STATE, bytes([state] * 4))
        self.mem.write(AUDIO, b"\x05")

    def track(self, number):
        self.mem.write(TRACK, struct.pack(">H", number))

    def fader(self, pitch):
        self.mem.write(FADER, struct.pack(">h", pitch))

    def addr(self, name):
        return payloadbuild.lookup(self.p.symbols, name)

    def get(self, name, size=4):
        return int.from_bytes(self.mem.read(self.addr(name), size), "big")

    def put(self, name, value, size=4):
        self.mem.write(self.addr(name), value.to_bytes(size, "big"))

    def call(self, name, *args):
        return tq._call(self.p, self.mem, name, *args)

    def keys(self, w7=0, w8=0, ms=10):
        """The panel words and the K words stock builds from them, one state tick each 10 ms; returns
        the (K0, K1, K2) left for the stock handler."""
        for _ in range(max(1, ms // 10)):
            self.now += 10
            self.mem.put32(TICK, self.now)
            self.mem.write(W7, struct.pack(">HH", w7, w8))
            self.mem.write(K0, struct.pack(">3H", K0_PLAY if w7 & W7_PLAY else 0,
                                           (w8 & (W8_MASTER_TEMPO | W8_RANGE)) << 6,
                                           K2_LOCK if w7 & W7_LOCK else 0))
            self.call("usbb_quantized_play_tick", 1)
        return tuple(self.mem.u16(k) for k in (K0, K1, K2))

    def sync(self):
        """BPM LOCK + TEMPO RANGE, BPM LOCK up first."""
        assert self.keys(W7_LOCK) == (0, 0, 0), "stock must not see the keys"
        assert self.keys(W7_LOCK, W8_RANGE) == (0, 0, 0)
        assert self.keys(0, W8_RANGE) == (0, 0, 0)
        self.keys()

    def master(self):
        self.keys(W7_LOCK)
        assert self.keys(W7_LOCK, W8_MASTER_TEMPO) == (0, 0, 0)
        assert self.keys(0, W8_MASTER_TEMPO) == (0, 0, 0)
        self.keys()

    def run(self, reference, ms=10, link=1):
        for _ in range(ms // 10):
            self.now += 10
            self.mem.put32(TICK, self.now)
            self.call("usbb_tempo_tick", link, reference, 0)

    @property
    def state(self):
        return self.get("usbb_tempo_state")

    @property
    def wanted(self):
        return self.get("usbb_sync_wanted")

    @property
    def beat(self):
        return self.get("beat_enabled", 1)

    @property
    def flags(self):
        return self.call("usbb_tempo_flags")

    def pitch(self):
        return tq._s32(self.call("usbb_tempo_pitch", 9, 0, 0))


@pytest.fixture(scope="module")
def payload():
    return payloadbuild.build(["usbb_link"], "cdj350")


@pytest.fixture
def deck(payload):
    d = Deck(payload)
    d.run(LINK | BPM, 1000)
    return d


def call_big(deck, name, *args):
    """Call a routine that polls a USB FIFO (its spin limit needs more than the default interpreter cap)."""
    cpu = Sh2a(deck.mem)
    cpu.r[15] = 0x0F003800
    for i, a in enumerate(args):
        cpu.r[4 + i] = a & 0xFFFFFFFF
    cpu.run(payloadbuild.lookup(deck.p.symbols, name), Sh2a.RET, limit=1000000)
    return cpu.r[0]


def text(deck):
    a, out = deck.get("ui_flash_msg"), b""
    while a and (c := deck.mem.read(a + len(out), 1)) != b"\0":
        out += c
    assert len(out) <= 13
    return out.decode()


# ---- the button ----

@pytest.mark.parametrize("why", ["stick", "disc", "lock edit"])
def test_bpm_lock_stays_stock_outside_link_mode(deck, why):
    if why == "stick":
        deck.put("usbb_link_status", 1)                   # OFF
    elif why == "disc":
        deck.mem.write(tq.SOURCE, b"\0")
        deck.mem.write(tq.USB_MODE, b"\0")
    else:
        deck.mem.write(LOCK_EDIT, b"\x01")
    assert deck.keys(W7_LOCK, ms=100) == (0, 0, K2_LOCK)
    assert not deck.call("c350_bpm_lock_taken")
    assert deck.keys(W7_LOCK, W8_MASTER_TEMPO) == (0, K1_MASTER_TEMPO, K2_LOCK)
    deck.keys()
    assert not deck.get("toggle_pending", 1) and not deck.get("master_pending", 1)


def test_a_tap_goes_back_to_stock_unless_sync_is_on(deck):
    """beat_jump replays the tap: BPM LOCK stays BPM LOCK, but can't end sync by accident."""
    deck.keys(W7_LOCK)
    deck.keys()
    assert not deck.call("c350_bpm_lock_taken") and not deck.get("toggle_pending", 1)
    deck.put("usbb_sync_wanted", 1)
    deck.keys(W7_LOCK)
    deck.keys()
    assert deck.call("c350_bpm_lock_taken"), "the release belongs to the press"
    deck.keys()
    assert not deck.call("c350_bpm_lock_taken") and not deck.get("toggle_pending", 1)


def test_shift_and_tempo_range_switch_sync(deck):
    deck.keys(W7_LOCK)
    deck.keys(W7_LOCK, W8_RANGE)
    assert deck.get("toggle_pending", 1) and not deck.get("master_pending", 1)
    assert deck.call("c350_bpm_lock_taken")
    deck.put("toggle_pending", 0, 1)
    assert deck.keys(W7_LOCK, W8_RANGE) == (0, 0, 0)
    assert not deck.get("toggle_pending", 1), "once per press"


def test_sync_says_why_while_bpm_lock_is_on(deck):
    deck.mem.write(LOCK_ACTIVE, b"\x01")
    deck.sync()
    deck.run(LINK | BPM)
    assert text(deck) == "BPM LOCK ON" and not deck.state


def test_master_tempo_alone_stays_stock(deck):
    assert deck.keys(0, W8_MASTER_TEMPO) == (0, K1_MASTER_TEMPO, 0)
    assert deck.keys(0, W8_RANGE) == (0, K1_RANGE, 0)


# ---- following, and sync left on ----

def nudge(deck):
    jog = deck.mem.u16(JOG) + 64
    deck.mem.write(JOG, struct.pack(">H", jog))
    deck.run(GRANTED | BPM)


def test_hello_advertises_nudge_and_keeps_existing_capabilities(payload):
    d = Deck(payload)
    assert d.addr("link_capabilities") is not None
    caps = d.call("link_capabilities")
    assert caps & 64
    assert caps & (1 | 2 | 4 | 8 | 16 | 32) == (1 | 2 | 4 | 8 | 16 | 32)


def test_28_byte_phase_reply_sets_master_nudge(deck):
    call_big(deck, "serve_phase", 0x4000, BPM, 28)
    assert deck.get("tempo_reference") & NUDGE
    pkt = deck.addr("phase_pkt")
    assert deck.mem.read(pkt + 24, 4) == bytes(4)
    call_big(deck, "serve_phase", 0x4000, BPM, 24)
    assert not deck.get("tempo_reference") & NUDGE
    call_big(deck, "serve_phase", 0, BPM, 28)
    assert not deck.get("tempo_reference") & NUDGE


def test_stale_reference_clears_master_nudge(deck):
    deck.mem.put32(TICK, deck.now)
    deck.put("tempo_reference", LINK | MASTER | BPM | NUDGE)
    deck.put("phase_peer_at", deck.now - 1000)
    deck.put("phase_peer", 0)
    assert not deck.call("usbb_tempo_reference", 0x0F000000) & NUDGE


def test_master_nudge_flags_and_follower_drops_to_tempo_sync(payload):
    master = Deck(payload)
    master.run(MASTER | BPM, 100)
    assert master.get("usbb_sync_master") == 1
    jog = master.mem.u16(JOG) + 64
    master.mem.write(JOG, struct.pack(">H", jog))
    master.run(MASTER | BPM, 20)
    assert master.flags & 64
    master.run(MASTER | BPM, 300)
    assert not master.flags & 64

    follower = Deck(payload)
    follower.run(LINK | BPM, 1000)
    follow(follower, BEAT)
    follower.run(LINK | BPM | NUDGE, 20)
    assert not follower.beat and follower.state == FOLLOWING


def follow(deck, mode=BEAT):
    deck.sync()
    deck.run(GRANTED | BPM, 50)
    assert deck.state == FOLLOWING and deck.beat
    if mode == TEMPO:
        nudge(deck)
        assert deck.state == FOLLOWING and not deck.beat


@pytest.mark.parametrize("mode", [BEAT, TEMPO])
def test_sync_switches_off_and_on(deck, mode):
    """CDJ-3000X manual, Beat Sync: off keeps the tempo until the slider meets it."""
    follow(deck, mode)
    deck.fader(PITCH)                       # no control while synced
    deck.run(GRANTED | BPM, 50)
    deck.fader(0)
    deck.run(GRANTED | BPM, 50)
    assert deck.state == FOLLOWING
    deck.sync()
    deck.run(GRANTED | BPM)
    assert (deck.state, deck.wanted, deck.pitch()) == (PICKUP, 0, PITCH)
    deck.sync()
    deck.run(LINK | BPM, 50)
    deck.run(GRANTED | BPM, 50)
    assert deck.state == FOLLOWING and deck.beat
    deck.sync()
    deck.run(GRANTED | BPM)
    deck.fader(PITCH + 5)
    deck.run(LINK | BPM)
    assert deck.state == OFF and text(deck) == "FADER ACTIVE"


def test_a_playing_deck_left_with_sync_on_follows_on_a_press(deck):
    follow(deck)
    deck.cue(LOADING)
    deck.track(2)
    deck.run(LINK, 1000)
    deck.play()
    deck.run(LINK, 2000)
    deck.sync()
    deck.run(LINK | BPM, 50)                # the other deck plays: follow it
    deck.run(GRANTED | BPM, 50)
    assert deck.state == FOLLOWING
    deck.run(LINK, 2000)
    assert deck.state == PICKUP
    deck.sync()
    deck.run(LINK)                          # nothing plays: off
    assert not deck.wanted and text(deck) == "SYNC OFF"


@pytest.mark.parametrize("mode", [BEAT, TEMPO])
def test_sync_stays_on_for_the_next_track(deck, mode):
    follow(deck, mode)                      # a nudge lasts for its track only
    assert deck.wanted and deck.pitch() == PITCH
    deck.cue(LOADING)
    deck.run(GRANTED | BPM, 800)
    assert deck.state == ARMED and deck.flags & 1
    deck.track(2)
    deck.run(GRANTED | BPM, 100)
    deck.cue()
    deck.run(GRANTED | BPM, 50)
    assert deck.state == FOLLOWING and deck.beat and deck.pitch() == PITCH


def test_switching_sync_off_is_kept_too(deck):
    follow(deck, TEMPO)
    deck.sync()
    deck.run(GRANTED | BPM)
    assert deck.state == PICKUP and not deck.wanted
    deck.cue(LOADING)
    deck.track(2)
    deck.run(LINK | BPM, 3000)
    deck.cue()
    deck.run(LINK | BPM, 3000)
    assert deck.state == PICKUP and not deck.flags & 1


def test_a_deck_playing_alone_is_not_pulled_along_later(deck):
    follow(deck)
    deck.cue(LOADING)
    deck.track(2)
    deck.run(LINK, 1000)
    deck.play()
    deck.run(LINK, 2000)
    assert deck.state == PICKUP and deck.wanted and not deck.flags & 1
    deck.run(LINK | BPM, 1000)              # the other deck starts
    assert deck.state == PICKUP
    deck.cue()
    deck.run(LINK | BPM, 600)               # stopped: armed again, the held pitch kept
    assert deck.state == ARMED and deck.pitch() == PITCH
    deck.run(GRANTED | BPM, 20)
    assert deck.state == FOLLOWING


@pytest.mark.parametrize("why", ["grid", "range"])
def test_a_track_that_cannot_sync_waits_and_the_next_one_can(deck, why):
    follow(deck)
    deck.cue(LOADING)
    deck.track(2)
    deck.run(GRANTED | BPM, 500)
    grid = deck.mem.read(tq.GRID_CTX + 0x74, 4)
    far = 260 * 25 if why == "range" else BPM       # past WIDE (+100 %)
    if why == "grid":
        deck.mem.write(tq.GRID_CTX + 0x74, bytes(4))
        deck.mem.write(tq.BASE_TENTHS, b"\0\0")
    deck.cue()
    deck.run(GRANTED | far, 2000)
    assert deck.state == ARMED and text(deck) == ("NO BEAT GRID" if why == "grid" else "OUT OF RANGE")
    deck.play()
    deck.run(GRANTED | far, 2000)
    assert deck.state == PICKUP and deck.wanted
    deck.mem.write(tq.GRID_CTX + 0x74, grid)
    deck.mem.write(tq.BASE_TENTHS, struct.pack(">H", 1280))
    deck.cue(LOADING)
    deck.track(3)
    deck.run(GRANTED | BPM, 500)
    deck.cue()
    deck.run(GRANTED | BPM, 50)
    assert deck.state == FOLLOWING


def test_sync_on_picks_smallest_range_to_reach_master(deck):
    deck.sync()
    deck.run(GRANTED | (138 * 25), 50)                    # 128 -> 138 BPM: +7.8 %
    assert deck.state == FOLLOWING
    assert deck.mem.read(TEMPO_RANGE, 1) == b"\x02"       # +-10 %
    assert deck.mem.read(PITCH_WIDE, 1) == b"\x00"
    assert int.from_bytes(deck.mem.read(PITCH_SCALE, 2), "big") == 200
    assert deck.pitch() == 781


def test_range_grows_only_when_master_leaves_it(deck):
    deck.sync()
    deck.run(GRANTED | (138 * 25), 50)
    assert deck.mem.read(TEMPO_RANGE, 1) == b"\x02"
    deck.run(GRANTED | (146 * 25), 50)                    # +14.1 %: +-16 %
    assert deck.mem.read(TEMPO_RANGE, 1) == b"\x03"
    assert int.from_bytes(deck.mem.read(PITCH_SCALE, 2), "big") == 320
    deck.run(GRANTED | (130 * 25), 50)                    # back inside: stays at 16 %
    assert deck.mem.read(TEMPO_RANGE, 1) == b"\x03"
    assert deck.pitch() == PITCH
    deck.run(GRANTED | (250 * 25), 50)                    # +95 %: WIDE
    assert deck.state == FOLLOWING
    assert deck.mem.read(TEMPO_RANGE, 1) == b"\x04"
    assert deck.mem.read(PITCH_WIDE, 1) == b"\x01"
    assert int.from_bytes(deck.mem.read(PITCH_SCALE, 2), "big") == 200


def test_master_beyond_wide_does_not_sync(deck):
    follow(deck)
    deck.run(GRANTED | (260 * 25), 50)                    # +103 %: out of range
    assert deck.state != FOLLOWING
    assert deck.state in (ARMED, PICKUP)
    assert deck.mem.read(TEMPO_RANGE, 1) == b"\x01"


def test_sync_comes_back_after_the_link_dropped(deck):
    follow(deck)
    deck.run(0, 1000, link=0)
    assert deck.state == PICKUP and deck.wanted and deck.pitch() == PITCH
    deck.cue(LOADING)
    deck.track(0)
    deck.run(0, 1000, link=0)
    deck.track(2)
    deck.run(LINK, 1000)
    deck.cue()
    deck.run(GRANTED | BPM, 50)
    assert deck.state == FOLLOWING and deck.beat


def test_the_master_follows_with_its_next_track(deck):
    follow(deck)
    deck.run(MASTER | BPM, 100)
    assert deck.get("usbb_sync_master") and deck.state == PICKUP and deck.wanted
    for wanted, shown in ((0, "SYNC OFF"), (1, "BEAT SYNC ON")):
        deck.sync()                  # sets what the next track does
        deck.run(MASTER | BPM)
        assert deck.wanted == wanted and text(deck) == shown
    deck.cue(LOADING)
    deck.track(2)
    deck.run(LINK | BPM, 600)
    assert deck.state == ARMED
    deck.cue()
    deck.run(GRANTED | BPM, 50)
    assert deck.state == FOLLOWING


def test_claim_is_sent_until_the_role_arrives(deck):
    follow(deck)
    deck.master()
    deck.run(GRANTED | BPM, 50)
    assert deck.flags & CLAIM
    deck.run(MASTER | BPM)
    assert not deck.flags & CLAIM and text(deck) == "SYNC MASTER"
    assert deck.state == PICKUP and deck.pitch() == PITCH


def test_claim_refusals(deck):
    deck.master()
    deck.run(LINK | BPM, 1100)              # an older bridge, or a master on the LAN
    assert not deck.flags & CLAIM and text(deck) == "NOT ACCEPTED"
    deck.cue()
    deck.master()
    deck.run(LINK | BPM)
    assert not deck.flags & CLAIM and text(deck) == "NOT PLAYING"


def test_the_combo_on_the_master_passes_the_role_on(deck):
    deck.run(MASTER | BPM, 100)
    deck.master()
    deck.run(MASTER | BPM, 100)
    assert deck.flags & YIELD
    deck.run(GRANTED | BPM | OFFER_BEAT)
    assert not deck.flags & YIELD and deck.state == FOLLOWING
    deck.run(MASTER, 100)                   # nobody to pass it to
    deck.master()
    deck.run(MASTER, 1100)
    assert not deck.flags & YIELD and text(deck) == "PEER STOPPED"


@pytest.mark.parametrize("mode", [BEAT, TEMPO])
def test_the_old_master_takes_the_offered_place(deck, mode):
    deck.run(MASTER | BPM, 100)
    assert not deck.flags & 1
    deck.run(GRANTED | BPM | (OFFER_BEAT if mode == BEAT else 0), 10)
    assert deck.state == FOLLOWING and deck.wanted and deck.beat == (mode == BEAT)
    assert not deck.get("beat_snap_pending", 1), "a playing deck must not jump"


def test_a_late_grant_is_not_an_offer(deck):
    follow(deck, TEMPO)
    deck.sync()
    deck.run(GRANTED | BPM, 100)            # the bridge has not seen the release yet
    assert deck.state == PICKUP
    deck.run(LINK | BPM, 300)
    assert deck.state == PICKUP


# ---- quantized Play ----

@pytest.fixture
def press(payload):
    def run(offset):
        """Press PLAY `offset` ms from the master's beat: (snap pending, play start - beat in ms)."""
        d = Deck(payload)
        d.cue()
        beat_at = 8 * PERIOD

        def at(now):                                      # the master's clock, matching the cue on a beat
            d.now = now - 10
            d.put("phase_peer", (now * 1024 // PERIOD & 0xFFF) << 16 | PERIOD)
            d.put("phase_peer_at", now)

        d.put("tempo_reference", GRANTED | 128 * 25)
        d.put("usbb_tempo_state", FOLLOWING)
        d.put("beat_enabled", 1, 1)
        d.put("link_mounted", 1, 1)
        now = beat_at + offset
        at(now)
        seen = d.keys(W7_PLAY)[0]
        snap = d.get("beat_snap_pending", 1)
        if seen:                                          # the stock handler gets the press
            return snap, offset
        assert d.get("play_queued", 1)
        while not d.mem.u16(K0) & K0_PLAY:
            now += 10
            at(now)
            d.mem.put32(TICK, now)
            d.call("usbb_quantized_play_tick", 1)
            assert now < beat_at + 3 * PERIOD
        return d.get("beat_snap_pending", 1), now - beat_at
    return run


@pytest.mark.parametrize("offset", [0, 5, 20, 50, 100])
def test_late_press_plays_at_once_and_snaps(press, offset):
    assert press(offset) == (1, offset)


@pytest.mark.parametrize("offset", [-300, -100, -50])
def test_early_press_waits_for_its_beat(press, offset):
    snap, start = press(offset)
    assert snap == 0 and -20 <= start <= 10


def test_press_past_a_quarter_beat_waits_for_the_next(press):
    snap, start = press(150)
    assert snap == 0 and PERIOD - 20 <= start <= PERIOD + 10


# ---- the beat clock ----

def at(deck, frame, block, *, play_frame, offset=0):
    deck.mem.write(READ_INDEX, struct.pack(">H", frame))
    deck.mem.put32(READ_PTR, RING + frame * SECTOR + block * BLOCK + offset)
    deck.mem.put32(tq.PLAY_FRAME, play_frame)


def phase_at(ms):
    """1/1024 beat on the grid "128 @0.35", whose first beat is at 350 ms."""
    return (ms - 350) % (4 * PERIOD) * 1024 // PERIOD


@pytest.mark.parametrize("state", [PLAYING, LOOPING])
def test_playing_clock_follows_each_pcm_block(deck, state):
    deck.play(state)
    for b in range(200, 221):                             # 381 ms on
        at(deck, b // 7, b % 7, play_frame=35)
        assert deck.call("usbb_grid_clock") >> 16 == phase_at((b * 40 + 10) // 21)


@pytest.mark.parametrize("state", [PAUSED, CUED])
def test_stopped_clock_uses_play_frame(deck, state):
    deck.cue(state)
    at(deck, 9, 4, play_frame=30)                         # the pause stutter moves the pointer
    assert deck.call("usbb_grid_clock") >> 16 == phase_at(400)


# ---- the display ----

S = 0x0C9B8170
METER = 0x0C9B8ABF, 0x0C9B89F4, 0x0C9B8A48


def staging(deck, i):
    return deck.mem.read(S + i, 1)[0]


def test_the_readouts_show_what_sync_plays(deck):
    deck.mem.write(S + 28, b"\x28")                       # BPM shown, TEMPO with two decimals
    deck.call("c350_usbb_link_readouts")
    assert deck.mem.read(S + 16, 8) == bytes(8), "stock digits while the fader has the pitch"
    follow(deck)
    deck.call("c350_usbb_link_readouts")
    assert deck.mem.read(S + 20, 4)[::-1] == b"1300"
    assert deck.mem.read(S + 16, 3)[::-1] == b"156" and staging(deck, 31) & 0x83 == 3
    deck.mem.write(S + 28, b"\x20")                       # stock shows no BPM
    deck.mem.write(S + 20, bytes(4))
    deck.call("c350_usbb_link_readouts")
    assert deck.mem.read(S + 20, 4) == bytes(4)


@pytest.mark.parametrize("pitch,wide,digits,signs,points", [
    (-250, 0, b"250", 0x02, 0x20), (1234, 0, b"234", 0x83, 0x20), (0, 0, b"000", 0, 0x20),
    (5, 0, b"005", 0x03, 0x20), (-4560, 1, b"456", 0x02, 0x10), (120, 1, b"\x0012", 0x03, 0x10)])
def test_tempo_digits(deck, pitch, wide, digits, signs, points):
    deck.put("usbb_tempo_state", FOLLOWING)
    deck.put("usbb_tempo_applied_pitch", pitch & 0xFFFFFFFF)
    deck.mem.write(0x0CD4853A, bytes([wide]))
    deck.mem.write(S + 28, bytes([0x30 ^ points]))
    deck.mem.write(S + 31, b"\x83")
    deck.call("c350_usbb_link_readouts")
    assert deck.mem.read(S + 16, 3)[::-1] == digits
    assert (staging(deck, 31) & 0x83, staging(deck, 28) & 0x30) == (signs, points)


@pytest.mark.parametrize("reference,playing,link,lit", [
    (MASTER, True, 1, True), (GRANTED, True, 1, False), (LINK, True, 1, False),
    (MASTER, False, 1, False), (MASTER, True, 0, False)])
def test_the_pc_lamp_marks_the_master(deck, reference, playing, link, lit):
    if not playing:
        deck.cue()
    deck.run(reference | BPM, 50)
    deck.put("usbb_link_status", 0 if link else 1)        # MOUNTED / OFF
    for stock in (0x80, 0xF2):
        deck.mem.write(S + 32, bytes([stock]))
        deck.call("c350_usbb_link_readouts")
        assert staging(deck, 32) == stock | (4 if lit else 0)


def lock_sign(deck):
    seen = set()
    for t in (0x1000, 0x1200):
        deck.mem.put32(TICK, t)
        deck.mem.write(S + 31, b"\0")
        deck.call("c350_usbb_link_readouts")
        seen.add(bool(staging(deck, 31) & 8))
    return seen


def test_the_lock_sign_is_on_in_beat_sync_and_flashes_in_tempo_sync(deck):
    assert lock_sign(deck) == {False}
    follow(deck)
    assert lock_sign(deck) == {True}
    nudge(deck)
    assert lock_sign(deck) == {True, False}


def picture(deck, cells):
    """The 65 columns of a row of cells, as 7-bit numbers, bottom dot = bit 0."""
    out = []
    for i in range(13):
        dots = int.from_bytes(deck.mem.read(cells + i * 6, 6), "little")
        out += [sum((dots >> (row * 5 + 4 - c) & 1) << row for row in range(7)) for c in range(5)]
    return out


def test_the_phase_meter_shows_both_decks_in_link_mode_only(deck):
    page, row1, row2 = METER
    deck.mem.write(page, b"\x01")
    at(deck, 0, 0, play_frame=0)
    deck.cue()
    deck.mem.put32(tq.PLAY_FRAME, 27)                     # 360 ms: 10 ms into beat 1
    deck.put("tempo_reference", GRANTED | BPM)
    deck.put("phase_peer", 1024 << 16 | PERIOD)           # the other deck is on beat 2
    deck.put("phase_peer_at", deck.now)
    deck.call("c350_usbb_link_readouts")
    upper, lower = picture(deck, row1), picture(deck, row2)
    assert [i for i, c in enumerate(lower) if c == 0x7F] == [32]
    assert [i for i, c in enumerate(upper) if c == 0x7F] == [16]
    assert [i for i, c in enumerate(upper) if c == 0x0F] == [0, 32, 48]
    assert len([c for c in lower if c == 0x78]) == 3
    for hide in ("stick", "page"):
        deck.mem.write(row1, bytes(0x54 * 2))
        deck.put("usbb_link_status", int(hide == "stick"))
        deck.mem.write(page, bytes([hide != "page"]))
        deck.call("c350_usbb_link_readouts")
        assert not any(deck.mem.read(row1, 0x54 * 2)), hide


def test_a_failed_read_asks_three_times_before_giving_up(payload):
    """A failed read over a live link is retried twice, so one lost packet does not end the track."""
    mem = Memory()
    mem.add(payloadbuild.BASE, payload.blob)
    mem.add(0x0F000000, bytes(0x4000))
    mem.add(0x0F100000, bytes(0x400))                     # volume and read buffer
    mem.add(0xFFFC1C00, bytes(0x100))                     # USB registers
    _stub(mem, 0x0C0BAF62, "rts\n mov #0,r0\n")           # irq_save
    _stub(mem, 0x0C0BAF6C, "rts\n nop\n")                 # irq_restore
    req = payloadbuild.lookup(payload.symbols, "req")
    # delay_ms lets each transfer fail at once: PENDING -> DONE(-1), then IDLE for the next try.
    _stub(mem, 0x0C0C2AF0, """
        mov.l   1f,r1
        mov.l   @r1,r0
        mov     #1,r2
        cmp/eq  r2,r0
        bt      2f
        mov     #3,r2
        cmp/eq  r2,r0
        bf      3f
        mov     #0,r0
        rts
        mov.l   r0,@r1
2:      mov     #3,r0
        mov.l   r0,@r1
        mov     #-1,r0
        rts
        mov.l   r0,@(28,r1)
3:      rts
        nop
        .align 2
1:      .long   %#x
""" % req)

    def put(name, value):
        mem.write(payloadbuild.lookup(payload.symbols, name), value.to_bytes(4, "big"))

    def get(name):
        a = payloadbuild.lookup(payload.symbols, name)
        return int.from_bytes(mem.read(a, 4), "big")

    put("host_ready", 1)
    put("usbb_link_drive", 1)
    vol, buf = 0x0F100000, 0x0F100100
    assert tq._s32(tq._call(payload, mem, "usbb_link_driver", vol, 1, 0, buf, stack=(1,))) == -8
    assert get("usbb_link_errors") == 3
    assert get("usbb_link_posts") == 0


@pytest.mark.parametrize("menu, utility, root", [(1, 1, 1), (2, 1, 0), (4, 1, 0), (1, 2, 0)])
def test_back_leaves_the_drive_only_from_its_first_menu(payload, menu, utility, root):
    d = Deck(payload)
    d.mem.add(0x0C998C80, struct.pack(">HHHH", 0, 0, menu, 1))   # the browser's menu level
    d.mem.write(0x0C1CAF1A, bytes([utility]))                      # 1: UTILITY is closed
    d.mem.write(0x0CD48BE1, b"\x01")                               # browsing
    assert d.call("at_export_root") == root

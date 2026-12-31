#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Check the CDJ-350 USBdjLink shared-metadata wiring in the emulator.

Two CDJ-350 machines are booted from a temporary patched flash (built from the
stock image with this checkout's Experimental mods), connected to one
USBdjLink 0.4.1 bridge through its loopback USB-B relay, and both mount the
same export. The check then verifies:

- both decks mount the export and advertise shared metadata (share_metadata=2,
  shared_media enabled=1 in the loaded payload);
- deck A keeps exchanging metadata while it plays: after about a minute it has
  sent its played mark and History entry and the bridge has taken both, with no
  failed request;
- both decks then hold the shared played mark;
- the export has exactly one new History entry, for that one play.

The check can't tell whether poll_shared_media() waits for a busy request slot:
a deck that skips those polls passes too, it only polls less regularly.
tests/test_cdj350_shared_media.py covers that, and Tag List dedupe.
tests/test_cdj350_sync.py covers nudge -> Tempo Sync and the tempo range. The
CDJ-350 has no memory-cue edit keys.

Requires CDJ_EMULATOR, CDJ850_SH_ELF and a USBdjLink 0.4.1 bridge binary
(``cargo build`` in a v0.4.1 checkout). Nothing is written outside the work
directory; no firmware or patched update is left in the repository. Needs pyfatfs
(requirements-dev.txt).
"""
import argparse
import json
import os
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MODS = ROOT
EMU = Path(os.environ.get("CDJ_EMULATOR", "/Users/julius/Documents/cdj-850-emulator")).resolve()
sys.path[:0] = [str(MODS), str(MODS / "tests"), str(MODS / "mods"), str(MODS / "vendor"),
                str(MODS / "vendor" / "scripts" / "firmware"), str(EMU / "scripts" / "run")]
import cdj_panelsock  # noqa: E402
import emu  # noqa: E402
import patcher  # noqa: E402
import payloadbuild  # noqa: E402

STOCK = EMU / "extract" / "cdj350" / "flash_cdj350.bin"
STICK = Path(os.environ.get("CDJ350_STICK", ROOT.parent / "emulator-scripts" / "five-tracks.img"))
KEYS = dict(lock=(0x12, 1), play=(0x11, 2), cue=(0x11, 4), plus=(0x11, 0x80), minus=(0x11, 0x40),
            mt=(0x14, 4), usb=(0x16, 1), usbpc=(0x16, 5), push=(13, 1), back=(0x15, 2),
            menu=(0x13, 1), next=(0x13, 4), lin=(0x11, 8), lout=(0x11, 0x10), reloop=(0x11, 0x20),
            stop=(0x11, 1), range=(0x14, 8), sf=(0x13, 0x10), sb=(0x13, 8))
TICK, FRAME, STATE = 0x0CD2DCC0, 0x0C7E4D30, 0x0CD48D13
SCREEN, FONT = 0x0C9B89F4, 0x0C13EB3A
DRIVE = "FIVE"
PDB = "/PIONEER/rekordbox/export.pdb"
HISTORY_PLAYLISTS, HISTORY_ENTRIES = 11, 12
STATE_PLAYING = 3
EXCHANGE_MS = 80000      # the played mark is due after 60 s of playback


def free_udp_port():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def build_flash(stock, out, build):
    names = []
    import importlib.util
    for mod in patcher.BUILDS[build]["mods"]:
        spec = importlib.util.spec_from_file_location("chk_" + mod, MODS / "mods" / mod / "cdj350" / "patch.py")
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        names += list(module.MODS)
    subprocess.run([sys.executable, "mods/patch_main.py", "--flash", "--model", "cdj350",
                    str(stock), str(out), *names], cwd=MODS, check=True, stdout=subprocess.DEVNULL)
    return out


class Deck:
    def __init__(self, image, port, work, name):
        self.dir = tempfile.mkdtemp(prefix="chk350-" + name + "-", dir=work)
        self.sock = "chk350-" + Path(self.dir).name
        ours, theirs = socket.socketpair()
        env = dict(os.environ, CDJ_PANEL_KEYSOCK=self.sock, CDJ_ICOUNT_MAXLAG_MS="5",
                   CDJ_USBF_HOST=str(port))
        self.proc = subprocess.Popen(
            [emu.qemu_eb(), "-M", "cdj350", "-display", "none", "-monitor", "none", "-serial", "none",
             "-icount", "shift=3,align=on", "-drive", f"if=pflash,format=raw,file={image},snapshot=on",
             "-chardev", f"socket,id=qmp,fd={theirs.fileno()}", "-mon", "chardev=qmp,mode=control"],
            stdout=subprocess.DEVNULL, stderr=open(Path(self.dir) / "err", "wb"),
            pass_fds=(theirs.fileno(),), env=env)
        theirs.close()
        ours.settimeout(60)
        self.ours = ours
        self.qmp = ours.makefile("rwb", buffering=0)
        self.qmp.readline()
        self.q("qmp_capabilities")

    def q(self, command, **arguments):
        self.qmp.write(json.dumps({"execute": command, "arguments": arguments}).encode() + b"\n")
        while True:
            reply = json.loads(self.qmp.readline())
            if "error" in reply:
                raise RuntimeError((command, reply))
            if "return" in reply:
                return reply["return"]

    def mem(self, address, size):
        path = Path(self.dir) / "mem"
        self.q("pmemsave", val=address, size=size, filename=str(path))
        return path.read_bytes()

    def w(self, address):
        return int.from_bytes(self.mem(address, 4), "big")

    def rb(self, address):
        return self.mem(address, 1)[0]

    @property
    def t(self):
        return self.w(TICK)

    @property
    def state(self):
        return self.rb(STATE)

    def ms(self, n):
        start, limit = self.t, time.time() + 120 + n / 100
        while self.t - start < n:
            if time.time() > limit:
                raise TimeoutError("the deck's clock stands still")
            time.sleep(0.02)

    def _send(self, text):
        cdj_panelsock.sender().sendto(text.encode(), self.sock)

    def key(self, name, hold=120):
        offset, mask = KEYS[name]
        self._send(f"{offset}:{mask}:{hold}:or")
        self.ms(hold + 120)

    def turn(self, clicks):
        self._send(f"3:{clicks}:0:rot")
        self.ms(200)

    def rows(self):
        font = self.mem(FONT, 6 * 256)
        names = {font[i * 6:i * 6 + 6]: chr(i) if 32 <= i < 127 else " " for i in range(255, -1, -1)}
        cells = self.mem(SCREEN, 0x54 * 2)
        return ["".join(names.get(cells[r * 0x54 + i * 6:r * 0x54 + i * 6 + 6], "#") for i in range(13))
                for r in (0, 1)]

    def close(self):
        self.proc.kill()
        self.proc.wait()


def partition_offset(image):
    data = Path(image).read_bytes()[:512]
    if data[0] in (0xEB, 0xE9) and data[11:13] == b"\x00\x02":
        return 0
    for index in range(4):
        entry = data[446 + 16 * index:446 + 16 * (index + 1)]
        if entry[4]:
            return struct.unpack_from("<I", entry, 8)[0] * 512
    return 0


def export_pdb(image):
    from pyfatfs.PyFatFS import PyFatFS
    data = Path(image).read_bytes()
    part = Path(image).with_suffix(".part")
    part.write_bytes(data[partition_offset(image):])
    fs = PyFatFS(str(part), read_only=True)
    with fs.open(PDB, "rb") as f:
        return f.read()


def rows(pdb, table):
    size, count = struct.unpack_from("<II", pdb, 4)
    for index in range(count):
        kind, _, first, last = struct.unpack_from("<IIII", pdb, 0x1C + 16 * index)
        if kind == table:
            break
    else:
        raise AssertionError(f"no table {table}")
    result, page = [], first
    while True:
        base = page * size
        if not pdb[base + 0x1B] & 0x40:
            packed = int.from_bytes(pdb[base + 0x18:base + 0x1B], "little")
            for row in range(packed & 0x1FFF):
                group, slot = divmod(row, 16)
                end = base + size - group * 0x24
                present = struct.unpack_from("<H", pdb, end - 4)[0]
                if present >> slot & 1:
                    offset = struct.unpack_from("<H", pdb, end - 6 - 2 * slot)[0]
                    result.append(pdb[base + 0x28 + offset:base + 0x28 + offset + 64])
        if page == last:
            return result
        page = struct.unpack_from("<I", pdb, base + 0x0C)[0]


def history(image):
    pdb = export_pdb(image)
    playlists = {}
    for row in rows(pdb, HISTORY_PLAYLISTS):
        number = struct.unpack_from("<I", row)[0]
        length = (row[4] >> 1) - 1
        playlists[number] = row[5:5 + length].decode()
    entries = sorted((playlists[playlist], index, track)
                     for track, playlist, index in (struct.unpack_from("<III", row)
                                                    for row in rows(pdb, HISTORY_ENTRIES)))
    return entries


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--stock", type=Path, default=STOCK, help="stock CDJ-350 4 MiB flash image")
    parser.add_argument("--stick", type=Path, default=STICK, help="test stick image with tracks")
    parser.add_argument("--bridge", type=Path, default=Path("/tmp/usbdjlink-041/target/debug/cdj850-bridge"),
                        help="USBdjLink 0.4.1 cdj850-bridge")
    parser.add_argument("--build", default="experimental")
    parser.add_argument("--work-dir", type=Path)
    parser.add_argument("--keep", action="store_true", help="keep the work directory")
    args = parser.parse_args()
    for p, what in ((args.stock, "stock flash"), (args.stick, "stick image"), (args.bridge, "bridge")):
        if not p.is_file():
            sys.exit(f"{what} not found: {p}")
    work = (args.work_dir or Path(tempfile.mkdtemp(prefix="chk350-"))).resolve()
    work.mkdir(parents=True, exist_ok=True)
    flash = build_flash(args.stock, work / "flash.bin", args.build)
    stick = work / "stick.img"
    shutil.copyfile(args.stick, stick)
    before = history(stick)
    payload = payloadbuild.build(patcher.BUILDS[args.build]["mods"], "cdj350")
    sym = {n: payloadbuild.lookup(payload.symbols, n)
           for n in ("enabled", "share_metadata", "usbb_link_status", "usbb_link_errors",
                     "head", "tail", "played_cursor")}
    assert all(v is not None for v in sym.values()), sym
    p1, p2 = free_udp_port(), free_udp_port()
    log_path = work / "bridge.log"
    with log_path.open("w") as log:
        bridge = subprocess.Popen([str(args.bridge), "link", "--port", str(p1), "--port", str(p2),
                                   "--drive", f"{DRIVE}={stick}"], stdout=log, stderr=subprocess.STDOUT)
        a = b = None
        ok = False
        try:
            a, b = Deck(flash, p1, work, "a"), Deck(flash, p2, work, "b")
            for d, name in ((a, "A"), (b, "B")):
                d.ms(9000 - d.t)
                d.key("usbpc", 1500)
                d.ms(2500)
                assert any(DRIVE in r for r in d.rows()), d.rows()
                print(f"PASS {name} links and lists the bridge drive", flush=True)
            for d, name in ((a, "A"), (b, "B")):
                d.key("push", 200)
                d.ms(2500)
                assert d.w(sym["usbb_link_status"]) == 0, name
                d.ms(6000)
                assert d.w(sym["enabled"]) == 1 and d.rb(sym["share_metadata"]) == 2, \
                    (name, d.w(sym["enabled"]), d.rb(sym["share_metadata"]))
                print(f"PASS {name} mounted and enabled shared metadata", flush=True)
            a.turn(2)
            a.key("push", 200)
            a.ms(1500)
            a.key("push", 200)
            a.ms(4000)
            assert a.state == STATE_PLAYING, (a.rows(), a.state)
            print(f"PASS A loaded and plays: {a.rows()}", flush=True)
            errors, start = a.w(sym["usbb_link_errors"]), a.t
            while a.t - start < EXCHANGE_MS:
                a.ms(1000)
                if a.w(sym["tail"]) >= 2 and all(d.w(sym["played_cursor"]) for d in (a, b)):
                    break
            assert a.state == STATE_PLAYING, (a.rows(), a.state)
            sent, taken = a.w(sym["head"]), a.w(sym["tail"])
            assert sent == taken == 2, f"deck A sent {sent} of 2 edits, the bridge took {taken}"
            assert a.w(sym["usbb_link_errors"]) == errors, "requests failed during playback"
            print("PASS the bridge took A's played mark and History entry during playback", flush=True)
            marks = [d.w(sym["played_cursor"]) for d in (a, b)]
            assert marks == [1, 1], f"played marks on A and B: {marks}"
            print("PASS both decks hold the shared played mark", flush=True)
            added = [entry for entry in history(stick) if entry not in before]
            assert len(added) == 1, f"new History entries: {added}"
            print(f"PASS one History entry for one play: {added[0]}", flush=True)
            ok = True
        finally:
            for d in (a, b):
                if d:
                    d.close()
            bridge.terminate()
            try:
                bridge.wait(timeout=5)
            except subprocess.TimeoutExpired:
                bridge.kill()
                bridge.wait()
    if not args.keep and not args.work_dir:
        shutil.rmtree(work, ignore_errors=True)
    print("OK" if ok else "FAIL", flush=True)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())

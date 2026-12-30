# waveform on the CDJ-350 (MAIN 1.14)

A bar waveform scrolls through row 2 of the track view, under the title. The CDJ-350 has no waveform strip; its two text rows are 13 cells of 5×7 dots, which makes row 2 a 65×7 dot picture.

Emulator tested only; not yet tried on a real CDJ-350.

## Controls

Turn the INFO rotary clockwise past the phase meter: **close** (2.6 s across the row, 3 frames per column) → **mid** (5.2 s) → **medium** (10.4 s). Counterclockwise goes back to the phase meter. The view stays when the next track is loaded; power-on starts without it. There is no UTILITY item.

On the USB link (USBdjLink) one more view comes between the phase meter and close: **stacked**. It compares this deck with the other one, over 2.6 s:

- The bottom row is this deck, with its peaks up, as in the other views. The top row is the other deck, turned over, with its peaks down. The peaks meet in the middle, and the title makes room.
- The playhead is one line through both rows. Both rows show the same stretch of time at the speeds the decks play at, so beats that play together stand above each other.
- The other deck is the sync master, or else a deck that plays. Its waveform appears a few seconds after its track is loaded. Until then, and for a track without rekordbox's detailed waveform, its beats hang from the top instead, the first of the bar longer.


- The playhead is a line over the whole height at one third of the row (column 22, zero-based). The columns beside it stay dark.
- Bars stand on the bottom row, 1 to 7 dots. One dot is silence or very quiet audio, 7 dots the loudest parts; near the top a dot is about 3 dB. A quiet track is raised by at most about 7.5 dB.
- A column without dots is not buffered: before the start, after the end, or not decoded yet.
- Tracks analysed in rekordbox are drawn from the detailed waveform (PWV3) in `ANLZ0000.EXT`, fitted to the track so that its peaks stand out. Quiet parts have 1 or 2 dots. It is read in small pieces after the track is loaded; until then, and for tracks without it, the buffered audio is drawn.
- Without the analysis it works for any source that plays through the PCM ring (USB and CD). It shows nothing further ahead than the deck has decoded, and no cue points, loops or beat marks.

## How it works

- **Drawing**: MAIN renders its text itself, from the font at `0x0C13EB3A` into cell buffers for row 1 (`0x0C9B89F4`) and row 2 (`0x0C9B8A48`), and sends the panel only dots (layout in the emulator's `docs/cdj350.md`, "MAIN to panel"). `waveform_meter` (pool `0x0C05FCB4`, gated for service mode) stands in for the stock phase meter `0x0C0675CC`, under the same conditions, once per display pass (20 ms).
- **Analysis** (`wave_ext.c`): `waveform_tick` finds the loaded track's record, opens its `.EXT` file and reads a chunk at a time, only while enough audio is buffered.
- **The other deck** (`usbb_link`, `peer_wave.c`): each deck uploads its fitted analysis to USBdjLink and fetches the other's into `0x0DF50000`, 4 KB at a time from the poll task. The place in the track goes over EP0 about every 64 ms and moves on with the speed in between. Reports that jitter by up to 1.5 frames leave the picture still.
- **Levels** without it: from the 2400-sector (32 s) PCM ring, measured and scaled as on the CDJ-850, cached by the (track, frame) label of each slot. Only slots between the oldest kept sector and the write index are read; the decoder moves that index after the audio is in.
- **Cost**: at most 100 sectors are measured per pass, so opening the medium view fills in over about 0.2 s. On the test interpreter a pass takes about 0.2 M instructions while it fills, 50 to 100 k when the waveform moves a column, and 13 k otherwise.
- **Rotary**: `c350_info_scroll` (pool `0x0C0C9048`, `payload/common/c350_info.c`) is shared with `info_order`, whose rating page stays before the phase meter.

```sh
.venv/bin/python mods/patch_update.py --model cdj350 C350MAIN.UPD C350MAIN_MOD.UPD waveform
```

Tests: `tests/test_cdj350_waveform.py`, `tests/test_cdj350_stacked.py`.

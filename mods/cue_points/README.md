# cue_points (CDJ-350 MAIN 1.14): rekordbox cues on the rotary selector

> Only run in the emulator so far.

For USB tracks analysed in rekordbox:

- Hold **BPM LOCK** and turn the rotary selector. The first click opens the list on both text rows, each further click moves one cue: `A 1/5  READY` over `0:15 HOT CUE`, or the cue's comment. The browser doesn't see these turns.
- Push the selector while holding to play from the cue shown. With **QUANTIZE** on, a playing track jumps on its next beat; without a grid or with **QUANTIZE** off it jumps at once. From pause or the CUE point the deck starts to play there.
- Let go of **BPM LOCK** to close the list. A plain tap of **BPM LOCK** works as before.

The list holds up to 8 cues: hot cues A to H first, then memory cues by time. The stock player never reads rekordbox's cues itself, so the mod reads them from the track's `ANLZ0000.EXT` and `ANLZ0000.DAT`. The deck can't change them.

| Shown | Meaning |
| --- | --- |
| `READY` | a push plays it at once, or on the next beat |
| `LOAD` | its audio is being read; a push waits for it while the music plays on |
| `BEAT` | waits for the beat |
| `PLAY` | the jump is done |
| `LOOP` | leave the loop first |
| `END` | too close to the end of the track |

A cue whose audio is not in the buffer is decoded beside it, into one of two slots of 1.92 s, while the music plays on. The jump copies the slot into the buffer and moves the read pointer. How that works is described at the top of [`payload/cue_points.c`](cdj350/payload/cue_points.c). Positions are rounded to blocks of 1.9 ms; what a jump rounds away goes into the next one, so jumps in a row stay on the beat. In the emulator's sound (WAV, 96 kHz FLAC and VBR MP3) three jumps in a row were at most 1.1 ms off.

By [irvingjrrr-debug](https://github.com/irvingjrrr-debug/cdjs-350-mod) (GPL-2.0-or-later). Changed here: the list is drawn where our builds pack the panel's rows, the slots sit below the other deck's waveform, and the rounding above is new.

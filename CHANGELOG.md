# Changelog

Each release publishes two CDJ-350 firmware builds from the browser patcher:
- **Standard** — mods tested on a real CDJ-350 (for playing out).
- **Experimental** — everything in Standard plus newer ports that have only been tested in the emulator (or, where noted, fixed on a real CDJ-850).

## Standard 1.39 / Experimental 1.42 — not released

Nothing new here has run on a real CDJ-350 yet, only in the emulator.

### Standard 1.39 & Experimental 1.42
- **Played marks after 60 seconds (`browse`)**: the CDJ-350's played marker now appears after 60 seconds of playback instead of 20, matching the CDJ-850. This applies to both builds because `browse` is in Standard.

### Experimental 1.42
- **USBdjLink shared metadata (`usbb_link`)**: linked decks share played marks and History. A mark from another deck shows up in a list that is already open. Ejecting the drive first sends the plays that still wait. A deck that mounts the bridge's History no longer creates a second HISTORY playlist, and each play is reported to the bridge. The CDJ-350 has no memory-cue keys and its stock firmware has no cue-edit call sites, so cue edits are not hooked here; the bridge still serves the shared cue files. Needs USBdjLink 0.4.1 and this build on both decks. Emulator tested only.
- **Nudge and tempo-range sync (`usbb_link`)**: hello advertises capability bit 64 and the deck accepts the 28-byte beat-control packet. A master jog rim nudge drops Beat Sync followers to Tempo Sync. Turning sync on selects the smallest tempo range that reaches the master (6 / 10 / 16 / WIDE) and only grows it while following. The stock TEMPO range leaf's scale word (`0x0CD4853C`) is updated with the range and WIDE flag. Emulator tested only.

## Experimental 1.41 — not released

Standard stays at 1.26. This has only run in the emulator, not on a real CDJ-350. The numbers from 1.28 to 1.40 were used for test builds.

### Experimental 1.41
- **`BACK` on the USB link (`usbb_link`)**: `BACK` in any list disconnected the computer's drive and stopped the track that was playing. It now goes up one menu, and only leaves the drive from its first menu.
- **Picking a drive again (`usbb_link`)**: after you left a drive, picking one from the list showed `NO DISC`. It now opens.

## Standard 1.37 / Experimental 1.38 — not released

Nothing new here has run on a real CDJ-350 yet, only in the emulator. The numbers from 1.28 to 1.36 were used for test builds.

### Experimental 1.38
- **BPM and key in track lists (`track_list` + `browse`)**: a USB track list sorted by BPM or key shows that value before each title. Played tracks get a filled star instead of `*`, and sorting by key now follows the Camelot wheel. Based on [irvingjrrr-debug's CDJ-350 mods](https://github.com/irvingjrrr-debug/cdjs-350-mod).
- **Key matches (`track_list` + `usbb_link`)**: with two decks on USBdjLink, `=` marks the tracks whose key mixes with the track on the master deck, going by the Camelot wheel. For 8A that's 8A, 7A, 9A and 8B. The marks go by the key you hear: with `MASTER TEMPO` off, the shift from the tempo counts. It needs USBdjLink 0.4.1 and this build on both decks.
- **Cue points on the knob (`cue_points`)**: hold `BPM LOCK` and turn the rotary selector to see the track's rekordbox cues, up to 8 with hot cues first, and push it to play from the one shown. With `QUANTIZE` on, a playing track jumps on the next beat, without a gap. Letting go of `BPM LOCK` closes the list, and a tap of it works as before. By [irvingjrrr-debug](https://github.com/irvingjrrr-debug/cdjs-350-mod), adapted to our builds.

### Standard 1.37
- No change you can see. The number is new because `browse` and shared code contain hooks for the above, switched off.

## Standard 1.26 / Experimental 1.27 — 2026-12-31

Bug fixes, plus the mods that have now run on a real CDJ-350. The bug fixes have only run in the emulator so far. All of them go back to [irvingjrrr-debug's CDJ-350 mods](https://github.com/irvingjrrr-debug/cdjs-350-mod), who found the bugs and fixed them first.

### Standard 1.26 & Experimental 1.27
- **Now in the Standard build**: scrolling waveform (`waveform`), loop resize (`loop_resize`) and improved playback performance (`wav_swap_half`, `wav_one_pass`, `cached_decode_buf`, `pcm_zero_copy`), tested on a real CDJ-350.
- **Wrong song after `SORT` (`browse`)**: after you changed `SORT`, the deck could play the track that was in that row before. It now plays the one you pick.
- **First track after switching on (`browse`)**: with `SORT` saved as BPM or KEY, loading the first track now keeps it in the deck's list of known tracks.
- **Loops set by hand (`quant_loops`)**: with quantize on, a loop set with `LOOP IN` and `LOOP OUT` could be up to 46 ms off the beat from its first pass. It now stays on the beat.
- **Loop resize (`loop_resize` + `quant_loops`)**: halving and doubling a loop no longer adds up small errors.
- **Played marker (`browse`)**: counting the played time takes the processor an eighth of the work.

### Experimental 1.27
- **WIDE tempo (`tempo_wide`)**: beyond about 41 % in either direction the deck played at a wrong speed, at -57 % for example 24 % too fast. The speed now follows the fader.
- **Beat Jump and Loop Move (`beat_jump`)**: jumps in a row no longer add up small errors, and moving a loop no longer pulls it off the beat by about 6 ms.
- **USB link reads (`usbb_link`)**: a failed read is tried up to two more times before the deck gives up on the track, so one lost packet does not stop playback. The USB link features need USBdjLink 0.4.1 or newer, and both decks need this build.
- **Auto standby mod removed**: stock firmware already has `AUTO STANDBY`.
- **Also included from earlier experimental builds**: exFAT sticks (with the freeze fix and >64 KB clusters), 88.2 and 96 kHz files, the USBdjLink core and sync, WIDE tempo, Beat Jump, no leftover loops and the version display.

## Standard 1.24 / Experimental 1.25 — 2026-12-30

Nothing new here has run on a real CDJ-350 yet, only in the emulator.

### Experimental 1.25
- **Waveform (`waveform`)**: tracks analysed in rekordbox are drawn from its detailed waveform, so the peaks stand out and quiet parts don't look like silence. Other tracks are drawn from the buffered audio as before. The playhead is now one line over the whole height.
- **88.2 and 96 kHz FLAC (`flac` + `hires`)**, and read-ahead for WAV and AIFF at these rates.
- **USB link (`usbb_link`)**: it couldn't connect in earlier builds. The drive list, mounting and leaving the link are rewritten after the CDJ-850's. Hold `USB STOP` for 1.5 seconds to eject a computer drive (the bridge has to support it, so Linux for now). It also needs USBdjLink 0.3.0 or newer.
- **Tempo and Beat Sync over USBdjLink (`usbb_link`)**: `BPM LOCK` + `TEMPO RANGE` turns sync on and off, `BPM LOCK` + `MASTER TEMPO` claims the master role, Play starts on the beat, and the phase meter shows both decks' beats. All of this is only active on the USB link. `BPM LOCK` alone works as before, except while sync is on, when it does nothing.
- **Stacked waveforms (`waveform` + `usbb_link`)**: a second kind of phase meter for two decks on USBdjLink. The other deck's waveform is on the top row with its peaks down, this deck's on the bottom row with its peaks up, and beats that play together stand above each other. Turn the INFO rotary one click past the phase meter. It needs USBdjLink 0.3.0 or newer. Emulator tested only.
- **Quick quantize (`quant_loops` + `beat_jump`)**: `BPM LOCK` + `LOOP IN` turns quantize off and on again without `UTILITY`. Not saved.
- **WAV decoding in one pass (`wav_one_pass`)**: less work for the processor, same audio.
- **No leftover loops (`loop_load_reset`)**: `RELOOP` no longer starts the previous track's loop after you load a track from the list.
- **Standby with a paused track (`auto_standby`)**: the deck also goes to standby when a USB track has been paused or cued for the time set in `AUTO STANDBY`.
- Not ported: the CDJ-850's faster start from memory cues. The CDJ-350 has no memory cues, and the emulator never reached that code.

### Standard 1.24 & Experimental 1.25
- **Sort (`browse`)**: changing `SORT` did nothing in a track list you had left and opened again. It now re-sorts that list too.

### Patcher page
- Shorter build cards, a printable button cheat sheet for the chosen build, and feature tables without the how-to column.

## Standard 1.22 / Experimental 1.23 — 2026-12-30

### Repository & build
- CDJ-350 mods now live directly in `cdj-350-mods` (`mods/`) instead of being synced from `cdj-850-mods` (#13). `vendor/` keeps only the emulator's shared tools.
- Added automated Python tests (`tests.yml`) alongside the self-contained GitHub Pages SH-2A build (`pages.yml`).

### Experimental 1.23
- **Scrolling waveform (`waveform`, emulator tested only)**: adds a 65×7 dot-bar waveform in row 2 of the track view, under the title. Turn the INFO rotary clockwise past the phase meter to cycle **close** (2.6 s) → **mid** (5.2 s) → **medium** (10.4 s) and back. Draws from the 2400-sector PCM ring and shares the display pass through a service-mode-gated redirect (`0x0C05FCB4`).
- **exFAT freeze fix & >64 KB clusters (`exfat`, emulator tested on CDJ-350; freeze fix tested on a real CDJ-850)**:
  - Fixed the operand-cache coherency hang that froze decks when inserting an exFAT stick: `exfat_lock` is now tested and cleared strictly through the cache with interrupts masked instead of via an uncached `tas.b` alias sharing a cache line with `dir_raw`.
  - Capped the fake FAT16 cluster size reported to the stock mount at 64 KB (`EXF_STOCK_SPC_MAX`), allowing exFAT drives with 128 KB or 256 KB clusters (common above 32 GB) to mount instead of showing `NO USB`.
  - Added `tests/test_cdj350_exfat_cache.py` (runs the compiled payload behind an SH7263 write-back operand cache model when the toolchain and emulator are available).
  - Removed the "don't use yet" freeze warning; exFAT remains marked emulator-tested only on CDJ-350.

### Standard 1.22 & Experimental 1.23
- **Shared INFO rotary helper (`info_order`)**: `info_order_scroll` now routes through `mods/payload/common/c350_info.c` (`c350_info_scroll`, pool `0x0C0C9048`) so `info_order`'s rating sub-page and `waveform`'s views share the rotary cleanly.
- **Shared FLAC decoder updates (`flac`)**: ported the updated `decoder.c`, `decoder.h`, `firmware.c`, `flac_stock.h`, and fixtures from `cdj-850-mods`. **88.2 kHz and 96 kHz FLAC and WAV/AIFF read-ahead remain disabled on CDJ-350** (`FLAC_HIGH_RATES 0`, `FLAC_WAV_READ_AHEAD 0` in `mods/flac/cdj350/payload/include/flac_stock.h`), because CDJ-350 `hires` has not been hardware-tested and does not expose `hires_active()`. Supported CDJ-350 FLAC playback remains stereo 16- or 24-bit at 44.1 or 48 kHz.

### Hardware vs. emulator status
- **Hardware tested on CDJ-350**: `flac` (44.1 / 48 kHz), `quant_loops`, `info_order` (original rotary behavior before the `c350_info` refactor), `browse`, `bpm999`.
- **Emulator tested only on CDJ-350**: `waveform`, `exfat` (freeze fix verified on a real CDJ-850; >64 KB clusters emulator only), `usbb_link`, `tempo_wide`, `loop_resize`, `beat_jump`, `hires`, `wav_swap_half`, `cached_decode_buf`, `pcm_zero_copy`, `version_display`.

## Standard 1.20 / Experimental 1.21 — 2026-12-29

- Redesigned the browser patcher in the CDJ-850 four-step style with the CDJ-350 blue accent and a combined CDJ-350 + CDJ-850 patch counter (#12).
- Fixed Beat Jump and loop resize display messages (`BJUMP ±n`, `LOOP n`) so they draw into the row 1 cell buffer right before panel packing (`0x0C0654F4`, gated for service mode) instead of being wiped before reaching the panel (#12). Added `tests/test_cdj350_messages.py`.
- Fixed build versions at `1.20` (Standard) and `1.21` (Experimental).

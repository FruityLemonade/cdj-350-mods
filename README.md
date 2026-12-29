# CDJ-350 Mods

A web page that adds features to the firmware of your Pioneer CDJ-350, such as FLAC playback and quantized loops. It is for CDJ-350 owners: you load Pioneer's original firmware file, tick the mods you want, and download an update to install on your deck.

[Open the firmware patcher](https://fruitylemonade.github.io/cdj-350-mods/)

<p align="center">
  <a href="docs/img/decks/cdj350-face.png"><img src="docs/img/decks/cdj350-face.png" alt="CDJ-350 virtual deck with the display and illuminated controls" width="300"></a>
  <a href="docs/img/decks/cdj350.png"><img src="docs/img/decks/cdj350.png" alt="CDJ-350 display during track playback" width="440"></a>
</p>

CDJ-350 during USB playback in the [emulator](https://github.com/FruityLemonade/cdj-850-emulator).

## Quick start: build an update in the browser

1. Get the CDJ-350 v1.14 update from [AlphaTheta's firmware downloads](https://pioneer-support.zendesk.com/hc/en-us/articles/11949537649305-Firmware) and extract `C350MAIN.UPD`.
2. Choose the original file in the patcher. It checks the official SHA-256 and works on your local copy in the browser.
3. Choose **Standard build** (hardware-tested), **Experimental build** (adds the newer ports below, statically validated and awaiting hardware testing), or **Stock v1.14 repack**. Standard and Experimental require an output version that differs from `1.14` (default `1.15`). For a byte-for-byte stock copy, choose **Stock v1.14 repack** and enter `1.14`.
4. Select **Patch firmware** or **Repack firmware**, then download `C350MAIN.UPD`.

Keep the original update and use the [official CDJ-350 update guide](https://downloads.support.alphatheta.com/firmwares/dj-players/CDJ-350/CDJ-350_update_guide_en.pdf) for the deck's update procedure.

## Available builds

### Standard build (hardware tested)

All of these have been tested on a real CDJ-350:

- **USB FLAC playback**: stereo 16- or 24-bit FLAC at 44.1 or 48 kHz.
- **Quantized loops**: snap loop points (and CUE while paused) to the rekordbox grid and wrap on audio blocks to prevent drift (including grids whose tempo changes inside the loop). In `UTILITY`, use `QUANTIZE` to switch the mod on or off and `Q SIZE` to select 1, 1/2 or 1/4 beat. The settings are saved.
- **INFO track details**: the INFO rotary shows `Title - Artist`, the actual BPM with two decimals and the Camelot key (such as `128.23 8A`), and `RATING ****` for rekordbox USB tracks.
- **Played markers and track sort**: tracks played for over 20 seconds get a `*` in the USB browser, and `TRACK` lists by BPM or key (`UTILITY` > `SORT`: DEFAULT / BPM / KEY, saved).
- **BPM up to 999**: beat grids above 180 BPM keep their real tempo instead of `180.0`, and the `BPM LOCK` master BPM goes up to 999.

### Experimental build (statically validated, not yet hardware tested)

Includes everything in **Standard build** plus:

- **exFAT USB sticks**: mount, browse, rekordbox database, playback, and saving settings on exFAT drives (service-mode firmware updates still require FAT32).
- **[USBdjLink](https://github.com/FruityLemonade/USBdjLink) (core)**: hold `USB` + `PC` to mount a computer's rekordbox export over the rear USB-B port with a 2-row FL drive list (core link only; no dot-matrix phase meter or `BEAT SELECT` sync combos).
- **WIDE tempo on USB**: `TEMPO` cycles `±6%` → `±10%` → `±16%` → `WIDE` (`±100%`) on USB tracks using the CD step table and overflow-safe pitch multiplier.
- **Loop resize**: while a USB loop plays, `LOOP DIVIDE -` / `+` halves or doubles the active loop (rekordbox grid aware, `1/16` beat up to `32` beats, or frame halving/doubling off grid) without resetting to Loop-In when the playhead is before the new out.
- **Beat Jump & Loop Move**: hold `BPM LOCK` + `SEARCH +` / `-` to jump forward/back by `N` beats on the rekordbox grid (or move an active loop), keeping position inside the beat. Hold `BPM LOCK` + `LOOP DIVIDE +` / `-` (or use `UTILITY` > `JUMP SIZE`) to pick `1 / 2 / 4 / 8 / 16 / 32` beats. A plain `BPM LOCK` tap still toggles BPM Lock.
- **Scrolling waveform**: turn the INFO rotary clockwise past the phase meter to replace the second text row with a bar waveform of the playing track, title above it. Further clicks zoom out: 2.6 s, 5.2 s, then 10.4 s across the row. The dark column at one third is the playhead. Works for USB and CD.
- **96 / 88.2 kHz WAV/AIFF playback**: halfband decimation by 2 before the stock path to 44.1 kHz, plus browser tag reading for rates from 48 kHz up.
- **Version display**: `UTILITY` > `Ver` shows `V<custom> (1.14)`.
- **USB audio decode optimizations**:
  - **`wav_swap_half`**: halves the USB WAV byte-swap loop to the decoded halfwords only.
  - **`cached_decode_buf`**: uses the cached alias of the USB decode buffer (`0x0DFE0000`) instead of uncached SDRAM (`0x2DFE0000`).
  - **`pcm_zero_copy`**: skips the staging buffer copy at 44.1 kHz.

### Stock v1.14 repack

No modifications. Repacks the official `C350MAIN.UPD` with your chosen version label (e.g. for rollback).

To reach the new `UTILITY` items, hold `DISPLAY/UTILITY` and turn past `Ver`.

## Related projects

All four live under [github.com/FruityLemonade](https://github.com/FruityLemonade).

| Project | What it is |
|---|---|
| [cdj-850-mods](https://github.com/FruityLemonade/cdj-850-mods) | Mod sources for the CDJ-850 and CDJ-350, plus the [CDJ-850 browser patcher](https://fruitylemonade.github.io/cdj-850-mods/). |
| [cdj-350-mods](https://github.com/FruityLemonade/cdj-350-mods) | This project: the CDJ-350 browser patcher. Mods are synced from cdj-850-mods. |
| [cdj-850-emulator](https://github.com/FruityLemonade/cdj-850-emulator) | QEMU-based emulator of the CDJ-850, CDJ-350 and CDJ-400. It contains no mods and finds them via `CDJ_MODS` or `../cdj-850-mods`. |
| [USBdjLink](https://github.com/FruityLemonade/USBdjLink) | A Rust app (`cdj850-bridge`) for macOS, Linux and Windows. With the `usbb_link` firmware mod, a CDJ-850 (or a CDJ-350 on the experimental build) connected by its rear USB-B port can browse and play rekordbox exports served by the computer. Experimental. |

## Development

### Build the site locally

Build the SH-2A toolchain with `tools/sh_elf_toolchain.sh` from
[CDJ-850 Mods](https://github.com/FruityLemonade/cdj-850-mods). Point the
website build at its `sh-elf-` prefix.

```sh
CDJ850_SH_ELF=/path/to/tools/sh-elf/bin/sh-elf- python3 build.py
python3 -m http.server --directory dist
```

The build packages the two compiled mod payloads (Standard and Experimental) and the patch and validation tools. No firmware file is needed to build the site. The browser worker
loads Pyodide for the patch engine. The stock repacker runs directly in JavaScript.

The mod source for both decks lives in
[CDJ-850 Mods](https://github.com/FruityLemonade/cdj-850-mods).
`python3 sync_vendor.py path/to/cdj-850-mods` copies its `mods/` and its
vendored emulator tools into `vendor/`. GitHub Actions runs that sync for every
build and checks every hour, publishing the static site to GitHub Pages when
the synced files change. It does not commit them; refresh the committed
`vendor/` with a pull request.
[`vendor/UPSTREAM`](vendor/UPSTREAM) records the cdj-850-mods commit used. The [CDJ-350 firmware notes](https://github.com/FruityLemonade/cdj-850-emulator/blob/main/docs/cdj350.md) cover the mod behavior and test status.

Derived from [CDJ-850 Mods](https://github.com/FruityLemonade/cdj-850-mods). Licensed under GPL-2.0-or-later.

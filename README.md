# CDJ-350 Mods

A web page that adds features to the firmware of your Pioneer CDJ-350, such as FLAC playback and quantized loops. It is for CDJ-350 owners: you load Pioneer's original firmware file, choose a build, and download an update to install on your deck.

[Open the firmware patcher](https://fruitylemonade.github.io/cdj-350-mods/)

<p align="center">
  <a href="docs/img/decks/cdj350-face.png"><img src="docs/img/decks/cdj350-face.png" alt="CDJ-350 virtual deck with the display and illuminated controls" width="300"></a>
  <a href="docs/img/decks/cdj350.png"><img src="docs/img/decks/cdj350.png" alt="CDJ-350 display during track playback" width="440"></a>
</p>

CDJ-350 during USB playback in the [emulator](https://github.com/FruityLemonade/cdj-850-emulator).

## Quick start: build an update in the browser

1. Get the CDJ-350 v1.14 update from [AlphaTheta's firmware downloads](https://pioneer-support.zendesk.com/hc/en-us/articles/11949537649305-Firmware) and extract `C350MAIN.UPD`.
2. Choose the **Standard build** (tested on a real deck) or the **Experimental build** (adds the newer ports below, which have only run in the emulator).
3. Add the original file. The patcher checks the official SHA-256 and works on your copy in the browser.
4. Patch it, download the new `C350MAIN.UPD` and install it. The page shows how, and gives you a cheat sheet with the buttons.

The update carries the number of its build, now `1.42` for Standard and `1.43` for Experimental (see [CHANGELOG.md](CHANGELOG.md)). The deck skips an update with the number it already runs.

Keep the original update and use the [official CDJ-350 update guide](https://downloads.support.alphatheta.com/firmwares/dj-players/CDJ-350/CDJ-350_update_guide_en.pdf) for the deck's update procedure.

## Available builds

### Standard build (hardware tested)

All of these have been tested on a real CDJ-350 (note: since 1.22 the Standard build routes `info_order`'s rotary through the shared `c350_info` helper and uses the updated shared FLAC code, 1.24 fixes `SORT` in a reopened list, and 1.26 adds the scrolling waveform, loop resize and improved playback mods, tested on a real CDJ-350, plus fixes for the wrong song after `SORT`, the first track loaded after switching on with `SORT` on BPM or KEY, and hand-set loops that slipped off the beat; these fixes have only run in the emulator and unit tests; so has the change in 1.42 that marks a track as played after 60 seconds instead of 20):

- **USB FLAC playback**: stereo 16- or 24-bit FLAC at 44.1 or 48 kHz (the Experimental build adds 88.2 and 96 kHz).
- **Quantized loops**: snap loop points (and CUE while paused) to the rekordbox grid and wrap on audio blocks to prevent drift (including grids whose tempo changes inside the loop). In `UTILITY`, use `QUANTIZE` to switch the mod on or off and `Q SIZE` to select 1, 1/2 or 1/4 beat. The settings are saved.
- **Scrolling waveform**: a 65×7 dot-bar waveform scrolls across row 2 under the track title, drawn from rekordbox's detailed waveform when the track has one and from the buffered audio otherwise. A line over the whole height is the playhead. Turn the INFO rotary clockwise past the phase meter to cycle **close** (2.6 s) → **mid** (5.2 s) → **medium** (10.4 s) and back.
- **Loop resize**: while a USB loop plays, `LOOP DIVIDE -` / `+` halves or doubles the active loop (rekordbox grid aware, `1/16` beat up to `32` beats, or frame halving/doubling off grid) without resetting to Loop-In when the playhead is before the new out. The new length, such as `LOOP 8`, takes the place of the title for 1.5 seconds.
- **INFO track details**: the INFO rotary shows `Title - Artist`, the actual BPM with two decimals and the Camelot key (such as `128.23 8A`), and `RATING ****` for rekordbox USB tracks.
- **Played markers and track sort**: tracks played for over 60 seconds get a `*` in the USB browser, and `TRACK` lists by BPM or key (`UTILITY` > `SORT`: DEFAULT / BPM / KEY, saved).
- **BPM up to 999**: beat grids above 180 BPM keep their real tempo instead of `180.0`, and the `BPM LOCK` master BPM goes up to 999.
- **Improved playback performance**: USB playback leaves the processor less to do, with the same sound:
  - **`wav_swap_half`**: halves the USB WAV byte-swap loop to the decoded halfwords only.
  - **`wav_one_pass`**: decodes WAV in one pass instead of copying and then byte-swapping.
  - **`cached_decode_buf`**: uses the cached alias of the USB decode buffer (`0x0DFE0000`) instead of uncached SDRAM (`0x2DFE0000`).
  - **`pcm_zero_copy`**: skips the staging buffer copy at 44.1 kHz.

### Experimental build (emulator tested only)

Includes everything in **Standard build** plus mods that have not yet been tested on a real CDJ-350:

- **BPM and key in track lists**: with `SORT` on BPM or KEY, USB track lists show that value before each title (`128 Title`, `8A Title`). With two decks on USBdjLink, `=` marks the tracks whose key mixes with the master deck's on the Camelot wheel (needs USBdjLink 0.4.1). Played tracks get a filled star instead of `*`, and KEY sorts around the Camelot wheel. The marks go by the key you hear, so with Master Tempo off the tempo counts.
- **Cue points on the knob**: hold `BPM LOCK` and turn the rotary selector to choose one of the track's rekordbox cues (up to 8, hot cues first), then push it to play from there. With `QUANTIZE` on, a playing track jumps on the next beat. See the [mod README](mods/cue_points/README.md).
- **exFAT USB sticks**: mount, browse, rekordbox database, playback, and saving settings on exFAT drives, including sticks with clusters over 64 KB (service-mode firmware updates still require FAT32). Includes the operand-cache freeze fix verified on a real CDJ-850; neither the fix nor >64 KB clusters have been tested on a real CDJ-350 yet.
- **[USBdjLink](https://github.com/FruityLemonade/USBdjLink) (core)**: hold `USB` + `PC` to mount a computer's rekordbox export over the rear USB-B port with a 2-row FL drive list. `USB` + `PC` again, or holding `USB`, leaves the link. Hold `USB STOP` for 1.5 seconds to eject the drive (Linux bridge only). Needs USBdjLink 0.4.1 or newer.
- **Tempo and Beat Sync**: with two decks on USBdjLink, `BPM LOCK` + `TEMPO RANGE` turns sync on and off, `BPM LOCK` + `MASTER TEMPO` makes the deck the sync master (its `PC` lamp lights), and the phase meter page shows both decks' beats. `LOCK` is lit in Beat Sync and flashes in Tempo Sync. `BPM LOCK` alone is stock, except while sync is on, when it does nothing. Both decks need this build.
- **Shared played marks and History**: decks on USBdjLink share their played marks (after 60 seconds) and one History playlist. Turning sync on picks the smallest tempo range that reaches the master's tempo and widens it when needed, and nudging the jog on the master deck switches its followers to Tempo Sync. The CDJ-350 has no memory cue keys, so cue edits stay on CDJ-850s. Needs USBdjLink 0.4.1 and this build on both decks.
- **Stacked waveforms**: on the USB link, one click past the phase meter puts the other deck's waveform (top row, peaks down) above this deck's (bottom row, peaks up), over 2.6 s. Without a waveform from the other deck, its beats hang from the top instead. Needs USBdjLink 0.4.1 or newer.
- **WIDE tempo on USB**: `TEMPO` cycles `±6%` → `±10%` → `±16%` → `WIDE` (`±100%`) on USB tracks using the CD step table and overflow-safe pitch multiplier.
- **Beat Jump & Loop Move**: hold `BPM LOCK` + `SEARCH +` / `-` to jump forward/back by `N` beats on the rekordbox grid (or move an active loop), keeping position inside the beat. Hold `BPM LOCK` + `LOOP DIVIDE +` / `-` (or use `UTILITY` > `JUMP SIZE`) to pick `1 / 2 / 4 / 8 / 16 / 32` beats. A plain `BPM LOCK` tap still toggles BPM Lock. A message such as `BJUMP +4` takes the place of the title for 1.5 seconds.
- **Quick quantize**: `BPM LOCK` + `LOOP IN` turns quantize off and on again. Not saved, and `QUANTIZE` has to be `ON` in `UTILITY`.
- **No leftover loops**: `RELOOP` no longer starts the previous track's loop after you load a track from the list.
- **96 / 88.2 kHz WAV, AIFF and FLAC playback**: halfband decimation by 2 before the stock path to 44.1 kHz, plus browser tag reading for rates from 48 kHz up.
- **Version display**: `UTILITY` > `Ver` shows `V<custom> (1.14)`.

To reach the new `UTILITY` items, hold `DISPLAY/UTILITY` and turn past `Ver`.

### Going back to stock

Install Pioneer's original v1.14 `C350MAIN.UPD` the same way. There is nothing to patch or relabel.

## Related projects

All four live under [github.com/FruityLemonade](https://github.com/FruityLemonade).

| Project | What it is |
|---|---|
| [cdj-850-mods](https://github.com/FruityLemonade/cdj-850-mods) | Mod sources for the CDJ-850 and the [CDJ-850 browser patcher](https://fruitylemonade.github.io/cdj-850-mods/). |
| [cdj-350-mods](https://github.com/FruityLemonade/cdj-350-mods) | This project: the CDJ-350 mods and their browser patcher. |
| [cdj-850-emulator](https://github.com/FruityLemonade/cdj-850-emulator) | QEMU-based emulator of the CDJ-850, CDJ-350 and CDJ-400. It contains no mods and finds them via `CDJ_MODS` or `../cdj-850-mods`. |
| [USBdjLink](https://github.com/FruityLemonade/USBdjLink) | A Rust app (`cdj850-bridge`) for macOS, Linux and Windows. With the `usbb_link` firmware mod, a CDJ-850 (or a CDJ-350 on the experimental build) connected by its rear USB-B port can browse and play rekordbox exports served by the computer. Experimental. |

## Development

Want to help? [CONTRIBUTING.md](CONTRIBUTING.md) explains where things go and what a pull request needs.

### Build the site locally

Build the SH-2A toolchain once with `tools/sh_elf_toolchain.sh`. It installs into `tools/sh-elf`, where the build finds it; `CDJ850_SH_ELF` can point to another one.

```sh
python3 build.py
python3 -m http.server --directory dist
```

The build packages the two compiled mod payloads (Standard and Experimental) and the patch and validation tools. No firmware file is needed to build the site. The browser worker
loads Pyodide for the patch engine.

The page has the same look as the [CDJ-850 patcher](https://github.com/FruityLemonade/cdj-850-mods/tree/main/web), with its own accent colour: `--lit` in `web/style.css`. The builds and the feature list it shows are in `patcher.py`.

### Where things are

- `mods/`: one folder per mod, with its CDJ-350 patch in `cdj350/`, plus the patching framework, the loader and the shared payload code. Some mod READMEs also describe the CDJ-850 version.
- `vendor/`: tools copied from the [emulator](https://github.com/FruityLemonade/cdj-850-emulator). `python3 sync_vendor.py path/to/cdj-850-emulator` updates them, and `vendor/UPSTREAM` names the commit they came from.
- `tests/`: see below.

The mods started out in [CDJ-850 Mods](https://github.com/FruityLemonade/cdj-850-mods) and are developed here on their own since December 2026. A fix there doesn't arrive here by itself: if it touches code both decks use, such as the exFAT and FLAC cores, port it by hand.

The [CDJ-350 firmware notes](https://github.com/FruityLemonade/cdj-850-emulator/blob/main/docs/cdj350.md) cover the mod behavior and test status.

### Tests

```sh
python3 -m pip install -r requirements-dev.txt
python3 -m pytest tests
```

Tests that need the stock firmware, the toolchain or the emulator skip. To run them, set `CDJ_EMULATOR` to an emulator checkout with its QEMU build, `extract/` images and `tools/baken`. To run these mods in the emulator, start it with `CDJ_MODS` set to this folder.

### Releasing a build

Merging to `main` publishes the site. When the mods in a build change, raise its `version` (and `versionLine`) in `BUILDS` in `patcher.py` to a number no release has used. Otherwise decks that already run that number skip the update.

### Patch counter

The page shows how many CDJ-350 and CDJ-850 firmwares the two patchers have made, added together. Each patcher raises only its own counter and reads the other. The browser sends an empty request without cookies or firmware data. The counter is a Cloudflare Worker at `https://cdj350-patch-counter.cdj850-patcher.workers.dev/patches`.

After a change in `counter/`, run `npx wrangler deploy --config counter/wrangler.toml` from the repository root with the Cloudflare account that runs the CDJ-850 counter. If the address ever changes, update it in `.github/workflows/pages.yml`, or set the GitHub Actions variable `PATCH_COUNTER_URL`.

Derived from [CDJ-850 Mods](https://github.com/FruityLemonade/cdj-850-mods). Licensed under GPL-2.0-or-later.

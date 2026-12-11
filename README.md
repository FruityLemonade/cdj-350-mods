# CDJ-350 Mods

[Open the firmware patcher](https://fruitylemonade.github.io/cdj-350-mods/)

<p align="center">
  <a href="docs/img/decks/cdj350-face.png"><img src="docs/img/decks/cdj350-face.png" alt="CDJ-350 virtual deck with the display and illuminated controls" width="300"></a>
  <a href="docs/img/decks/cdj350.png"><img src="docs/img/decks/cdj350.png" alt="CDJ-350 display during track playback" width="440"></a>
</p>

CDJ-350 during USB playback in the [emulator](https://github.com/FruityLemonade/cdj-850-emulator).

Build an update from the original Pioneer CDJ-350 **v1.14** firmware. Available
modifications, all tested on a real CDJ-350:

- **USB FLAC playback**: stereo 16- or 24-bit FLAC at 44.1 or 48 kHz.
- **Quantized loops**: snap loop points to the rekordbox grid and wrap on audio blocks to prevent drift. In `UTILITY`, use `QUANTIZE` to switch the mod on or off and `Q SIZE` to select 1, 1/2 or 1/4 beat. The settings are saved.
- **INFO track details**: the INFO rotary shows `Title - Artist`, the actual BPM with two decimals and the Camelot key (such as `128.23 8A`), and `RATING ****` for rekordbox USB tracks.
- **Played markers and track sort**: tracks played for over 20 seconds get a `*` in the USB browser, and `TRACK` lists by BPM or key (`UTILITY` > `SORT`: DEFAULT / BPM / KEY, saved).
- **BPM up to 999**: beat grids above 180 BPM keep their real tempo instead of `180.0`, and the `BPM LOCK` master BPM goes up to 999.

To reach the new `UTILITY` items, hold `DISPLAY/UTILITY` and turn past `Ver`.

## Build an update in the browser

1. Get the CDJ-350 v1.14 update from [AlphaTheta's firmware downloads](https://pioneer-support.zendesk.com/hc/en-us/articles/11949537649305-Firmware) and extract `C350MAIN.UPD`.
2. Choose the original file in the patcher. It checks the official SHA-256 and works on your local copy in the browser.
3. Select the modifications you want to apply (any combination). The output version defaults to `1.15`. For a byte-for-byte stock copy, clear all checkboxes and enter `1.14`.
4. Select **Patch firmware** or **Repack firmware**, then download `C350MAIN.UPD`.

Keep the original update and use the [official CDJ-350 update guide](https://downloads.support.alphatheta.com/firmwares/dj-players/CDJ-350/CDJ-350_update_guide_en.pdf) for the deck's update procedure.

## Build the site locally

Build the SH-2A toolchain with `tools/sh_elf_toolchain.sh` from
[CDJ-850 Mods](https://github.com/FruityLemonade/cdj-850-mods). Point the
website build at its `sh-elf-` prefix.

```sh
CDJ850_SH_ELF=/path/to/tools/sh-elf/bin/sh-elf- python3 build.py
python3 -m http.server --directory dist
```

The build packages the compiled mod payloads (one per combination of payload
mods) and the patch and validation tools. No firmware file is needed to build the site. The browser worker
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

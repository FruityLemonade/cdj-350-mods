# CDJ-350 Firmware Patcher

Custom firmware for the Pioneer CDJ-350: FLAC, quantized loops, a scrolling waveform, exact BPM and key, sorted track lists and more. The Experimental build adds exFAT sticks, Beat Jump, cue points and [USBdjLink](#play-from-a-computer-usbdjlink), which plays a rekordbox library straight from a computer. Pick a build on the patcher page, add Pioneer's firmware file, and download an update that's ready to install.

<p align="center">
  <picture>
    <source media="(prefers-reduced-motion: reduce)" srcset="web/deck.webp">
    <img src="web/deck-playing.webp" alt="CDJ-350 seen from above, playing a track with a waveform under the title" width="340">
  </picture>
</p>
<p align="center">
  <a href="https://fruitylemonade.github.io/cdj-350-mods/"><b>Open the patcher</b></a> · <a href="CHANGELOG.md">Changelog</a> · <a href="https://github.com/FruityLemonade/cdj-350-mods/issues">Issues</a>
</p>
<p align="center">
  <picture>
    <source media="(prefers-reduced-motion: reduce)" srcset="web/clip-zoom-still.webp">
    <img src="web/clip-zoom.webp" alt="Deck display with a waveform under the track title, zooming out from 2.6 to 5 and 10 seconds and back in, past a break in the track" width="400">
  </picture>
  <picture>
    <source media="(prefers-reduced-motion: reduce)" srcset="web/clip-key-still.webp">
    <img src="web/clip-key.webp" alt="Deck display with the exact BPM and the key under the title. As the tempo goes up, 7A becomes 2A" width="400">
  </picture>
</p>

Left: the scrolling waveform. Right: exact BPM and key, following the tempo slider. All pictures here come from the [emulator](https://github.com/FruityLemonade/cdj-850-emulator).

> [!WARNING]
> The main risk of custom firmware is a crash during playback. If anything goes wrong, you can install Pioneer's original update again, so keep that file. Overall, the risk is similar to any firmware update. The mods the Experimental build adds have only run in the emulator, not on a real CDJ-350. Try a new build at home before you play out with it.

**On this page:** [Builds](#builds) · [Install](#install) · [Mods](#mods) · [USBdjLink](#play-from-a-computer-usbdjlink) · [Back to stock](#going-back-to-stock-firmware) · [Feedback](#feedback) · [Development](#development) · [Related projects](#related-projects)

## Builds

| Build | What you get |
|---|---|
| **Standard** (1.42) | For playing out. Every mod in it has been tested on a real CDJ-350. |
| **Experimental** (1.43) | Everything in the Standard build, plus newer mods that have only run in the emulator so far. |

Some later changes to the Standard mods have only run in the emulator too: the fixes for sorting and for loops set by hand in 1.26, and the played mark after 60 seconds instead of 20 in 1.42. The [changelog](CHANGELOG.md) has the details.

**Do you own a CDJ-350?** Trying the Experimental build and [telling us how it goes](https://github.com/FruityLemonade/cdj-350-mods/issues/new) is the biggest help right now.

## Install

The [patcher](https://fruitylemonade.github.io/cdj-350-mods/) guides you through four steps:

1. **Choose a build.**
2. **Add the original firmware:** the CDJ-350 **v1.14** update from [AlphaTheta's firmware downloads](https://pioneer-support.zendesk.com/hc/en-us/articles/11949537649305-Firmware), extracted to `C350MAIN.UPD`. The patcher checks that it's the unmodified file. It never leaves your computer.
3. **Patch it** and download the new `C350MAIN.UPD`.
4. **Install it.** Copy the file to the top level of a FAT32 USB stick. With the stick out, turn the deck on while holding **USB** and **RELOOP/EXIT** until the display shows **DOWNLOAD**, then insert the stick. When it shows **COMPLETE**, turn the deck off and on again. The [official update guide](https://downloads.support.alphatheta.com/firmwares/dj-players/CDJ-350/CDJ-350_update_guide_en.pdf) shows the same steps.

To check, hold **DISPLAY/UTILITY** and turn to the version. It shows `Ver 1.42` for Standard and `V1.43 (1.14)` for Experimental.

The update installs over stock, over the other build and over earlier releases. The deck skips an update with the number it already runs.

## Mods

Settings are in the **UTILITY** menu: hold **DISPLAY/UTILITY**, turn the rotary selector past the version, and press it to change a value. They are saved, except **JUMP SIZE**. The patcher page also makes a cheat sheet of all the buttons to print.

### In both builds

| Mod | What it does | On the deck |
|---|---|---|
| **[Quantized loops](mods/quant_loops/README.md)** | Loop points, and CUE while paused, snap to the rekordbox grid. Loops never drift, however long they run. | **UTILITY: QUANTIZE**, and **Q SIZE** for 1, 1/2 or 1/4 beat |
| **[Loop resize](mods/loop_resize/README.md)** | Halves or doubles a playing USB loop, from 1/16 beat to 32 beats, on the grid when the track has one. | While a loop plays, **LOOP DIVIDE −** halves it and **+** doubles it. |
| **[Scrolling waveform](mods/waveform/README.md)** | A waveform under the title, drawn from rekordbox's analysis when the track has one. The long line is the playhead. | In **INFO**, turn the rotary selector clockwise past the phase meter: 2.6, 5 or 10 seconds. |
| **[Exact BPM and key](mods/info_order/README.md)** | BPM with two decimals and the Camelot key under the title, such as `128.23 8A`, and the rekordbox rating one turn away. With **MASTER TEMPO** off, the key follows the tempo. | In **INFO**, turn the rotary selector. |
| **[Sort and played marks](mods/browse/README.md)** | Sorts USB track lists by BPM or key. Tracks you've played for 60 seconds get a `*`. | **UTILITY: SORT** for **DEFAULT**, **BPM** or **KEY** |
| **[FLAC](mods/flac/README.md)** | Plays stereo FLAC from USB, 16 or 24 bit, at 44.1 or 48 kHz. | Load it like any other track. |
| **[BPM up to 999](mods/bpm999/README.md)** | Raises the BPM limit from 180, for beat grids and **BPM LOCK**. | Nothing to do. |
| **Lighter USB playback** | Leaves the processor less to do, with the same sound: [wav_swap_half](mods/wav_swap_half/README.md), [wav_one_pass](mods/wav_one_pass/README.md), [cached_decode_buf](mods/cached_decode_buf/README.md), [pcm_zero_copy](mods/pcm_zero_copy/README.md). | Nothing to do. |

### Experimental only

None of these has run on a real CDJ-350 yet.

| Mod | What it does | On the deck |
|---|---|---|
| **[USB link](#play-from-a-computer-usbdjlink)** | Plays your computer's rekordbox library, and links two decks with Beat Sync and both waveforms on one display. | Press **USB** and **PC** together. |
| **[Beat Jump](mods/beat_jump/README.md)** | Jumps 1 to 32 beats on the grid. In a loop, it moves the loop. | **BPM LOCK + SEARCH** jumps. **BPM LOCK + LOOP DIVIDE** or **UTILITY: JUMP SIZE** sets the size. |
| **[Cue points on the knob](mods/cue_points/README.md)** | Plays from the track's rekordbox cues, up to 8, hot cues first. With **QUANTIZE** on, a playing track jumps on the next beat. | Hold **BPM LOCK**, turn the rotary selector to a cue and press it. |
| **[BPM and key in track lists](mods/track_list/README.md)** | A list sorted by BPM or key shows that value before each title, such as `128 Title` or `8A Title`. Keys sort around the Camelot wheel, and played tracks get a star instead of `*`. With two decks linked, `=` marks tracks whose key mixes with the master's. | Set **SORT** to **BPM** or **KEY**. |
| **[exFAT sticks](mods/exfat/README.md)** | Browses, plays from and saves to exFAT sticks. Clusters over 64 KB, common above 32 GB, haven't been tried on any real deck. | Insert the stick. Firmware updates still need FAT32. |
| **[96 and 88.2 kHz files](mods/hires/README.md)** | Plays WAV, AIFF and FLAC files that stock refuses. With the highest combinations, such as 96 kHz at 24 bit, the buffer can run short, which you hear as a dropout. | Load it like any other track. |
| **WIDE tempo** | ±100% tempo for USB tracks, as on CD. | **TEMPO RANGE** steps through ±6%, ±10%, ±16% and **WIDE**. |
| **Quick quantize** | Turns quantize off and on again. Isn't saved. | **BPM LOCK + LOOP IN**, with **QUANTIZE** on in **UTILITY** |
| **[No leftover loops](mods/loop_load_reset/README.md)** | **RELOOP/EXIT** no longer starts the previous track's loop on a new track. | Nothing to do. |

A tap of **BPM LOCK** on its own works as on a stock deck, except while sync is on.

Quantize, Beat Jump, cue points, sorting and the BPM and key display need USB tracks analysed in rekordbox.

### See them on the display

<table>
  <tr>
    <td valign="top" width="33%">
      <picture>
        <source media="(prefers-reduced-motion: reduce)" srcset="web/clip-loop-still.webp">
        <img src="web/clip-loop.webp" alt="Deck display showing LOOP 8, 4, 2 and 1 as a loop is doubled and then halved three times" width="280">
      </picture><br>
      <b>Loop resize.</b> LOOP DIVIDE + doubles the loop, − halves it.
    </td>
    <td valign="top" width="33%">
      <picture>
        <source media="(prefers-reduced-motion: reduce)" srcset="web/clip-sort-still.webp">
        <img src="web/clip-sort.webp" alt="Deck display with a track list, SORT changed to BPM in the UTILITY menu, and the same list in BPM order with a mark in front of the track that was played" width="280">
      </picture><br>
      <b>Sorted track lists.</b> Set SORT in UTILITY. The mark shows what you've played.
    </td>
    <td valign="top" width="33%">
      <picture>
        <source media="(prefers-reduced-motion: reduce)" srcset="web/clip-jump-still.webp">
        <img src="web/clip-jump.webp" alt="Deck display showing BJUMP +4 twice and BJUMP -4 while the waveform jumps ahead and back" width="280">
      </picture><br>
      <b>Beat Jump.</b> Skip ahead or back on the beat. Experimental build only.
    </td>
  </tr>
  <tr>
    <td valign="top" width="33%">
      <picture>
        <source media="(prefers-reduced-motion: reduce)" srcset="web/clip-link-still.webp">
        <img src="web/clip-link.webp" alt="Deck display listing two drives on the computer, then opening one, picking a track and playing it" width="280">
      </picture><br>
      <b>Your computer's library.</b> Pick a drive over USBdjLink, then browse and play. Experimental build only.
    </td>
    <td valign="top" width="33%">
      <picture>
        <source media="(prefers-reduced-motion: reduce)" srcset="web/clip-sync-still.webp">
        <img src="web/clip-sync.webp" alt="Deck display with the beats of two linked decks in two rows. LOCK lights up, the tempo changes from 124 to 128 BPM and the two rows line up" width="280">
      </picture><br>
      <b>Beat Sync.</b> Two linked decks: the tempo matches and the beats line up. Experimental build only.
    </td>
    <td valign="top" width="33%">
      <picture>
        <source media="(prefers-reduced-motion: reduce)" srcset="web/clip-stacked-still.webp">
        <img src="web/clip-stacked.webp" alt="Deck display with two scrolling waveforms. The other deck's hangs from the top row, this deck's stands on the bottom row, and their beats line up" width="280">
      </picture><br>
      <b>Stacked waveforms.</b> The linked deck on top, yours below. Experimental build only.
    </td>
  </tr>
</table>

Recorded in the emulator with demo tracks.

## Play from a computer: USBdjLink

The Experimental build includes the firmware half of [USBdjLink](https://github.com/FruityLemonade/USBdjLink). The other half is a small bridge app for macOS, Linux and Windows. Together they let the deck browse and play rekordbox exports on a computer through its rear **USB-B** port, as if a stick were plugged into the top. It has been tested on real CDJ-850s, but **on the CDJ-350 it has only run in the emulator**.

1. Get USBdjLink 0.4.1 or later and start it on the computer: `cdj850-bridge link-usb` ([quick start](https://github.com/FruityLemonade/USBdjLink#quick-start)). Plug a rekordbox stick into the computer, or name an export folder or disk image.
2. Connect the deck's rear USB-B port to the computer with a USB A-to-B cable.
3. Press **USB** and **PC** together. The deck lists the computer's drives.
4. Turn and press the rotary selector to open one. **BACK** at its top menu returns to the list. To leave the link, press **USB** and **PC** again or hold **USB**.
5. With the bridge on Linux, such as a Raspberry Pi, hold **USB STOP** for 1.5 seconds before you pull a stick, and wait for `SAFE TO REMOVE` ([messages](https://github.com/FruityLemonade/USBdjLink#eject-a-stick)).

### Two decks on one computer

Install the Experimental build on both decks. They share played marks and one History playlist, and they can sync:

| Press | What happens |
|---|---|
| **BPM LOCK + TEMPO RANGE** | Beat Sync on or off. The deck picks the smallest tempo range that reaches the master, and sync stays on for the next track. **LOCK** is lit in Beat Sync and flashes in Tempo Sync. |
| Nudge the jog | Drops to Tempo Sync, which matches only the tempo. Nudging the master does the same to the decks that follow it. |
| **BPM LOCK + MASTER TEMPO** | Makes a playing deck the master. Its **PC** key lights up. |
| Rotary selector in **INFO** | The phase meter shows both decks' beats. One turn further, the other deck's waveform hangs above yours, and beats that match stand above each other. |

The CDJ-350 has no memory cue keys, so you can't set or delete shared memory cues on it.

## Going back to stock firmware

Install Pioneer's original v1.14 `C350MAIN.UPD` the same way. It goes straight over a patched deck: there's nothing to patch or rename.

## Feedback

Found a bug or missing a feature? [Open an issue](https://github.com/FruityLemonade/cdj-350-mods/issues/new) and say what version the **UTILITY** menu shows, the file type and the USB stick. Reports from real decks help most, "works on my deck" included.

## How the patcher works

The browser checks the SHA-256 of your file to make sure it is the original v1.14 update. It then applies the patches to a copy and offers the result as a download. Your firmware is never uploaded. The patch engine is Python, run in a Web Worker with Pyodide.

## Development

Want to help? [CONTRIBUTING.md](CONTRIBUTING.md) explains where things go and what a pull request needs.

| Path | What's in it |
|---|---|
| `mods/` | One folder per mod, with its CDJ-350 patch in `cdj350/`, plus the patching framework, the loader and the shared payload code. Some mod READMEs also describe the CDJ-850 version |
| `patcher.py`, `build.py`, `web/` | The browser patcher. The builds and the feature list the site shows are in `patcher.py` |
| `tests/` | The tests, see [below](#tests) |
| `counter/` | The [patch counter](#patch-counter) |
| `vendor/` | Tools copied from the [emulator](https://github.com/FruityLemonade/cdj-850-emulator). `python3 sync_vendor.py path/to/cdj-850-emulator` updates them, and `vendor/UPSTREAM` names the commit they came from |

The mods started out in [cdj-850-mods](https://github.com/FruityLemonade/cdj-850-mods) and have been developed here on their own since December 2026. A fix there doesn't arrive here by itself: if it touches code both decks use, such as the exFAT and FLAC cores, port it by hand.

The [CDJ-350 firmware notes](https://github.com/FruityLemonade/cdj-850-emulator/blob/main/docs/cdj350.md) describe the deck and how the mods hook into it.

### Build the site locally

Build the SH-2A toolchain once with `tools/sh_elf_toolchain.sh`. It installs into `tools/sh-elf`, where the build finds it; `CDJ850_SH_ELF` can point to another one.

```sh
python3 build.py
python3 -m http.server --directory dist
```

The build compiles the mods for both builds and packages them with the patch and validation tools. It needs no firmware file.

The page has the same look as the [CDJ-850 patcher](https://github.com/FruityLemonade/cdj-850-mods/tree/main/web), with its own accent colour: `--lit` in `web/style.css`. The [site guide](https://github.com/FruityLemonade/cdj-850-mods/blob/main/docs/site-guide.md) there covers the wording for both pages.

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

## Related projects

| Project | What it is |
|---|---|
| [cdj-850-mods](https://github.com/FruityLemonade/cdj-850-mods) | The CDJ-850 mods and [their patcher](https://fruitylemonade.github.io/cdj-850-mods/), developed separately |
| [USBdjLink](https://github.com/FruityLemonade/USBdjLink) | The computer app for the USB link |
| [cdj-850-emulator](https://github.com/FruityLemonade/cdj-850-emulator) | Emulator for the CDJ-850, CDJ-350 and CDJ-400, where the mods are developed and tried out |

## Credits and license

Thanks to [irvingjrrr-debug](https://github.com/irvingjrrr-debug/cdjs-350-mod), who wrote the cue points mod, found and first fixed the bugs with sorting and loops, and whose code the BPM, key and key matches in the track lists build on.

Derived from [CDJ-850 Mods](https://github.com/FruityLemonade/cdj-850-mods). Licensed under [GPL-2.0-or-later](LICENSE). The site's typeface, [Archivo](https://github.com/Omnibus-Type/Archivo), is under the SIL Open Font License (`web/archivo-LICENSE.txt`).

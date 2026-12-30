# SPDX-License-Identifier: GPL-2.0-or-later
"""Browser adapter for the CDJ-350 firmware patcher (two builds)."""
import hashlib
import json
from pathlib import Path

import c850_repack
import modelfw
import patch_main
import payloadbuild
import validate

MODEL = "cdj350"

# Two builds. Every mod in the Standard build has been tested on a real
# CDJ-350. The Experimental build adds the ports that have only run in the
# emulator.
PROVEN = (
    "flac",
    "quant_loops",
    "info_order",
    "browse",
    "bpm999",
)
EXPERIMENTAL = (
    "version_display",
    "wav_swap_half",
    "cached_decode_buf",
    "pcm_zero_copy",
    "hires",
    "exfat",
    "usbb_link",
    "tempo_wide",
    "loop_resize",
    "beat_jump",
    "waveform",
)

# What the site shows about each mod, biggest upgrade over stock first, in the
# same form as cdj-850-mods' patcher.py. "switch" names the UTILITY items of a
# mod, "emulatorOnly" marks one that has not run on a real CDJ-350 yet, and
# "danger" is a warning that is repeated above the Patch button. A feature is
# in every build that has its mods. UNLISTED mods are no upgrade to advertise:
# version_display only shows the custom version label.
UNLISTED = ("version_display",)
FEATURES = (
    {
        "group": "The big upgrades",
        "name": "Quantize",
        "mods": ("quant_loops",),
        "what": "Loop points, and CUE while paused, snap to the rekordbox grid. Loops never drift.",
        "use": "Works on tracks analysed in rekordbox. Q SIZE sets 1, 1/2 or 1/4 beat.",
        "switch": "QUANTIZE, Q SIZE",
    },
    {
        "group": "The big upgrades",
        "name": "FLAC playback",
        "mods": ("flac",),
        "what": "Plays stereo FLAC, 16 or 24 bit, at 44.1 or 48 kHz. The Experimental build adds 88.2 and 96 kHz.",
        "use": "Load it like any other track.",
    },
    {
        "group": "The big upgrades",
        "name": "Scrolling waveform",
        "mods": ("waveform",),
        "what": "Scrolls under the track title, with three zoom levels. Tracks analysed in rekordbox show its detailed waveform.",
        "use": "Turn the rotary selector past the phase meter, then turn on to zoom.",
        "emulatorOnly": True,
    },
    {
        "group": "The big upgrades",
        "name": "Play from your computer",
        "mods": ("usbb_link",),
        "what": "Plays your computer's rekordbox library over one USB cable.",
        "use": "Run the free USBdjLink app on the computer, then press USB and PC together.",
        "emulatorOnly": True,
    },
    {
        "group": "The big upgrades",
        "name": "Sync two decks",
        "mods": ("usbb_link",),
        "what": "Matches tempo and beats with another deck on USBdjLink, and shows both decks' beats on the display.",
        "use": "Press BPM LOCK. With MASTER TEMPO held too, the deck becomes the sync master. From a stick, BPM LOCK works as always.",
        "emulatorOnly": True,
    },
    {
        "group": "The big upgrades",
        "name": "Beat Jump",
        "mods": ("beat_jump",),
        "what": "Jumps 1 to 32 beats on the rekordbox grid. In a loop, it moves the loop. The display shows each jump.",
        "use": "Hold BPM LOCK and press SEARCH. BPM LOCK + LOOP DIVIDE sets the size.",
        "switch": "JUMP SIZE",
        "emulatorOnly": True,
    },
    {
        "group": "Better every day",
        "name": "Exact BPM and key",
        "mods": ("info_order",),
        "what": "Shows the playing BPM and key, such as 128.23 8A, under the title. Title with artist and the rating are one turn away.",
        "use": "Turn the rotary selector while a USB track is on the display.",
    },
    {
        "group": "Better every day",
        "name": "Loop resize",
        "mods": ("loop_resize",),
        "what": "Halves or doubles a playing loop, on the beat grid when the track has one. The display shows the new length.",
        "use": "In a loop, press LOOP DIVIDE - or +.",
        "emulatorOnly": True,
    },
    {
        "group": "Better every day",
        "name": "exFAT sticks",
        "mods": ("exfat",),
        "what": "Browses, plays from and saves to exFAT sticks (including clusters over 64 KB). Includes the cache-coherency freeze fix tested on a CDJ-850. Firmware updates still need FAT32.",
        "use": "Insert the stick.",
        "emulatorOnly": True,
    },
    {
        "group": "Better every day",
        "name": "96 and 88.2 kHz files",
        "mods": ("hires",),
        "what": "Plays WAV, AIFF and FLAC files that stock refuses to load.",
        "use": "Load it like any other track.",
        "emulatorOnly": True,
    },
    {
        "group": "Better every day",
        "name": "WIDE tempo on USB",
        "mods": ("tempo_wide",),
        "what": "±100% tempo range for USB tracks, as on CD.",
        "use": "Press TEMPO RANGE until WIDE lights.",
        "emulatorOnly": True,
    },
    {
        "group": "Better every day",
        "name": "Played track marks",
        "mods": ("browse",),
        "what": "Puts a * in front of tracks you've played for more than 20 seconds.",
        "use": "Look for it in the USB track lists.",
    },
    {
        "group": "Better every day",
        "name": "Sort by key or BPM",
        "mods": ("browse",),
        "what": "Puts USB track lists in key or BPM order.",
        "use": "Set SORT to DEFAULT, BPM or KEY.",
        "switch": "SORT",
    },
    {
        "group": "Better every day",
        "name": "BPM up to 999",
        "mods": ("bpm999",),
        "what": "Raises the BPM limit from 180, for the beat grid and BPM LOCK.",
        "use": "Works by itself.",
    },
    {
        "group": "Small fixes and extras",
        "name": "Less processor load for WAV",
        "mods": ("wav_swap_half",),
        "what": "Frees up processor time while these files play. Same sound.",
        "use": "Works by itself.",
        "emulatorOnly": True,
    },
    {
        "group": "Small fixes and extras",
        "name": "Less memory copying during USB playback",
        "mods": ("cached_decode_buf", "pcm_zero_copy"),
        "what": "Frees up more processor time, for every file type. Same sound.",
        "use": "Works by itself.",
        "emulatorOnly": True,
    },
)

# "version" is what the deck shows and what its updater compares: a file with the
# number the deck already runs is skipped, so every release needs a number that no
# earlier one used (D.DD, not the stock 1.14). Up to 1.19 the page let people type
# their own. "versionLine" is how UTILITY shows it: only the Experimental build
# has version_display.
BUILDS = {
    "standard": {
        "title": "Standard build",
        "version": "1.24",
        "versionLine": "Ver 1.24",
        "badge": "Tested on a deck",
        "description": "For playing out. Every mod here has been tested on a real CDJ-350.",
        "mods": PROVEN,
    },
    "experimental": {
        "title": "Experimental build",
        "version": "1.25",
        "versionLine": "V1.25 (1.14)",
        "badge": "Emulator tested only",
        "description": (
            "For trying what's next. Everything in the Standard build plus newer mods that haven't run "
            "on a real CDJ-350 yet, including the scrolling waveform, sync over USBdjLink and 96 kHz files."
        ),
        "mods": PROVEN + EXPERIMENTAL,
    },
}


def site_features():
    """FEATURES as the site needs them: the builds each one is in, no mod folder names."""
    return [
        {
            **{key: value for key, value in feature.items() if key != "mods"},
            "builds": [build_id for build_id, spec in BUILDS.items() if set(feature["mods"]) <= set(spec["mods"])],
        }
        for feature in FEATURES
    ]


MODS = {
    name: list(modelfw.mod_patch(name, MODEL).MODS)
    for name in PROVEN + EXPERIMENTAL
}


def prebuilt_payload(folders, model):
    if model != MODEL:
        raise payloadbuild.PayloadError("Unsupported model.")
    key = "+".join(sorted(folders))
    base = Path(__file__).with_name("payloads") / key
    try:
        blob = base.with_suffix(".bin").read_bytes()
        symbols = json.loads(base.with_suffix(".json").read_text(encoding="utf-8"))
    except OSError as error:
        raise payloadbuild.PayloadError("Missing prebuilt CDJ-350 payload for " + key) from error
    return payloadbuild.Payload(blob, symbols, tuple(folders), "", {})


def patch_update(stock, build_id, progress):
    if build_id not in BUILDS:
        raise ValueError("Choose a valid firmware build.")
    if hashlib.sha256(stock).hexdigest() != modelfw.main_file(MODEL)[1]:
        raise ValueError("Choose the original CDJ-350 firmware version 1.14.")

    version = BUILDS[build_id]["version"]
    progress("Adding the mods…")
    image = c850_repack.unpack_main(stock)
    names = list(dict.fromkeys(patch for key in BUILDS[build_id]["mods"] for patch in MODS[key]))
    names = patch_main.with_loader(names, MODEL)
    report, spans = {}, {}
    patched = patch_main.patch(image, names, MODEL, report, spans)
    if any(report.get(name, (None,))[0] != "applied" for name in names):
        print(report)
        raise ValueError("A modification could not be applied.")

    progress("Compressing the firmware…")
    output = c850_repack.build_upd(stock, patched, version=version, model=MODEL)
    progress("Checking the finished update…")
    profile = patch_main.PATCH_SETS[MODEL].profile
    checks = validate.verify(
        stock, output, MODEL, {"main"}, {"main": spans}, {"main": profile}
    )
    if checks.exit_code:
        print(checks.text())
        raise ValueError("The repacked firmware did not pass validation.")
    return output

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
    "wav_one_pass",
    "loop_load_reset",
    "auto_standby",
    "track_list",
    "cue_points",
)

# What the site shows about each mod, biggest upgrade over stock first, in the
# same form as cdj-850-mods' patcher.py (its docs/site-guide.md has the rules).
# Features that share a "card" line are one bullet point on the build cards.
# "emulatorOnly" marks one that has not run on a real CDJ-350 yet, and "danger"
# is a warning that is repeated above the Patch button. A feature is in every
# build that has its mods. UNLISTED mods are no upgrade to advertise:
# version_display only shows the custom version label.
UNLISTED = ("version_display",)
FEATURES = (
    {
        "group": "The big upgrades",
        "name": "Quantize",
        "card": "Quantized loops that never drift",
        "mods": ("quant_loops",),
        "what": "Loop points, and CUE while paused, snap to the rekordbox grid. Loops never drift.",
        "note": "Works on tracks analysed in rekordbox",
    },
    {
        "group": "The big upgrades",
        "name": "FLAC playback",
        "card": "FLAC files",
        "mods": ("flac",),
        "what": "Plays stereo FLAC, 16 or 24 bit, at 44.1 or 48 kHz.",
    },
    {
        "group": "The big upgrades",
        "name": "Scrolling waveform",
        "card": "Scrolling waveform with zoom",
        "mods": ("waveform",),
        "what": "A waveform under the track title, from rekordbox's analysis when the track has one, at three zoom levels.",
        "emulatorOnly": True,
    },
    {
        "group": "The big upgrades",
        "name": "Link support",
        "card": "Play from your computer, and link two decks with Beat Sync",
        "mods": ("usbb_link",),
        "what": "Play your computer's rekordbox library over one USB cable, and link two decks with Tempo Sync, Beat Sync and a phase meter.",
        "emulatorOnly": True,
    },
    {
        "group": "The big upgrades",
        "name": "Stacked waveforms",
        "card": "Both decks' waveforms on one display",
        "mods": ("waveform", "usbb_link"),
        "what": "With two decks linked, see the other deck's waveform upside down above your own. Beats that match stand above each other.",
        "emulatorOnly": True,
    },
    {
        "group": "The big upgrades",
        "name": "Beat Jump",
        "card": "Beat Jump, and loops you can halve and double",
        "mods": ("beat_jump",),
        "what": "Jumps 1 to 32 beats on the rekordbox grid. In a loop, it moves the loop.",
        "emulatorOnly": True,
    },
    {
        "group": "Better every day",
        "name": "Exact BPM and key",
        "card": "Exact BPM and key under the title, BPM up to 999",
        "mods": ("info_order",),
        "what": "Shows the exact BPM and the key, such as 128.23 8A, under the track title. The rating is one turn away.",
    },
    {
        "group": "Better every day",
        "name": "Loop resize",
        "card": "Beat Jump, and loops you can halve and double",
        "mods": ("loop_resize",),
        "what": "Halves or doubles a playing loop, on the beat grid when the track has one.",
        "emulatorOnly": True,
    },
    {
        "group": "Better every day",
        "name": "exFAT sticks",
        "card": "exFAT sticks, 96 and 88.2 kHz files",
        "mods": ("exfat",),
        "what": "Browses, plays from and saves to exFAT sticks.",
        "note": "Firmware updates still need a FAT32 stick",
        "emulatorOnly": True,
    },
    {
        "group": "Better every day",
        "name": "96 and 88.2 kHz files",
        "card": "exFAT sticks, 96 and 88.2 kHz files",
        "mods": ("hires",),
        "what": "Plays high sample rate WAV, AIFF and FLAC files that stock refuses to load.",
        "note": "Buffer can run short with the highest combinations, such as 96 kHz at 24 bit",
        "emulatorOnly": True,
    },
    {
        "group": "Better every day",
        "name": "WIDE tempo on USB",
        "card": "±100% tempo on USB",
        "mods": ("tempo_wide",),
        "what": "±100% tempo range for USB tracks, as on CD.",
        "emulatorOnly": True,
    },
    {
        "group": "Better every day",
        "name": "Played track marks",
        "card": "Sort by key or BPM, played track marks",
        "mods": ("browse",),
        "what": "Puts a * in front of tracks you've already played.",
    },
    {
        "group": "Better every day",
        "name": "Sort by key or BPM",
        "card": "Sort by key or BPM, played track marks",
        "mods": ("browse",),
        "what": "Puts USB track lists in key or BPM order.",
    },
    {
        "group": "Better every day",
        "name": "BPM and key in track lists",
        "card": "BPM and key in track lists, with key matches marked",
        "mods": ("track_list",),
        "what": "Shows the BPM or key a list is sorted by. With decks linked, = marks keys that mix with the master deck. Played tracks get a star.",
        "note": "Works on tracks analysed in rekordbox",
        "emulatorOnly": True,
    },
    {
        "group": "Better every day",
        "name": "Cue points on the knob",
        "card": "Your rekordbox cue points on the rotary selector",
        "mods": ("cue_points",),
        "what": "Hold BPM LOCK, turn the rotary selector to one of up to 8 cues, push it to play from there, on the beat.",
        "note": "Works on tracks analysed in rekordbox",
        "emulatorOnly": True,
    },
    {
        "group": "Better every day",
        "name": "BPM up to 999",
        "card": "Exact BPM and key under the title, BPM up to 999",
        "mods": ("bpm999",),
        "what": "Raises the BPM limit from 180, for the beat grid and BPM LOCK.",
    },
    {
        "group": "Small fixes and extras",
        "name": "Auto standby",
        "mods": ("auto_standby",),
        "what": "The deck also goes to standby when a USB track has been paused for the time set in AUTO STANDBY.",
        "emulatorOnly": True,
    },
    {
        "group": "Small fixes and extras",
        "name": "Improved playback performance",
        "card": "Improved playback performance",
        "mods": ("wav_swap_half", "wav_one_pass", "cached_decode_buf", "pcm_zero_copy"),
        "what": "USB playback leaves the processor less to do. Same sound.",
        "emulatorOnly": True,
    },
    {
        "group": "Small fixes and extras",
        "name": "No leftover loops",
        "mods": ("loop_load_reset",),
        "what": "Fixes RELOOP starting the previous track's loop on a new track.",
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
        "version": "1.35",
        "versionLine": "Ver 1.35",
        "badge": "Tested on a deck",
        "description": "For playing out. Every mod here has been tested on a real CDJ-350.",
        "mods": PROVEN,
    },
    "experimental": {
        "title": "Experimental build",
        "version": "1.36",
        "versionLine": "V1.36 (1.14)",
        "badge": "Emulator tested only",
        "description": (
            "For trying what's next. Everything in the Standard build plus newer mods "
            "that haven't run on a real CDJ-350 yet."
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

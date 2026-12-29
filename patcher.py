# SPDX-License-Identifier: GPL-2.0-or-later
"""Browser adapter for the CDJ-350 firmware patcher (two builds + stock repack)."""
import hashlib
import json
from pathlib import Path

import c850_repack
import modelfw
import patch_main
import payloadbuild
import validate

MODEL = "cdj350"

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

PROVEN_ALWAYS_ON = [
    "USB FLAC playback (16/24-bit, 44.1/48 kHz)",
    "INFO track details (Title - Artist, 2-decimal BPM + Camelot key, rating)",
    "BPM up to 999 (grid & BPM LOCK master BPM)",
]
PROVEN_TOGGLEABLE = [
    "Quantized loops with block loops & dynamic-grid drift fix (UTILITY: QUANTIZE, Q SIZE)",
    "Played markers (*) & BPM/key sort (UTILITY: SORT)",
]
EXPERIMENTAL_ALWAYS_ON = [
    "Version display (UTILITY Ver shows V<custom> (1.14))",
    "Faster USB WAV decode (halves byte-swap writes)",
    "Cached USB decode buffer (avoids uncached SDRAM round-trips)",
    "PCM zero-copy at 44.1 kHz (skips staging buffer memcpy)",
    "96/88.2 kHz WAV/AIFF playback (halfband decimation by 2)",
    "exFAT USB sticks (browse, playback & settings; updates still need FAT32)",
    "USBdjLink core (USB+PC mounts computer exports over USB-B, 2-row FL drive list)",
    "WIDE tempo (±100%) on USB (TEMPO cycles ±6 -> ±10 -> ±16 -> WIDE)",
    "Loop resize (LOOP DIVIDE - / + halves / doubles active USB loop, up to 32 beats)",
    "Beat Jump & Loop Move (BPM LOCK + SEARCH -/+, size: BPM LOCK + LOOP DIVIDE -/+ or UTILITY)",
    "Scrolling waveform under the title (INFO rotary past the phase meter: close, mid, medium zoom)",
]

BUILDS = {
    "stable": {
        "title": "Standard build",
        "badge": "Hardware tested",
        "description": (
            "The five proven mods currently online, all tested on a real CDJ-350."
        ),
        "alwaysOn": PROVEN_ALWAYS_ON,
        "toggleable": PROVEN_TOGGLEABLE,
        "mods": PROVEN,
    },
    "experimental": {
        "title": "Experimental build",
        "badge": "Experimental",
        "description": (
            "Everything in Standard plus exFAT USB support, 96/88.2 kHz WAV/AIFF, "
            "version display, a scrolling waveform, and USB audio decode optimizations."
        ),
        "alwaysOn": PROVEN_ALWAYS_ON + EXPERIMENTAL_ALWAYS_ON,
        "toggleable": PROVEN_TOGGLEABLE,
        "mods": PROVEN + EXPERIMENTAL,
    },
    "stock": {
        "title": "Stock v1.14 repack",
        "badge": "Rollback",
        "description": (
            "No modifications. Repacks the official C350MAIN.UPD with your chosen version label."
        ),
        "alwaysOn": [],
        "toggleable": [],
        "mods": (),
    },
}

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


def patch_update(stock, build_id, version, progress):
    if build_id not in BUILDS:
        raise ValueError("Choose a valid firmware build.")
    if hashlib.sha256(stock).hexdigest() != modelfw.main_file(MODEL)[1]:
        raise ValueError("Choose the original CDJ-350 v1.14 C350MAIN.UPD.")
    selected = BUILDS[build_id]["mods"]
    if selected and version == modelfw.cdj_model.load(MODEL).fw_version:
        raise ValueError("Choose an output version that differs from the stock version.")

    if not selected:
        progress("Repacking stock firmware…")
        image = c850_repack.unpack_main(stock)
        return c850_repack.build_upd(stock, image, version=version, model=MODEL)

    progress("Applying selected build…")
    image = c850_repack.unpack_main(stock)
    names = list(dict.fromkeys(patch for key in selected for patch in MODS[key]))
    names = patch_main.with_loader(names, MODEL)
    report, spans = {}, {}
    patched = patch_main.patch(image, names, MODEL, report, spans)
    if any(report.get(name, (None,))[0] != "applied" for name in names):
        print(report)
        raise ValueError("A modification in this build could not be applied.")

    progress("Compressing the modified firmware…")
    output = c850_repack.build_upd(stock, patched, version=version, model=MODEL)
    progress("Verifying the generated update…")
    profile = patch_main.PATCH_SETS[MODEL].profile
    checks = validate.verify(
        stock, output, MODEL, {"main"}, {"main": spans}, {"main": profile}
    )
    if checks.exit_code:
        print(checks.text())
        raise ValueError("The generated update did not pass validation.")
    return output

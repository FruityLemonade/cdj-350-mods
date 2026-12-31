# CDJ-350 USBdjLink functional parity — design

Date: 2026-12-31
Status: proposed, awaiting approval

## Intent

Bring the CDJ-350's USBdjLink support up to functional parity with the CDJ-850's:
shared metadata between linked decks and the newer sync protocol. This closes the gap
between the CDJ-350's existing core link and the CDJ-850's link feature set without
changing the CDJ-350's controls or adding new display layouts.

Owner decision: **functional parity only**. New INFO/phase-meter/display work is deferred
indefinitely and tracked separately. Controls stay as decided:
`BPM LOCK + TEMPO RANGE` switches sync on/off (only in link mode), and
`BPM LOCK + MASTER TEMPO` claims the master role.

## Goals

1. **Shared metadata** — played marks, memory cue/loop edits, History and Tag List are
   shared over USBdjLink, matching the CDJ-850 protocol and `shared_media.c` behaviour.
2. **Sync protocol parity** — announce capability bit 64 and handle the 28-byte beat-control
   packet so a master jog nudge drops playing Beat Sync followers to Tempo Sync; turning sync
   on selects the smallest tempo range that reaches the master.
3. **Played-mark timer** — change the CDJ-350's played mark from 20 seconds to the CDJ-850's
   60 seconds (`PLAYED_MS` in `mods/browse/cdj350/payload/browse.c`), with matching tests,
   README/feature text and change notes. This affects the Standard build's `browse` mod too.
4. Keep all existing CDJ-350 link behaviour: drive selection, eject, two-deck Tempo/Beat Sync,
   quantized play, stacked waveforms (`peer_wave`), and the existing phase meter/display text
   and the key exchange that PR #25 already carries.

## Non-goals

- No new INFO screen layout, SYNC/MASTR/OFF badge, cue countdown, nudge meter, new phase meter,
  BPM/key columns, heard-key display or `!` match mark. Existing CDJ-350 display output stays.
- No hot cues, slip mode, jog effects, track filter, BPM marks or other decided non-ports.
- No change to the CDJ-350 key map or to the USBdjLink bridge protocol.
- Do not claim any of this has run on a real CDJ-350; it remains Experimental, emulator-tested.

## Approaches considered

1. **Staged 1:1 port** (always the plan): port `shared_media.c/h` and the link/sync protocol
   delta, adapt CDJ-350 addresses and browser hooks, leave display work for a later design.
2. **One branch, everything at once**: also port the CDJ-850 INFO/phase-meter changes. Rejected:
   display needs a design and an emulator picture first, and would hide address/protocol bugs
   behind layout work.
3. **Functional parity only** — chosen by the owner: shared metadata and newer sync protocol now,
   all INFO/display work deferred.

## Delivered design

Base: the PR #25 feature branch `claude/features-track-list-cue-points` (Standard 1.37 /
Experimental 1.38, with `track_list`, `cue_points` and the existing link key exchange), not
`main`. A new branch from #25 holds the parity work; at integration the versions become 1.39
Standard / 1.40 Experimental unless an earlier release takes those numbers. The port is taken
from `cdj-850-mods` `origin/main`, adapted to the CDJ-350's addresses, register names and
existing forks. Preserve the key exchange (`KEY_CAPABILITY` 32, `REQ_KEY`, `serve_key`,
`master_key` and `track_list`'s use of it).

### 1. Shared metadata (`mods/usbb_link/cdj350/payload/shared_media.c/h`)

Add `shared_media.c` and `shared_media.h` from the CDJ-850 `usbb_link` payload, including the
single shared-History changes (`usbb_create_history`, `mounted_history`, response `history` field):

- Wire layout stays the 512-byte `SHARED_MEDIA_BYTES` exchange, operations
  `MARK_PLAYED`, `SAVE_CUE`, `DELETE_CUE`, `RECORD_HISTORY`, `TAG_ADD`, `TAG_REMOVE`.
- Use CDJ-350 register names/helpers (`c350.h`, `c350_ui.h`, `c350_irq_save/restore`) rather than
  `c850_*`.
- CDJ-350 addresses to verify/find (via the emulator's Ghidra annotations/scripts and pattern
  matching against the CDJ-850 anchors; put shared constants in `c350.h` or `shared_media.h`):
  - loaded/current track: `C350_CUE_TRACK` (`0x0CD48D5A`), `USBB_LOADED_TRACK` (`0x0C7E4D38`),
    cue order and runtime cue list, DB record ANLZ path offset (expected `+0x3C8` as on the
    shared library; confirm on CDJ-350 record layout).
  - memory cue/loop storage and edit entry points: CDJ-350 equivalents of the CDJ-850 hooks
    `usbb_save_cue` (`0x0C0D2BC8`), `usbb_delete_cue` (`0x0C0D301C`),
    `usbb_store_memory_cue` (`0x0C0C1442`), `usbb_remove_memory_cue` (`0x0C0C1D46`),
    `usbb_remove_legacy_cue` (`0x0C0BD260`).
  - History: stock insert (`0x0C085618` on 850) and create-history (`0x0C04F0E4` on 850)
    equivalents and their pool words.
  - Tag List: `TAG_CLIENT`, `TAG_CONTEXT`, `TAG_HANDLES`, `TAG_VIEWS`, `TAG_MODE`, `TAG_RELOAD`,
    `TAG_REFRESH` and the DB `0x3002` toggle entry point (`0x0C083C92` on 850) and its pool word.
  - Existing CDJ-350 `link_ui_tick`/poll task points for `shared_media_tick()` and the 500 ms
    metadata poll; `shared_media_reset()` on mount/unmount/release.
- `link.c`: replace the no-op `shared_media_reset` and `C350_UI_FLAG_SHARE_METADATA` stub with the
  real module; add `SHARE_METADATA = 2` wire-list flag (bit 1, currently unused on 350), parse it
  in `fetch_drives`, reset shared media with it on mount and clear on detach/release; poll
  metadata while mounted and `share_metadata`; use `shared_media_received()` after a successful
  exchange. Keep existing 350-specific key exchange and waveform upload bits/flags.
- Browse integration in `mods/browse/cdj350/payload/browse.c`: mirror the CDJ-850 weak hooks
  (`usbb_shared_mark_played`, `usbb_shared_was_played`, `usbb_shared_played_revision`) so shared
  played marks combine with the CDJ-350's own played table, without changing Standard builds
  that omit `usbb_link`. Add a shared-mark pending queue/invalidation using the revision in
  `browse_add_item`/list building as on the CDJ-850.
- Change `PLAYED_MS` from `20000u` to `60000u` in the same `browse.c` (owner decision: match the
  CDJ-850), and update the browse tests, README/`FEATURES` wording ("after 60 seconds") and
  change notes. This changes Standard as well as Experimental because `browse` is in Standard.
- `mods/usbb_link/cdj350/patch.py`: add redirects for the new hooks (save/delete/store/remove
  memory cue, record/create history, prepare toggle) with CDJ-350 anchors and pool words.
  Update `mods/usbb_link/mod.conf` env list for the new patch names.

### 2. Sync protocol parity (`link.c`, `tempo_sync.c/h`)

Port two CDJ-850 changes onto the CDJ-350 fork while preserving the CDJ-350's existing sync
state machine, keys, messages and 24-byte exchange:

1. **Master nudge → Tempo Sync** (CDJ-850 `211bbe8`):
   - add `NUDGE_CAPABILITY = 64`, advertise it in hello byte 7, keep existing 350 capability bits
     (phase, tempo, beat control, persist, wave, key);
   - accept `NUDGE_CONTROL_BYTES = 28` in `serve_phase`, set `TEMPO_REF_MASTER_NUDGE` from request
     bit `0x4000` in the 28-byte form, return four zero bytes after the 24-byte reply, clear the
     flag on stale timing;
   - in `tempo_sync`: track a master jog rim nudge for 250 ms, set `TEMPO_FLAGS_NUDGE`; followers
     in Beat Sync leave Beat Sync for Tempo Sync when the master nudge flag or their own jog nudge
     is seen, as on 850. Keep 350's BPM LOCK chord semantics.
2. **Tempo range fits the master** (CDJ-850 `06dff1e`):
   - port `RANGE_ROOM`, `range_limits` (`0, 600, 1000, 1600, 10000`), `fitting_range()` and
     `set_range()`; on sync-on pick the smallest range reaching the master, only grow it while
     following;
   - find the CDJ-350 fader-scale address corresponding to `C850_PITCH_SCALE` (search the stock
     1.14 TEMPO key handler/scale table) and name it in `c350.h`; `set_range` must update
     `C350_TEMPO_RANGE`, `C350_PITCH_WIDE` and that scale word under IRQ mask, as 850 does.
   - keep CDJ-350's existing range values/behaviour in `tempo_sync.c`; do not overwrite 350-only
     quantized-play/beat-clock/key logic with 850 code.

### 3. Tests and checks

- New interpreter tests for `shared_media`: request/response packing, played journal,
  cue diff queue, History/Tag queues, `usbb_create_history` single-History logic, and an invalid
  response guard; adapt from `cdj-850-mods/tests/test_cdj850_shared_media.py` where present.
- Extend `tests/test_cdj350_sync.py`: 28-byte reply/bit 64 in hello, master nudge flag causes
  Beat Sync follower to leave Beat Sync, stale nudge clears; tempo range fitting chooses the
  smallest range, grows when needed, WIDE edge cases, and `C350_PITCH_SCALE` set under mask.
- Extend `tests/test_cdj350_browse.py`: shared played marks via weak hooks, revision
  invalidation, Standard build without `usbb_link` unchanged.
- Static patch tests: every new redirect applies and validates, pool words have one reader and
  stay outside the boot-critical closure (except gated boot pools where applicable); payload
  builds alone and alongside `browse`, `track_list`, `quant_loops`, `waveform`.
- USBdjLink 0.4.1 is already released (tag `v0.4.1` / current `origin/main`) and already carries
  the 28-byte nudge and the shared-History response field; no bridge protocol or app work is in
  scope. Use a 0.4.1 build/checkout for the emulator checks; the local `USBdjLink` working tree
  was stale/dirty and should not be trusted until refreshed.
- Build a working CDJ-350 bridge check in the emulator as part of verification (the existing
  emulator only has CDJ-850 bridge checks and a CDJ-350 PC/MIDI check): shared memory cues/loops,
  History single playlist, Tag List adds/removes, played marks (60 s), 28-byte nudge, tempo-range
  fitting. Update `docs/cdj350.md` and `scripts/ghidra/cdj350-annotations.json` in the emulator
  repo for every newly found address/hook.
- Full `pytest` suite must pass with `CDJ_EMULATOR` and `CDJ850_SH_ELF`; state explicitly what
  only ran in the emulator.

### 4. Text and versions

- Update CDJ-350 README/CHANGELOG and the `usbb_link` feature text; name USBdjLink 0.4.1+ and
  both decks needing this build for shared metadata/sync features.
- Raise both builds' numbers from PR #25's 1.37/1.38 to an unused pair (`1.39` Standard /
  `1.40` Experimental, adjust if another release lands first) because `browse.c` changes in
  Standard and Experimental; no real-deck claim.
- Never commit firmware, patched updates or flash images.

## What is left to the builder

- Finding and annotating the CDJ-350 addresses/hooks listed above and confirming their anchors
  and pool words.
- Choosing exact test scaffolding for the emulator bridge check and adapting the CDJ-850 tests.
- Deciding whether any CDJ-350-specific key/wave capability bit or hello flag interacts with the
  new nudge bit (keep all existing bits; bridge version negotiated per existing protocol).

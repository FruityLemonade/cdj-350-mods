# CDJ-350 USBdjLink Functional Parity Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Give the CDJ-350 the CDJ-850's USBdjLink functional parity: shared played marks, memory cues/loops, History and Tag List; the 28-byte master-nudge protocol; and tempo-range fitting on sync, plus the 60-second played-mark timer.

**Architecture:** Branch from PR #25 (`claude/features-track-list-cue-points`) on `claude/usbb-link-parity-25`. Port `shared_media.c/h` and the `link.c`/`tempo_sync.c/h` protocol deltas from `cdj-850-mods` `origin/main`, replacing CDJ-850 addresses with CDJ-350 MAIN 1.14 addresses. Add the shared played-mark weak hooks to `browse.c` (which PR #25 already changes) and change `PLAYED_MS` to 60000. Leave all display/INFO layouts alone and keep PR #25's key exchange, track-list and cue-point code.

**Tech Stack:** SH-2A C payloads (`sh-elf-gcc`), Python patch framework (`sigpatch`/`patch_main`/`payloadbuild`), SH-2A interpreter tests (`tests/sh2a.py`), QEMU CDJ-350 emulator, USBdjLink 0.4.1 bridge.

**Spec:** `docs/superpowers/specs/2026-12-31-usbb-link-parity-design.md`

## Global Constraints

- Base is the PR #25 branch `claude/features-track-list-cue-points`; work branch is `claude/usbb-link-parity-25`.
- Keep the CDJ-350 controls: `BPM LOCK + TEMPO RANGE` switches sync; `BPM LOCK + MASTER TEMPO` claims master. Keep PR #25's `KEY_CAPABILITY` (32), `REQ_KEY`, `serve_key`, `track_list` and `cue_points` code.
- Functional parity only: no INFO/phase-meter/display layout changes, no new phase meter, no cue-countdown/nudge-meter/SYNC badge, no heard-key/`!` work.
- Played marks are 60 seconds (`PLAYED_MS = 60000u`) in both builds because `browse` is in Standard.
- USBdjLink 0.4.1 is already released and supplies the 28-byte nudge and shared-History response; do not change the bridge protocol. Both decks need the new firmware build and bridge 0.4.1+.
- Nothing in this work has run on a real CDJ-350: state "emulator only" in notes, README/site text and PR description.
- Never commit Pioneer firmware, patched update files or flash images.
- Tests use the local environment: `CDJ_EMULATOR=/Users/julius/Documents/cdj-850-emulator`, `CDJ850_SH_ELF=/Users/julius/Documents/cdj-nxs2/tools/sh-elf/bin/sh-elf-`, `GUI_QEMU=/Users/julius/qemu-build-eb/qemu-system-sh4eb` and `python3.11 -m pytest`.
- Version numbers: Standard `1.39`, Experimental `1.40` (from PR #25's 1.37/1.38), unless an earlier release takes them.

## Review Focus

- **Malformed metadata reply** (counts/pages beyond `PLAYED_PAGE`, `MAX_CUES`, `TAG_PAGE`) must be ignored without writing past the fixed arrays or advancing cursors; test in Task 1.
- **Disabled/unmounted shared media** must not queue edits, poll, or alter local played marks; test in Tasks 1 and 2.
- **Queue-full / Tag inbox-full / echo loops** must retry or drop safely without duplicating a Tag add/remove or losing the in-flight serial; test in Task 1.
- **Standard build without `usbb_link`** must keep the local 60 s played mark and compile/run without the shared hooks; test in Task 4.
- **Stale or non-master nudge** must not drop Beat Sync, and a follower's own nudge must keep the existing Tempo Sync behavior; test in Task 5.

---

### Task 1: Shared metadata payload core and CDJ-350 addresses

**Files:**
- Create: `mods/usbb_link/cdj350/payload/shared_media.c`
- Create: `mods/usbb_link/cdj350/payload/shared_media.h`
- Modify: `mods/payload/include/c350.h`
- Create test: `tests/test_cdj350_shared_media.py`

**Interfaces:**
- Consumes: `c350_record_of_track`/`C350_REC_ID` (`c350.h`), `USBB_LOADED_TRACK` (`tempo_sync.h`), `C350_CUE_TRACK` (`c350.h`), `c350_irq_save/restore` (`c350.h`), existing weak `usbb_*` symbol conventions.
- Produces (declared in `shared_media.h`):
  - `enum { SHARED_MEDIA_BYTES = 512 };`
  - `void shared_media_reset(int enabled);`
  - `u8 *shared_media_prepare(u32 *cursor);`
  - `void shared_media_received(void);`
  - `void shared_media_tick(void);`
  - `int usbb_shared_mark_played(u32 track);`
  - `int usbb_shared_was_played(u32 track);`
  - `u32 usbb_shared_played_revision(void);`
  - `u32 usbb_save_cue(u32 source, u32 mode);`
  - `u32 usbb_delete_cue(u32 source, u32 mode);`
  - `int usbb_store_memory_cue(u32 ctx, u32 path, u32 record, u32 hot);`
  - `int usbb_remove_memory_cue(u32 ctx, u32 path, u32 record);`
  - `int usbb_remove_legacy_cue(u32 ctx, u32 path, u32 record);`
  - `u32 usbb_create_history(u32 db, u32 medium);`
  - `u32 usbb_record_history(u32 playlist, u32 track, u32 medium);`
  - `u32 usbb_prepare_toggle(u32 db, u32 slot, u32 track, u32 add);`
  - CDJ-350 constants found and added to `c350.h` named: `C350_DB_RECORD_ANLZ_PATH` (`0x2FCu` from `mods/waveform/cdj350/payload/wave_ext.c`), `C350_MEMCUE_COUNT`, `C350_MEMCUE_LIST`, `C350_CUE_ORDER`, `C350_CUE_REFRESH` (stock cue-list refresh: CDJ-850 `0x0C0D5978`), `C350_TAG_CLIENT`, `C350_TAG_CONTEXT`, `C350_TAG_HANDLES_OFFSET` (`TAG_HANDLES = TAG_CONTEXT + offset`; CDJ-850 offset `0x2BB8u`), `C350_TAG_VIEWS`, `C350_TAG_MODE`, `C350_TAG_RELOAD`, `C350_TAG_REFRESH`, plus stock function addresses used by the wrappers (`C350_FN(...)` in `shared_media.c`).

- [ ] **Step 1: Find and pin the CDJ-350 addresses.**

Use `/Users/julius/Documents/cdj-850-emulator/scripts/ghidra/cdj350-annotations.json`, `docs/cdj350.md`, the stock `extract/cdj350/main_unpacked.bin`, and the CDJ-850 equivalents (`C850_MEMCUE_LIST`, `C850_MEMCUE_COUNT`, `C850_CUE_ORDER`, `C850_TAG_*`, and stock addresses `0x0C0D2BC8`, `0x0C0D301C`, `0x0C0C1442`, `0x0C0C1D46`, `0x0C0BD260`, `0x0C085618`, `0x0C04F0E4`, `0x0C083C92`, `0x0C0D5978`, `0x0C0D2BC8` etc.) to identify the CDJ-350 function/pool-word addresses. Verify each hook address is a function entry with the expected CDJ-350 signature/pool reader before using it. Add the names and exact values to `c350.h` (with comments saying whether annotated in Ghidra or pattern-matched). Do not guess an address.

- [ ] **Step 2: Write failing interpreter tests in `tests/test_cdj350_shared_media.py`.**

Build `payload = payloadbuild.build(["usbb_link"], "cdj350")` and add helpers like `tests/test_cdj350_sync.py` (`Memory`, `payloadbuild.BASE`, mapped stack/log/RAM, `_stub` stand-ins for the discovered stock addresses, `_call` via `tq._call`). Start with:

```python
def test_disabled_shared_media_does_nothing(p):
    m = _mem(p)
    _call(p, m, "shared_media_reset", 0)
    assert _call(p, m, "shared_media_prepare", ARG_CURSOR) == 0
    assert _call(p, m, "usbb_shared_mark_played", 7) == 1
    assert _call(p, m, "usbb_shared_was_played", 7) == 0

def test_played_journal_and_cursor(p):
    m = _mem(p)
    _call(p, m, "shared_media_reset", 1)
    # response: count=2, played[0]=41, played[1]=42 at the wire response offset
    _put_response(m, count=2, played=[41, 42])
    _call(p, m, "shared_media_received")
    assert _call(p, m, "usbb_shared_was_played", 41) == 1
    assert _call(p, m, "usbb_shared_was_played", 43) == 0
    assert _call(p, m, "usbb_shared_played_revision") == 1
    assert _call(p, m, "usbb_shared_mark_played", 41) == 1
    _call(p, m, "shared_media_prepare", ARG_CURSOR)
    assert m.u32(ARG_CURSOR) == 2

def test_invalid_response_is_ignored(p):
    m = _mem(p)
    _call(p, m, "shared_media_reset", 1)
    _put_response(m, count=17, played=[7] * 17)
    _call(p, m, "shared_media_received")
    assert _call(p, m, "usbb_shared_was_played", 7) == 0
    assert _call(p, m, "usbb_shared_played_revision") == 0

def test_single_shared_history(p):
    # mounted_history from response[HISTORY_RESPONSE] is used by create_history
    # and matching record_history skips the stock insert while still enqueueing RECORD_HISTORY
    ...

def test_cue_edit_queues_delete_and_save(p):
    # current_track uses loaded/current record + ANLZ path offset 0x2FC;
    # stub save handler changes one cue; prepare shows DELETE then SAVE edits;
    # usbb_store_memory_cue returns 0 while bridge_saves_cue is active.
    ...

def test_tag_toggle_dedupes_bridge_echo(p):
    # usbb_prepare_toggle queues TAG_ADD for a local add;
    # a bridge event applied through shared_media_tick is not echoed back.
    ...
```

- [ ] **Step 3: Run the new test file to see it fail.**

Run: `python3.11 -m pytest tests/test_cdj350_shared_media.py -q`
Expected: FAIL because `shared_media.c/h` and the symbols do not exist yet.

- [ ] **Step 4: Implement `shared_media.h` and `shared_media.c` for CDJ-350.**

Port `cdj-850-mods/mods/usbb_link/cdj850/payload/shared_media.c` and `.h` into `mods/usbb_link/cdj350/payload/`, changing includes/names to `c350.h`/`c350_ui.h`, CDJ-350 addresses and `c350_irq_save/restore`. Keep the wire struct and operation codes identical to the CDJ-850, including the single-History fields (`mounted_history`, response `history` word, `usbb_create_history` setting `db + 0x27EC + medium * 4`). Use `C350_DB_RECORD_ANLZ_PATH` (0x2FC) for the record path, `C350_CUE_TRACK`/`USBB_LOADED_TRACK`, CDJ-350 `RUNTIME_CUES`/memcue count/order addresses. Do not add display/INFO code.

- [ ] **Step 5: Run the new tests until green.**

Run: `python3.11 -m pytest tests/test_cdj350_shared_media.py -q`
Expected: PASS. Then run existing `tests/test_cdj350_sync.py -q` to confirm adding the files to the `usbb_link` payload did not break existing sync tests.

- [ ] **Step 6: Commit.**

```bash
git add mods/usbb_link/cdj350/payload/shared_media.c mods/usbb_link/cdj350/payload/shared_media.h mods/payload/include/c350.h tests/test_cdj350_shared_media.py
git commit -m "usbb_link: add shared metadata payload and CDJ-350 addresses"
```

---

### Task 2: Wire shared metadata into the link lifecycle

**Files:**
- Modify: `mods/usbb_link/cdj350/payload/link.c`
- Modify test: `tests/test_cdj350_shared_media.py`

**Interfaces:**
- Consumes Task 1's `shared_media.h` functions.
- Produces:
  - `enum` gains `SHARE_METADATA = 2` next to `LIVE_LIST = 1`, `CAN_EJECT = 4`, `PEER_WAVEFORM = 8`;
  - `static void set_list_flags(u8 flags)` sets `live_list = flags & LIVE_LIST`, `share_metadata = flags & SHARE_METADATA`, `can_eject = flags & CAN_EJECT`, `peer_waveform = flags & PEER_WAVEFORM`;
  - `static u8 share_metadata;` and `static u32 metadata_retry;` in `link.c`;
  - `static void poll_shared_media(void)` checks `req.state == IDLE` and `metadata_retry`, sets `metadata_retry = C350_TICK_MS + 500`, calls `shared_media_prepare(&cursor)` and `xfer(EXCHANGE_METADATA, usbb_link_drive, cursor, packet, SHARED_MEDIA_BYTES)`, then `shared_media_received()` on success.

- [ ] **Step 1: Add failing tests to `tests/test_cdj350_shared_media.py`.**

```python
def test_list_flags_parse_share_metadata(p):
    m = _mem(p)
    _call(p, m, "set_list_flags", 2)       # SHARE_METADATA only
    assert m.read(_addr(p, "share_metadata"), 1) == b"\x02"
    assert m.read(_addr(p, "live_list"), 1) == b"\x00"
    _call(p, m, "set_list_flags", 1 | 2 | 4 | 8)
    assert m.read(_addr(p, "share_metadata"), 1) == b"\x02"
    assert m.read(_addr(p, "live_list"), 1) == b"\x01"

def test_metadata_poll_is_idle_when_disabled_or_busy(p):
    m = _mem(p)
    _call(p, m, "shared_media_reset", 0)
    m.put32(_addr(p, "req"), 0)            # IDLE
    _call(p, m, "poll_shared_media")       # must return without xfer/USB access
    # bus busy case: req.state != IDLE, enabled, no USB write expected
```

- [ ] **Step 2: Run the tests and confirm failure.**

Run: `python3.11 -m pytest tests/test_cdj350_shared_media.py -q`
Expected: FAIL with missing `set_list_flags`/`poll_shared_media`.

- [ ] **Step 3: Implement the link.c wiring.**

In `link.c`: include `shared_media.h`; delete the `C350_UI_FLAG_SHARE_METADATA`/`shared_media_reset` stubs; add `SHARE_METADATA = 2`; add the flag parser and call it from `fetch_drives()` with `wire_list[1]` instead of the inline assignments; on successful `mount()` call `shared_media_reset(share_metadata); metadata_retry = C350_TICK_MS;`; in `MOUNTED`/`DETACHING`, after the detach check, call `poll_shared_media()` when `share_metadata`; call `shared_media_reset(0)` in `release_volume()`; in the mounted branch of `link_ui_tick()` call `shared_media_tick();` before the tempo tick (keep the 350's existing eject/notice/key logic intact). Add `!req.state` guard in `poll_shared_media` as above.

- [ ] **Step 4: Run the tests to green and run the sync tests.**

Run: `python3.11 -m pytest tests/test_cdj350_shared_media.py tests/test_cdj350_sync.py -q`
Expected: PASS.

- [ ] **Step 5: Commit.**

```bash
git add mods/usbb_link/cdj350/payload/link.c tests/test_cdj350_shared_media.py
git commit -m "usbb_link: poll and apply shared metadata while mounted"
```

---

### Task 3: Shared metadata stock hooks in `patch.py`

**Files:**
- Modify: `mods/usbb_link/cdj350/patch.py`
- Modify: `mods/usbb_link/mod.conf`
- Modify test: `tests/test_cdj350_shared_media.py`

**Interfaces:**
- Consumes Task 1's payload functions and the address/anchors found in Task 1.
- Produces eight `PoolRedirect` entries in `MODS`:
  `usbb_save_cue`, `usbb_delete_cue`, `usbb_store_memory_cue`, `usbb_remove_memory_cue`, `usbb_remove_legacy_cue`, `usbb_record_history`, `usbb_create_history`, `usbb_prepare_toggle`, each `routine='payload:usbb_...'`, `target='main'`, `fw_versions=('1.14',)`, with CDJ-350 anchors/pool words. Add all eight `CDJ_MAIN_USBB_*` names to `MOD_ENV` in `mod.conf`.

- [ ] **Step 1: Add the static failing test.**

```python
SHARED_PATCHES = ["usbb_save_cue", "usbb_delete_cue", "usbb_store_memory_cue",
                  "usbb_remove_memory_cue", "usbb_remove_legacy_cue",
                  "usbb_record_history", "usbb_create_history", "usbb_prepare_toggle"]

@needs_main
@needs_toolchain
def test_shared_media_redirects_apply_and_validate():
    # like tests/test_cdj350_utility_items.py: patch stock, assert all applied,
    # c850loader.verify() == [], validate.check_main_image(...) exit_code == 0,
    # each new pool word has one reader and is outside bootcrit.closure.
    ...
```

- [ ] **Step 2: Run the test and see it fail.**

Run: `python3.11 -m pytest tests/test_cdj350_shared_media.py::test_shared_media_redirects_apply_and_validate -q`
Expected: FAIL because the redirects are absent.

- [ ] **Step 3: Add the redirects and mod.conf entries.**

Add each `PoolRedirect` with the CDJ-350 anchor signature/pool word/old target discovered in Task 1; describe each with a short `what=` line matching the CDJ-850. Add `what='USBdjLink: ...'` names. Do not change existing PR #25 redirects or capability code.

- [ ] **Step 4: Run the static test and the all-mods messages test.**

Run: `python3.11 -m pytest tests/test_cdj350_shared_media.py tests/test_cdj350_messages.py -q`
Expected: PASS (including the all-mods validation path).

- [ ] **Step 5: Commit.**

```bash
git add mods/usbb_link/cdj350/patch.py mods/usbb_link/mod.conf tests/test_cdj350_shared_media.py
git commit -m "usbb_link: add CDJ-350 shared metadata hooks"
```

---

### Task 4: Shared played marks and 60-second timer in browse

**Files:**
- Modify: `mods/browse/cdj350/payload/browse.c`
- Modify test: `tests/test_cdj350_browse.py`
- Modify test: `tests/test_cdj350_shared_media.py` (combined `["browse", "usbb_link"]` test)

**Interfaces:**
- Consumes Task 1's weak-friendly globals `usbb_shared_mark_played`, `usbb_shared_was_played`, `usbb_shared_played_revision`.
- Produces: `PLAYED_MS = 60000u`; weak extern declarations in `browse.c` as on CDJ-850; `browse_played(id)` returns local elapsed >= PLAYED_MS OR shared was-played; `browse_add_item` uses it; `browse_tick` retries a pending shared mark; `browse_track_cache` puts `(shared_rev & 0xFFFF) << 16` into argument word 7 alongside sort/generation.

- [ ] **Step 1: Update the failing tests.**

In `tests/test_cdj350_browse.py`:
- update the module docstring from 20 s to 60 s;
- replace/rename `test_played_marker_after_20_seconds` to `test_played_marker_after_60_seconds`: run 59992 ticks, assert `browse_played(42) == 0`, run 10 more ticks, assert `browse_played(42) == 1`, then the existing `*BBB 128` / header / new-mount checks;
- update any `*BBB` tests that relied on the 20 s loop count;
- in `test_cache_key_carries_the_current_order`, keep the existing zero-revision expectations.

Add to `tests/test_cdj350_shared_media.py`:

```python
def test_shared_played_mark_reaches_browse():
    p = payloadbuild.build(["browse", "usbb_link"], "cdj350")
    # reuse browse's memory/helpers, call shared_media_reset(1), write a
    # response with track 43 to the shared_media wire symbol, call
    # shared_media_received(), then assert browse_played(43) == 1 and
    # browse_add_item prefixes the star for id 43 without waiting 60 s.

def test_shared_played_revision_changes_track_cache_key():
    # with the combined payload, after one played-journal page, the cache key
    # word 7 has (revision << 16) set; with revision 0 it is unchanged.
```

The Standard-only test fixture (`build(["browse"])`) must still pass the 60 s test with no `usbb_link` symbols.

- [ ] **Step 2: Run the browse tests and see them fail.**

Run: `python3.11 -m pytest tests/test_cdj350_browse.py -q`
Expected: FAIL because `PLAYED_MS` is still 20000 and shared hooks are missing.

- [ ] **Step 3: Implement browse changes.**

Change `PLAYED_MS` to `60000u`; add the three weak extern declarations; add `static u32 pending_played;`; in `browse_tick` reset `pending_played = 0;` on mount-generation change, retry `if (pending_played && usbb_shared_mark_played && usbb_shared_mark_played(pending_played)) pending_played = 0;` after the mounted check, and when a slot reaches `PLAYED_MS` call `usbb_shared_mark_played(id)` if present and set `pending_played = id` on a 0 return; in `browse_played` OR in `usbb_shared_was_played ? usbb_shared_was_played(id) : 0`; in `browse_track_cache` compute `u32 shared = usbb_shared_played_revision ? usbb_shared_played_revision() : 0;` and set `arguments[DB_REQUEST_SPARE_ARG] = request_sort | (sort_generation << 8) | ((shared & 0xFFFFu) << 16);`. Keep PR #25's `title_label`/`track_list` code unchanged.

- [ ] **Step 4: Run the browse and shared-media tests to green.**

Run: `python3.11 -m pytest tests/test_cdj350_browse.py tests/test_cdj350_shared_media.py -q`
Expected: PASS.

- [ ] **Step 5: Commit.**

```bash
git add mods/browse/cdj350/payload/browse.c tests/test_cdj350_browse.py tests/test_cdj350_shared_media.py
git commit -m "browse: share played marks and match the 60-second played timer"
```

---

### Task 5: Sync protocol nudge (capability 64 / 28-byte beat control)

**Files:**
- Modify: `mods/usbb_link/cdj350/payload/link.c`
- Modify: `mods/usbb_link/cdj350/payload/tempo_sync.h`
- Modify: `mods/usbb_link/cdj350/payload/tempo_sync.c`
- Modify test: `tests/test_cdj350_sync.py`

**Interfaces:**
- `link.c`: add `NUDGE_CONTROL_BYTES = 28`, `NUDGE_CAPABILITY = 64`; `static u8 link_capabilities(void)` returns `PHASE_CAPABILITY | TEMPO_CAPABILITY | BEAT_CONTROL_CAPABILITY | PERSIST_CAPABILITY | WAVE_CAPABILITY | KEY_CAPABILITY | NUDGE_CAPABILITY`; `serve_hello` uses it for `p[7]`; `serve_phase` accepts length 24 or 28, sets `TEMPO_REF_MASTER_NUDGE` when length 28 and `(value & 0x4000u)`, writes 0 at `phase_pkt + 24` for length 28; `usbb_tempo_reference` clears `TEMPO_REF_MASTER_NUDGE` with stale timing.
- `tempo_sync.h`: `TEMPO_REF_MASTER_NUDGE 0x100000u`, `TEMPO_FLAGS_NUDGE 64u`.
- `tempo_sync.c`: `master_nudged`/`master_nudge_at`/`TEMPO_NUDGE_HOLD_MS 250u`; master sets `TEMPO_FLAGS_NUDGE` for 250 ms on a rim nudge (`jog_moved && !C350_JOG_TOUCHED && !C350_AUDIO_REVERSE`), clears on master leave/expiry; Beat Sync follower leaves to Tempo Sync when reference has `TEMPO_REF_MASTER_NUDGE` or its own rim nudge.

- [ ] **Step 1: Add failing tests to `tests/test_cdj350_sync.py`.**

```python
NUDGE = 0x100000            # local TEMPO_REF_MASTER_NUDGE

def test_hello_advertises_nudge_and_keeps_existing_capabilities(payload):
    assert payloadbuild.lookup(payload.symbols, "link_capabilities") is not None
    caps = tq._call(payload, _mem(payload), "link_capabilities")
    assert caps & 64 and caps & (1 | 2 | 4 | 8 | 16 | 32) == (1 | 2 | 4 | 8 | 16 | 32)

def test_28_byte_phase_reply_sets_master_nudge():
    # map TICK/tempo/phase_pkt, call serve_phase(0x4000, BPM, 28);
    # assert tempo_reference & NUDGE and phase_pkt+24 == 0;
    # call with 24 bytes or value 0 -> flag clear.

def test_stale_reference_clears_master_nudge():
    # tempo_reference = LINK | MASTER | NUDGE | BPM, phase_peer_at old by >160 ms
    # assert usbb_tempo_reference() & NUDGE == 0

def test_master_nudge_flags_and_follower_drops_to_tempo_sync(deck):
    # master: set deck as master, nudge(deck), assert deck.flags & 64;
    # follower: follow(deck, BEAT); run with reference LINK | BPM | NUDGE;
    # assert not deck.beat and deck.state == FOLLOWING
```

- [ ] **Step 2: Run the tests and see them fail.**

Run: `python3.11 -m pytest tests/test_cdj350_sync.py -q`
Expected: FAIL because the symbols/constants/behavior are absent.

- [ ] **Step 3: Implement the 28-byte protocol and tempo logic.**

Port the CDJ-850 `211bbe8` changes onto the CDJ-350 fork (`link.c` enum/serve_hello/serve_phase/usbb_tempo_reference; `tempo_sync.h` constants; `tempo_sync.c` master_nudged block and follower leave condition). Keep PR #25's key exchange, 350's BPM LOCK chord logic, quantized play, phase/beat logic and existing flash messages.

- [ ] **Step 4: Run the sync tests to green.**

Run: `python3.11 -m pytest tests/test_cdj350_sync.py -q`
Expected: PASS.

- [ ] **Step 5: Commit.**

```bash
git add mods/usbb_link/cdj350/payload/link.c mods/usbb_link/cdj350/payload/tempo_sync.c mods/usbb_link/cdj350/payload/tempo_sync.h tests/test_cdj350_sync.py
git commit -m "usbb_link: support 28-byte master nudge protocol"
```

---

### Task 6: Tempo range that fits the master on sync

**Files:**
- Modify: `mods/payload/include/c350.h`
- Modify: `mods/usbb_link/cdj350/payload/tempo_sync.c`
- Modify test: `tests/test_cdj350_sync.py`

**Interfaces:**
- `c350.h`: add `#define C350_PITCH_SCALE C350_?...(address)` for the CDJ-350 fader scale word (the value `set_range` writes alongside `C350_TEMPO_RANGE`/`C350_PITCH_WIDE`), with a comment naming the stock TEMPO handler/table found in Task 1's address work.
- `tempo_sync.c`: `#define RANGE_WIDE 4u`, `#define RANGE_ROOM 50`, `static const s32 range_limits[] = {0, 600, 1000, 1600, 10000};`, `static const u16 scales[] = {0, 300, 200, 320, 200};` (verify the CDJ-350 scale values against stock code and adjust only if the CDJ-350 table differs), `static s32 pitch_limit(void)` indexed by `C350_TEMPO_RANGE`, `static u32 fitting_range(s32 pitch)`, `static void set_range(u32 range)` writing `C350_TEMPO_RANGE`, `C350_PITCH_WIDE`, `C350_PITCH_SCALE` under `c350_irq_save/restore`; `master_pitch` returns true for any target in `(-10000, range_limits[RANGE_WIDE]]`; `usbb_tempo_tick` computes `range = C350_TEMPO_RANGE`, switches to `fitting_range(target)` when arming or when the target exceeds the current limit, updates `limit`, and calls `set_range(range)` last before returning as `TEMPO_FOLLOWING`.

- [ ] **Step 1: Add failing tests to `tests/test_cdj350_sync.py`.**

Update `Deck.__init__`/memory mapping for `C350_PITCH_SCALE` and use the existing `Deck` call/follow helpers:

```python
def test_sync_on_picks_smallest_range_to_reach_master(deck):
    # 128 BPM base; master 138 BPM (x25) -> +7.8 %, range 2 (10 %)
    # assert C350_TEMPO_RANGE == 2, C350_PITCH_WIDE == 0,
    # C350_PITCH_SCALE == 200, and pitch matches master.

def test_range_grows_only_when_master_leaves_it(deck):
    # range 2 for 138 BPM; master 146 BPM -> range 3 (16 %);
    # master back to 130 BPM -> range stays 3; WIDE edge works.

def test_master_beyond_wide_does_not_sync(deck):
    # master > +100 % or <= -100 % leaves sync armed/pickup, no FOLLOWING
```

Also update any existing `test_a_track_that_cannot_sync_waits_and_the_next_one_can` / `OUT OF RANGE` expectations if they assumed 6% was the hard limit; the new rule only fails outside WIDE.

- [ ] **Step 2: Run the tests and see them fail.**

Run: `python3.11 -m pytest tests/test_cdj350_sync.py -q`
Expected: FAIL because range fitting/`C350_PITCH_SCALE` are absent.

- [ ] **Step 3: Implement the range fitting.**

Find and record the CDJ-350 `PITCH_SCALE` address/table from stock TEMPO key handling (the same search as Task 1; add to annotations if found). Port `RANGE_ROOM`, `range_limits`, `fitting_range`, `set_range`, `pitch_limit`, `master_pitch` and the `usbb_tempo_tick` range selection from CDJ-850 `06dff1e`, keeping the 350's existing state machine and display messages.

- [ ] **Step 4: Run the sync tests to green.**

Run: `python3.11 -m pytest tests/test_cdj350_sync.py -q`
Expected: PASS.

- [ ] **Step 5: Commit.**

```bash
git add mods/payload/include/c350.h mods/usbb_link/cdj350/payload/tempo_sync.c tests/test_cdj350_sync.py
git commit -m "usbb_link: pick a tempo range that reaches the master"
```

---

### Task 7: Emulator bridge check, annotations and docs

**Files:**
- Create: `tools/check_cdj350_usbb.py` (in cdj-350-mods)
- Modify: `/Users/julius/Documents/cdj-850-emulator/scripts/ghidra/cdj350-annotations.json`
- Modify: `/Users/julius/Documents/cdj-850-emulator/docs/cdj350.md`
- Modify: `mods/usbb_link/cdj350/patch.py` comments / `mods/usbb_link/README.md` if created

**Interfaces:**
- The check script takes `--stock`, `--flash-out`/builds a temporary flash from the stock image, `--bridge` (USBdjLink 0.4.1 `cdj850-bridge`), runs two `cdj350` QEMU machines through the emulator's USB-B relay and bridge, and drives panel keys to check: shared memory cue/loop save/delete, History single playlist, Tag List add/remove, shared played marks (60 s), master nudge → follower Tempo Sync, tempo range fit. It must never commit firmware or write patched updates into the repo; keep outputs in a temp dir.
- Emulator annotations/doc: add labels/comments for every new CDJ-350 address/hook found in Tasks 1/3/6; docs section describes shared metadata and 28-byte nudge behavior/controls.

- [ ] **Step 1: Build the check and make it fail first.** Add the script skeleton asserting a known missing behavior (e.g., metadata exchange not advertised/shared) and run it against the current branch to record the failure; refresh/build USBdjLink 0.4.1 locally first (the stale/dirty checkout under `/Users/julius/Documents/USBdjLink` must be on `v0.4.1`/clean and built into `target/debug/cdj850-bridge`). Fix the CDJ-350 emulator/bridge harness as needed (do not change bridge protocol).
- [ ] **Step 2: Run the check after Tasks 1–6 and confirm all checks pass**, plus run `tests/test_cdj350_shared_media.py`, `tests/test_cdj350_sync.py`, `tests/test_cdj350_browse.py` and the full `pytest` suite with the env above. Record what only ran in the emulator.
- [ ] **Step 3: Update the emulator annotations/doc** for every newly found address/hook and the new behavior; validate the annotations JSON stays valid.
- [ ] **Step 4: Commit** the script and cdj-350-mods changes; leave the emulator repo change committed separately per its own instructions.

```bash
git add tools/check_cdj350_usbb.py
git commit -m "tools: check CDJ-350 USBdjLink parity in the emulator"
```

---

### Task 8: Version bump and release texts

**Files:**
- Modify: `patcher.py` (`BUILDS` versions/version lines; `FEATURES` Link support / Played track marks wording)
- Modify: `README.md`
- Modify: `CHANGELOG.md`
- Modify: `mods/browse/README.md`
- Modify: `tests/test_patcher.py` if needed (existing site-guide checks should catch lengths)

**Interfaces:**
- `patcher.py` BUILDS: `standard.version = "1.39"`, `versionLine = "Ver 1.39"`; `experimental.version = "1.40"`, `versionLine = "V1.40 (1.14)"`.
- Feature text: Played track marks says 60 seconds; Link support describes shared memory cues/loops, History, Tag List and played marks, master nudge and tempo-range fitting, needs USBdjLink 0.4.1 and both decks on this build. Keep site-guide lengths/punctuation and `emulatorOnly` on Experimental link feature.

- [ ] **Step 1: Update texts and versions.** Change the 360/20-second wording to 60 seconds in README/browse README/`FEATURES`; add the `Standard 1.39 / Experimental 1.40 — not released` changelog section (60 s played marks in Standard & Experimental; USBdjLink shared metadata/nudge/tempo range in Experimental, emulator only); update README version line and build lists. Confirm PR #25's 1.37/1.38 references are replaced only by this branch's 1.39/1.40 where appropriate (do not rewrite its historical sections incorrectly).
- [ ] **Step 2: Run the patcher tests and build the site.**

Run: `python3.11 -m pytest tests/test_patcher.py -q` and `CDJ850_SH_ELF=... python3.11 build.py`
Expected: all pass, no site-guide/version-install checks fail.

- [ ] **Step 3: Run the full test suite** (`tests/test_*.py`, with env from Global Constraints; the repo has 19 test files including `test_cdj350_cue_points.py`) and report every pass/skip/failure; do not claim real-deck testing.

- [ ] **Step 4: Commit.**

```bash
git add patcher.py README.md CHANGELOG.md mods/browse/README.md
git commit -m "Builds 1.39 / 1.40: USBdjLink parity and 60-second played marks"
```

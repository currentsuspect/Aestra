# Aestra adversarial QA, edge-case and performance campaign

Status: **draft for review** (Dec 19 2026). All eight phases have results; gaps are listed under Coverage gaps.
Machine-readable results: [`adversarial-qa-results.json`](adversarial-qa-results.json).

## Executive summary

The campaign looks for the places where Aestra breaks, loses data, produces wrong audio, leaks or stalls. It is not
happy-path QA. It ran against `develop` at `d7eeb8b`, headless and in the real app under a virtual display.

- **20 findings** so far: 1 P0, 1 P1, 8 P2, 8 P3, 2 P4.
- **P0, QA-001.** Draw a note, delete its pattern in the Pattern Browser, press Ctrl+Z, then Save: the app aborts
  (`std::bad_variant_access`). Before that, every autosave fails without a word on screen.
- **P1, QA-013.** Undoing a newly added track wipes the whole redo history. The mixer inspector records an unasked
  "Reroute Track" step, which clears redo.
- Strong areas: damaged project files are refused (6 of 6), a failed save never damages the existing file, an in-app
  save and reopen came back identical, every built-in effect refuses non-finite parameter values, and 16,000 random
  Muse steps plus 1,400 edits during playback produced no NaN, xrun or realtime-safety report.

## Environment

| Item | Value |
|---|---|
| Hardware | Intel Xeon @ 2.10 GHz, 4 cores, 15 GB RAM (cloud VM) |
| OS | Linux 6.18 x86_64, Ubuntu 24.04 userland |
| Toolchain | GCC 13.3, CMake 3.28, Ninja |
| Commit | `d7eeb8b` (develop) |
| Builds | Release + LTO headless (`AESTRA_CI=ON`); Release app with UI; Debug ASan+UBSan headless; RelWithDebInfo ASan app |
| Display | Xvfb + Mesa llvmpipe. The app needs a test-only `LD_PRELOAD` shim that drops its 4x MSAA / sRGB request (see QA-009) |
| Audio | No sound card. RtAudio has no backend, so the app runs its silent driver; callbacks still run and are measured |

The machine was restarted twice during the campaign (cloud host). Long jobs were resumed; no result below depends on an
interrupted run.

## Test status by area

Legend: **passed**, **failed** (finding raised), **not tested**, **unavailable** (cannot run here), **inconclusive**.

| Area | Status | Notes |
|---|---|---|
| Existing test suite, headless Release | passed | 541 tests: 537 passed, 4 skipped, 0 failed (121.6 s) |
| Existing test suite, app build with UI under Xvfb | passed | 677 tests: 668 passed, 4 skipped, 5 failed; all 5 failures are this campaign's own fuzzers and regression tests |
| Existing test suite under ASan/UBSan | passed | 549 tests (Debug, leak detection on): 539 passed, 3 skipped, 7 failed, all 7 this campaign's own tests; no sanitizer report in any test output. The earlier link failure came from a mid-build reconfigure, not the code |
| Undo / redo, model (Muse fuzzer) | failed | QA-001, QA-002, QA-006 |
| Undo / redo, app keyboard and menus | failed | QA-013, QA-014, QA-015 |
| Save / load round trip, model | failed | QA-003, QA-005, QA-007 |
| Save / load round trip, app | passed | varied project identical after save, close and reopen |
| Save under disk full / read-only folder | failed | old file always kept; QA-011, QA-012 |
| Crash recovery (autosave, journal) | failed | recovery dialog works; journal off for new documents (QA-010) |
| Damaged project files | passed | empty, truncated, random, future version, BOM, directory: all refused, app stays up |
| Untrusted input fuzzing (MIDI, WAV, project, journal) | passed | under ASan; journal 600 mutations, 0 accepted corrupt |
| Audio file paths | failed | QA-004 (ASan heap over-read in vendored miniaudio) |
| Audio under edits (playback stress) | passed / inconclusive | no NaN, xruns or crash; timing inconclusive on a loaded machine |
| Effect parameter extremes | passed | 11 effects, 131 parameters x 19 hostile values |
| Realtime safety (allocation / lock in callback) | passed | trap in the fuzzer: 0 reports over 1,600 audible checks |
| Muse transport | failed | QA-008 |
| Window creation on limited GL stacks | failed | QA-009 (seen on Xvfb; real-hardware impact unverified) |
| Crash #994 (heap corruption during render) | inconclusive | not reproduced on develop under an ASan app: 7,408 track edits over ~18 min with 50 tracks, effects, long samples and playback |
| Automation round trip | failed | QA-016 |
| Global allocator | failed | QA-018 |
| Performance and scaling | passed (baseline) | idle machine, 3 runs; see Performance |
| Soak | passed / inconclusive | 45 min real app, 862 edits, playback restarted every minute: no crash, xrun, overrun or NaN; memory +20 MiB, leak not established |
| Plugins (VST3/CLAP, sandbox) | not tested | 4 existing sandbox tests skip here |
| Recording, MIDI devices | unavailable | no audio or MIDI hardware on this machine |

## Findings

Severity: P0 crash or data loss on a common path; P1 data loss or broken core behaviour; P2 serious but limited;
P3 incorrect behaviour with a workaround; P4 cosmetic.

### QA-001 (P0) Save crashes after undoing a note edit on a deleted pattern

- **Subsystem:** patterns, undo, serialization. **Status:** fixed on develop by PR 1621. **Frequency:** 3/3 by mouse, 3/3 over Muse.
- **Steps (real app, fresh profile):** Patterns tab, double-click Pattern 1, draw one note in the piano roll, press the
  Pattern Browser's Delete (bin) on Pattern 1, Ctrl+Z, Ctrl+S, type a name, Save.
- **Expected:** the project saves.
- **Actual:** the undo recreates pattern 1 as an empty "ghost" (type `other`, no name). Every autosave then fails
  (`Autosave failed: serialization error`, nothing on screen). Save throws `std::bad_variant_access` out of the app:
  `terminate`, process aborts. Relaunch offers the last autosave from before the ghost.
- **Control:** the same steps without Ctrl+Z save fine.
- **Cause (confirmed):** `PatternManager::applyPatch` → `getOrCreatePattern` mints a payload-less pattern; `serialize`
  calls `std::get<MidiPayload>` on it; nothing on the Save path catches the exception.
- **Regression test:** `Tests/Commands/QaGhostPatternRegressionTest.cpp` (failed 4/4 on develop before PR 1621, passes after).

### QA-013 (P1) Undoing a new track wipes the redo history

- **Subsystem:** undo history, mixer inspector. **Status:** fix merged to develop (PR 1622); the app-level repro
  has not been rerun on the fixed build. **Frequency:** 3/3 before the fix.
- **Steps:** fresh profile (mixer open, the default), click **+ Track**, Ctrl+Z, Ctrl+Z, Ctrl+Y.
- **Expected:** the track comes back.
- **Actual:** an unasked "Reroute Track" step appears at the top of the history, Redo is greyed out and nothing comes
  back. With ten later edits undone, all ten are lost.
- **Suspected cause:** `UIMixerInspector` rebuilds its Output dropdown and calls `setSelectedIndex()`, which fires
  `NUIDropdown::notifySelectionChanged`; the inspector's callback calls `MixerViewModel::setMainOutputDestination`,
  which pushes a `SetMainOutputCommand` and clears redo.
- **Fix:** `MixerViewModel::setMainOutputDestination` now returns without pushing a command when the channel already
  routes to the chosen output, so the inspector's programmatic re-selection no longer clears redo.
- **Regression test:** `Tests/AestraAudio/QaInspectorRerouteUndoRegressionTest.cpp` (fails on develop before PR 1622,
  passes after).

### QA-016 (P2) Automation steps flip on every save
Two automation points on the same beat (a vertical step) swap order on every load: `AutomationCurve::addPoint`
inserts a new point before existing points at the same beat, and `sortPoints()` uses an unstable `std::sort`. A flat
0.2 line stepping to 0.9 at beat 4 becomes a ramp up and a drop, and alternates on every save. Found by the
untrusted-input fuzzer; whether the UI can create such a step is not verified. Test:
`QaAutomationStepOrderRegressionTest` (fails on develop); fixture `fixtures/qa016_automation_step.aes`.

### QA-018 (P2) A bundled UI library replaces the app's memory allocator
Vendored thorvg (`tvgInitializer.cpp` lines 136-158) defines the global `operator new`/`delete` for the whole app as
plain `malloc`/`free`. On failure `new` returns null instead of throwing `std::bad_alloc`, so the engine's designed
allocation-failure handling (#731) cannot work in the shipping app; a low-memory machine gets a null-pointer crash
instead. It also makes an ASan build of the app abort at startup (alloc-dealloc-mismatch).

### QA-002 (P2) Muse play/stop are undo steps and clear redo
Headless: add_track, undo, play, stop, redo → the redo is refused. Test: `QaMuseStateRegressionTest QA-002`.

### QA-004 (P2) Heap over-read for file paths ending in "."
Vendored miniaudio 0.11.23 `ma_path_extension` (miniaudio.h:66581) reads past the buffer for any path ending in a dot.
Confirmed under ASan. Test: `QaTrailingDotPathRegressionTest`.

### QA-009 (P2) The window needs 4x MSAA and sRGB, with no fallback
`PlatformWindowLinux.cpp` lines 84-90 request a 4x multisampled sRGB visual. On Xvfb (Mesa llvmpipe), which offers
none, `SDL_CreateWindow` fails ("Couldn't find matching GLX visual") and the app exits with code 1. Impact on real
low-end GPUs, VMs and remote desktops is not verified.

### QA-010 (P2) Crash journaling stops for every new document
`JournalCodec::appendFrame` opens the journal without creating its folder, and `JournalManager` then stops for the
whole document. In the app this happens about two seconds after every fresh launch and after every Save As.
Test: `Tests/Adversarial/QaJournalMissingFolderRegressionTest.cpp` (fails on develop with the app's exact message).

### QA-012 (P2) A failed save shows nothing
Ctrl+S and File > Save call `saveCurrentProject()` with no result callback (AestraApp.cpp 948, 1672). With a full disk
or a read-only folder the save fails, the existing file is kept, and the only sign is the unchanged unsaved count.

### QA-014 (P2) Ctrl+Shift+Z performs Undo when there is nothing to redo
`AestraContent` tries a redo; when it fails the key is not consumed, and the `AestraWindowManager` fallback treats any
Ctrl+Z as Undo. Observed: BPM 113 → 112 on "redo"; the next press redoes it.

### QA-003, QA-005, QA-006, QA-007, QA-008, QA-011, QA-015, QA-020 (P3), QA-017 and QA-019 (P4)
- **QA-003:** `add_lane` makes a lane with no track; save and load invents track 1 and moves the lane.
- **QA-005:** deleting a unit's default pattern leaves `defaultPatternId` dangling; reload sets it to 0.
- **QA-006:** `load_sample`'s sampler change survives undo and a refused batch, with no undo step;
  `commit_clip_edits` in a refused batch leaves a source and a render WAV behind.
- **QA-007:** names over 4,096 bytes are accepted by the model but refused by the save verifier, so every save fails.
- **QA-008:** the Muse `play` verb is silent or partial in the app (3 of 6), while the Play button is audible.
- **QA-011:** a save that fails on a full disk leaves a partial `.aes.tmp` behind.
- **QA-015:** a new, untouched project already has one unsaved change ("Reroute Track"), so closing it prompts to save. Same cause
  as QA-013; PR 1622 fixes it (`UIMixerInspectorSyncNoEditTest` now passes), app repro not rerun.
- **QA-020:** `trim_clip` with an unknown clip id, or an end at or before its start, changes nothing but answers
  `ok` and adds an undo step, so a Muse client is told an edit happened and the next Ctrl+Z does nothing.
- **QA-017 (P4):** an out-of-range number in a damaged file normalizes differently on the first and second load.
- **QA-019 (P4):** `trim_clip` accepts any end (e.g. 2^32 beats) while the loader clamps a clip's duration to
  1,000,000 beats, so save and load shortens such a clip. Found by the fuzzer once its seed setup was corrected.

## Not reproduced

- **#994 heap corruption.** Not reproduced on develop under an ASan build of the app (llvmpipe, not the reporter's
  threaded Mesa driver; the reporter's branch is not on develop). The piano roll still reloads its pattern about 1.6
  times per track edit, the churn named in the issue's lead 4.

## Performance

No targets are asserted; these are baselines. Idle machine (the hardware above), Release + LTO headless build,
48 kHz, 256-frame blocks (budget 5,333 µs). `QaScalingBench --blocks 4000`, three runs: medians, except **max**,
which is the worst of the three. Each track has a lane, two 2 s audio clips, a sampler unit with a sample, and a
16-note pattern on the timeline. Raw data: `perf/scaling-run{1,2,3}.json`.

| Tracks | Block avg | p50 | p95 | p99 | Max | Over budget | Save | Load | File | RSS |
|---|---|---|---|---|---|---|---|---|---|---|
| 1 | 11 µs | 7 µs | 41 µs | 52 µs | 602 µs | 0 | 2.0 ms | 2.2 ms | 8.8 KB | 26 MiB |
| 5 | 31 µs | 13 µs | 189 µs | 218 µs | 365 µs | 0 | 3.4 ms | 5.4 ms | 42 KB | 36 MiB |
| 10 | 57 µs | 19 µs | 379 µs | 423 µs | 609 µs | 0 | 5.7 ms | 9.6 ms | 83 KB | 48 MiB |
| 25 | 134 µs | 39 µs | 953 µs | 1,001 µs | 1,448 µs | 0 | 12.2 ms | 20.6 ms | 208 KB | 67 MiB |
| 50 | 266 µs | 73 µs | 1,921 µs | 2,012 µs | 3,275 µs | 0 | 23.4 ms | 39.6 ms | 416 KB | 86 MiB |
| 100 | 523 µs | 141 µs | 3,861 µs | 4,002 µs | 6,245 µs | 12 of 12,000 | 46.1 ms | 79.7 ms | 831 KB | 127 MiB |

- Everything scales linearly. Save, load, file size and memory are about 0.5 ms, 0.8 ms, 8.3 KB and 1 MiB per track.
- The cost is in sampler voices (the same profile with audio clips removed); p50 is the blocks with no note sounding.
  About 37 µs per sounding sampler voice per block on this Xeon. At 100 tracks the worst blocks exceed the
  deadline (12 of 12,000) while average load is 10%. A CPU three times slower would reach that at about 30 voices.
- `AestraAudioPerformanceTest`, three runs: about 544 to 576 realtime filter instances; 32-frame callback average
  3.1 µs, maximum 35 to 97 µs.
- In the real app (silent driver) with 1,400 random edits during playback, the callback maximum reached 21 ms against
  10.7 ms while three builds loaded the machine: **inconclusive**, not repeated yet on an idle machine.

## Soak

Release app on Xvfb, silent driver, 45 minutes (`perf/soak-45min.csv`). Playback restarted every minute; an edit
every 1.5 to 4.5 s (862 in all: add, delete and rename tracks, volume, pan, notes, clips, undo, redo), keeping 20
to 35 tracks. Sampled every 30 s.

- No crash, no xrun, no deadline overrun, no NaN. Callback maximum 8.9 ms against a 10.7 ms budget (512 frames).
- File descriptors steady at 11, threads at 25.
- Memory 246 → 266 MiB. At the same track count it rose 6 to 11 MiB over 20 to 25 minutes, which fits a growing undo
  history and accumulating clips. A leak is **not established**; a longer run with a fixed project is needed.

## Compound scenarios

| Scenario | Result |
|---|---|
| A, disappearing track | Under ASan: no memory error. Drawing in a piano roll whose pattern was deleted, then undoing, creates the QA-001 ghost pattern (a third route). |
| B, undo nightmare | QA-001, QA-013, QA-014. |
| C, audio under pressure | Passed: no NaN, xrun or crash in playback stress, effect extremes and the #994 storm. |
| D, persistence under chaos | Passed: 12 kills right after Save on a 60-track project, the file always loads and round-trips. The mid-write window was never hit: saves finish within about 5 ms. |
| E, impatient user | Passed: 100 Play/Stop pairs, 30 fast + Track clicks, repeated Ctrl+S, 40 undos and redos. Track count afterwards shows QA-013. |

## Coverage gaps

- Real audio and MIDI devices, recording, device hot-plug: unavailable here.
- Third-party plugins and the plugin sandbox: not tested.
- Windows and macOS: not tested (Linux only).
- Soak beyond 45 minutes, and a fixed-project soak to separate undo-history growth from a leak.
- Whether the app's own automation editing can create same-beat points (QA-016 reachability).
- QA-009 on real low-end GPUs, VMs and remote desktops.

## How to reproduce

- Harness: `Tests/Adversarial/` (fuzzers, regression tests, scaling bench), registered by
  `Tests/cmake/AdversarialTests.cmake` with the `adversarial` label: `ctest -L adversarial`.
- Fuzzer: `MuseStateFuzzTest --seed N --seeds K --steps 400 --keep-going [--trace]`.
- Replay a finding: `MuseStateFuzzTest --seed N --steps S --trace > run.trace`, then
  `python3 Tests/Adversarial/tools/extract_trace.py run.trace S steps.txt` (rewrites the temp-dir paths and id prefix),
  then `MuseStateFuzzTest --script steps.txt --bootstrap`. `--bootstrap` starts from the same project a seed starts
  from; leave it off for hand-written scripts. `--script` also accepts raw `STEP` lines.
- App under Xvfb: run with `AESTRA_MUSE_PORT=<port>`, authenticate with the token in
  `$XDG_RUNTIME_DIR/aestra/muse-<port>.token`, and drive edits over the Muse socket. Xvfb's GLX has no multisample
  or sRGB visuals (QA-009), so preload the test-only shim `Tests/Adversarial/tools/nomsaa.c`:
  `cc -shared -fPIC -o libnomsaa.so Tests/Adversarial/tools/nomsaa.c $(sdl2-config --cflags) -ldl`, then
  `LD_PRELOAD=$PWD/libnomsaa.so Aestra`.

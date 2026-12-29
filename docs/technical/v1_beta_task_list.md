# Aestra v1 Beta Task List (Near-Exhaustive)

Date: January 3, 2026

!!! note "The beta is out"
    The public beta came out on 25 December 2026, free for Windows and Linux: [download it](https://www.aestra.studio/download). This page is kept as history and is not a list of what is missing today.

This is the execution backlog for shipping **Aestra v1 Beta by December 2026**. It is intentionally biased toward **trust + finishability** over feature breadth.

## Current repo status (quick reality check)

Last updated: April 1, 2026. Keep this section in sync as we ship.

- **Project save/load**: `ProjectSerializer` implemented. Round-trip smoke test passing (`ProjectRoundTripTest`).
- **Autosave**: `AutosaveManager` in `AestraAudio/src/Core/AutosaveManager.cpp`. Tied to dirty state, crash-safe writes, recovery on startup.
- **Undo/redo fully wired for core UX**: `CommandHistory` integrated across all main clip/track/mixer operations.
  - Clip ops: add, remove, move (drag), split, trim, duplicate — all through commands.
  - Track ops: add track uses `CommandTransaction` with `CreateLaneCommand` + `AddChannelCommand`.
  - Mixer ops: volume, pan, mute, solo — all through commands.
  - `CommandTransaction` groups multi-step edits into single undo steps.
- **Recording (significantly less partial)**: armed tracks now capture on the live record path and commit takes on stop.
  - Working: `TransportBar` → `AestraContent` → `TrackManager::record()`, armed-track input capture only while transport is rolling, per-track live waveform preview during record, WAV take write, source registration, timeline lane insertion on stop, project-relative take folders when a project path exists, and per-track `R` right-click monitoring mode (`Arm Only` / `Arm + Monitor`).
  - Known gaps (still P0): monitoring-policy polish, multitrack/end-to-end reliability stress tests.

- **Timeline loop trust**: `Loop -> Project` now resolves a valid extent even on empty projects instead of requiring content before the preset behaves consistently.
- **Export/offline render**: `AudioExporter` fully rewritten — uses `AudioRenderer::renderBlock()`, proper duration from playlist, master output stage (DC block, soft clip, dither), File > Export Audio menu wired.

Completed since early January:

- Project roundtrip smoke test (`Tests/ProjectRoundTripTest.cpp`).
- Internal plugin persistence (units serialize plugin ID/state, restore on load).
- Internal plugin discovery (built-in plugins in normal scanner/manager path).
- Headless audible Arsenal proof (`RumbleArsenalAudibleTest`).
- Phase 2 undo/redo integration (all core UX actions use `CommandHistory`).
- Documentation overhaul (stale docs cleaned, AI references deferred, broken links fixed).
- CMakeLists updated with `CreateLaneCommand.cpp` and missing command headers.

## How to use this list

- Treat this as the source of truth for Beta scope.
- Each task should be implemented with a short test plan (manual + automated where feasible) and a rollback plan.
- Keep tasks small enough to ship continuously; merge work behind feature flags if needed.
- If a task jeopardizes stability or the schedule, demote/cut it rather than letting it block Beta.

## Priority definitions

- **P0 — Beta blocker**: must be done for a respected Beta.
- **P1 — Strongly recommended**: expected by users, but can slip if needed.
- **P2 — Nice to have**: only if time remains after P0/P1 are solid.

## Phase map (for sequencing)

- **Phase 1 (Jan–Mar 2026):** Foundation lock (refactor risk reduction, smoke tests, logging)
- **Phase 2 (Apr–Jun 2026):** Project + undo/redo + autosave/recovery
- **Phase 3 (Jul–Sep 2026):** Recording + export + stress tests
- **Phase 4 (Sep 2026):** Plugin decision gate (cut or minimal MVP)
- **Phase 5 (Oct–Nov 2026):** Hardening + freeze
- **Phase 6 (Dec 2026):** Beta release (installer, diagnostics, feedback loop)

---

## EPIC A — Program management + “Definition of Beta” (P0)

**Done means:** everyone can answer what’s in/out, and we have a stable weekly cadence that converges on shipping.

- [P0][A-001] Define a single Beta workflow statement (pattern-first electronic production) and keep it consistent across docs.
- [P0][A-002] Define Beta exit criteria (see EPIC K for test gates). Publish in a single place.
- [P0][A-003] Weekly triage ritual: severity definitions, owner assignment, and burndown.
- [P0][A-004] Q4 2026 feature freeze rule: no new subsystems, only fixes.
- [P0][A-005] “Cut list” policy: pre-approved features to cut if schedule slips (plugins UI embedding, AU support, deep audio editing, AI).

---

## EPIC B — Architectural risk reduction (Main.cpp blast radius) (P0)

**Goal:** reduce the probability that every change breaks everything.

**Done means:** major subsystems can be modified/tested in isolation; startup/audio/UI wiring is separated and readable.

- [P0][B-001] Split application bootstrap into modules (init, windowing, audio init, UI init, services).
- [P0][B-002] Introduce explicit app “lifecycle state” (startup, running, shutting down) to avoid partial-init bugs.
- [P0][B-003] Move global singletons behind a stable service locator / context object (minimal, not over-abstracted).
- [P0][B-004] Standardize threading model documentation (audio thread, UI thread, worker threads).
- [P0][B-005] Add compile-time + runtime checks for audio-thread constraints (no allocations/locks in callback where required).
- [P1][B-006] Add feature flags for risky subsystems (plugins, experimental renderers, etc.).

---

## EPIC C — Project loop reliability (create → edit → save → reopen → identical) (P0)

**Done means:** projects round-trip correctly, failures are non-destructive, and we have migration/versioning rules.

- [P0][C-001] Define project schema versioning policy (semantic version field + migration strategy).
- [P0][C-002] Implement non-destructive load: load into temporary structure; only commit if validation passes.
- [P0][C-003] Validate project files on load (required fields, type checks, ID uniqueness, bounds checks).
- [P0][C-004] Ensure referenced audio assets are handled safely (missing files, relink behavior, clear error messages).
- [P0][C-005] Dirty-state semantics: define what marks project dirty; ensure UI reflects unsaved changes.
- [P0][C-006] “Save As…” + template location rules (project folder conventions).
- [P0][C-007] Project path portability rules (relative paths within project folder; absolute allowed but flagged).
- [P0][C-008] Add a minimal project smoke test runner (headless if possible): create project, add clip, save, reload, compare.
- [P1][C-009] Project backup rotation on manual save (keep last N).
- [P1][C-010] Project import/export compatibility note (document what is stable for Beta).

---

## EPIC D — Autosave + crash recovery (P0)

**Done means:** a crash does not destroy work; recovery flow is predictable and safe.

- [P0][D-001] Implement autosave manager with “dirty” marking on edits (thread-safe, minimal overhead).
- [P0][D-002] Autosave file format/location spec (per-project autosave file(s), timestamped rotation).
- [P0][D-003] Recovery UX: on startup/open, detect autosave and offer recover/discard.
- [P0][D-004] Autosave is non-destructive (never overwrites the canonical project unless user confirms).
- [P0][D-005] Crash-safe writes: write to temp file then atomic rename/replace.
- [P1][D-006] Recovery log record (what was recovered, from when).

---

## EPIC E — Undo/redo that users can trust (P0)

**Done means:** core edits are undoable, atomic, deterministic, and survive common sequences.

- [x][P0][E-001] Define the canonical command model for core edits (clip ops, lane ops, pattern ops, mixer ops). ✅
  - Commands exist: `AddClip`, `RemoveClip`, `MoveClip`, `SplitClip`, `TrimClip`, `DuplicateClip`, `CreateLane`, `AddChannel`, `SetVolume`, `SetPan`, `SetMute`, `SetSolo`.
  - Header-only commands: `Set*Command`, `TrimClipCommand`, `DuplicateClipCommand`.
  - Multi-step via `CommandTransaction` and `MacroCommand`.
- [x][P0][E-002] Ensure command history is integrated across the main UX paths (not "some widgets"). ✅
  - `onClipDeleted` → `RemoveClipCommand`
  - `onSplitRequested` → `SplitClipCommand`
  - `splitSelectedClipAtPlayhead` → `SplitClipCommand`
  - `finishInstantClipDrag` → `MoveClipCommand` (captures original state, creates command on completion)
  - `cancelInstantClipDrag` → `MoveClipCommand` (reverts to original)
  - `addTrack` → `CommandTransaction` with `CreateLaneCommand` + `AddChannelCommand`
  - Keyboard undo/redo via `AestraWindowManager` (Ctrl+Z/Ctrl+Shift+Z)
  - HUD button undo/redo via `AestraApp` toolbar
- [x][P0][E-003] Transactions/atomic grouping: multi-step edits become a single undo step. ✅
  - `CommandTransaction` groups commands into single undo steps.
  - `CommandTransactionGuard` provides RAII batching.
  - `addTrack` uses transaction for atomic lane + channel creation.
- [P0][E-004] Undo/redo invalidation rules (e.g., when project is reloaded).
  - `CommandHistory::clear()` exists and is called on project load.
  - Remaining: ensure undo stack is cleared explicitly on project open/new.
- [P0][E-005] Test plan: scripted sequences of edits + undo/redo replay producing identical state.
  - `Tests/Commands/CommandHistoryTest.cpp` covers basic stack behavior.
  - Remaining: integration test for multi-step sequences.
- [P1][E-006] Merge/squash trivial operations (drag moves) to avoid 500-step histories.
  - `updateInstantClipDrag` performs live model updates during drag.
  - `finishInstantClipDrag` captures final position and creates one undoable command for the whole drag.
  - This effectively squashes drag moves into one undo step ✅ (implicit via finish-on-mouseup).

---

## EPIC F — Core editing workflow (clips, lanes, patterns) (P0)

**Done means:** users can actually arrange a track with reliable basic editing.

- [P0][F-001] Clip hit testing correctness (selection is reliable at all zoom levels).
- [x][P0][F-002] Move/drag clips with snapping (grid snap on/off, appropriate rounding). ✅
  - `startInstantClipDrag`/`updateInstantClipDrag`/`finishInstantClipDrag` with `MoveClipCommand`.
  - `snapBeatToGrid` handles snapping.
- [x][P0][F-003] Duplicate workflow (copy/paste and/or alt-drag). ✅
  - `DuplicateClipCommand` exists and is wired.
- [x][P0][F-004] Split clips reliably at playhead/cursor; undoable. ✅
  - `onSplitRequested` and `splitSelectedClipAtPlayhead` both use `SplitClipCommand`.
- [x][P0][F-005] Trim clip edges; undoable. ✅
  - `TrimClipCommand` exists and is wired.
- [P0][F-006] Multi-select (range select and ctrl-select); bulk operations.
- [x][P0][F-007] Delete behavior (safe; can't delete "invisibly"; undoable). ✅
  - `onClipDeleted` uses `RemoveClipCommand`.
- [P0][F-008] Pattern/playlist loop mechanics: predictable looping, clip repetition, and timeline alignment.
- [P1][F-009] Basic fades (optional, if already supported in engine) or at minimum click-free trimming.
- [P1][F-010] Basic clip gain control (per-clip gain) and normalization option (non-destructive).

---

## EPIC G — Mixing essentials (P0)

**Done means:** basic per-track/per-lane mix controls exist and export matches playback.

- `[x][P0][G-001]` Per-lane/per-track volume wired to the mixer fader and the graph (PR #767). ✅
- `[x][P0][G-002]` Pan control on strips; single-store pan staging (#767). ✅
- `[x][P0][G-003]` Mute/solo precedence enforced in the render graph (solo overrides mute) (#765). ✅
- `[x][P0][G-004]` Master fader (continuous slot) + safety limiter with cubic-Hermite knee (v0.6.0). ✅
- `[x][P0][G-005]` Stable peak/RMS metering with smoothing; K-weight true-peak (v0.6.0). ✅
- `[x][P1][G-006]` Track naming and palette color persist across save/load (#767). ✅
- `[P1][G-007]` Basic routing policy documented (even if it’s “no sends for Beta”).
- `[x][P0][G-008]` Routing command seam: main output, subgroup output, FX sends, sidechain-only sends, pre/post fader, stable send IDs (#765). ✅
- `[x][P0][G-009]` UIRoutingMap mini-matrix shows destinations, master-send state, send mode, sidechain-only (#765). ✅
- `[x][P0][G-010]` Mutation-time cycle rejection and duplicate-route detection in the routing command seam (#765). ✅
- `[P0][G-011]` Solo/mute/cue semantics locked: define solo-in-place vs cue behavior and keep it consistent through groups, returns, sends, and sidechain paths.
- `[P0][G-012]` PDC for routing graph: sends, buses, sidechains, master FX, recording, and export all remain aligned under high-latency plugins.
  - Status: per-edge compensation + master-FX latency in the PDC graph done (PRs #730, #769); export parity proven by RealtimeExportParityTest. Recording-path alignment still pending.
- `[P0][G-013]` Internal print/export respects routing: bus print, internal recording, stem export, and project reopen all preserve the same routing graph and audible result.
- `[P1][G-014]` Mono/stereo routing discipline: mono sources, stereo tracks, returns, panning, polarity, and collapse/summing behave predictably even if full multichannel routing is deferred.
- `[P1][G-015]` One-click routing actions: create bus from selection, create FX return, route selected to bus only, and sidechain selected to target.
- `[P1][G-016]` Routing templates/presets for common workflows (drum bus, vocal FX return, parallel compression bus, cue/headphone bus).
- `[P0][G-017]` Route-state serialization tests: save, reopen, render, and reopen on another machine without route corruption.

### Routing Release Bar

Routing is not done when it exists in code. It is done when normal mix decisions are fast and invisible:

- Route multiple drum tracks into a drum bus, then bus to master.
- Create a reverb return and send several tracks to it.
- Feed a compressor sidechain without also making that send audible.
- Disable a track's master send and route it only to a subgroup.
- Solo a track and still get the intended return/sidechain behavior.
- Add a high-latency plugin anywhere in the graph and keep playback, record, and render aligned.
- Print a bus to audio.
- Reopen the project and get the exact same graph back.

### Routing Non-Goals For Beta

Do not block v1 Beta on:

- full arbitrary graph-editing UI
- surround / Atmos / ambisonics
- per-send FX chains
- REAPER-style high-channel-count arbitrary internal routing
- complex hardware insert calibration wizards

### Routing Notes

- Favor a routing model that is simpler to understand and harder to break over maximum theoretical flexibility.
- Excellent mono/stereo routing plus buses, sends, sidechain, alt outputs, and trustworthy export matters more than deep multichannel graphs for Beta.

### Routing Trust Status

- `[x][P0][G-013a]` Render/export trust
  - Offline full-song export parity now has explicit regression coverage for:
    - baseline render parity
    - audible send routing parity
    - sidechain-compressed routing parity
  - Stem/bus-print coverage remains tracked under internal print/export trust, not full-song export parity.
- `[x][P0][G-011a]` Solo/mute semantics through routed graphs
  - Solo now propagates through audible and sidechain routing dependencies instead of muting routed graphs incorrectly.
  - Source tracks needed for bus/feed/sidechain behavior keep processing without leaking unintended direct output.
- `[x][P0][G-010a]` Feedback/illegal-route protection
  - Duplicate audible-route warning exists.
  - Self-routes and multi-track routing cycles are now filtered from destination pickers and blocked at the model layer.
- `[x][P0][G-017a]` Route-state trust tests
  - Save/load persistence is real.
  - Project round-trip regression now proves main-output rerouting, audible sends, pre/post tap, and sidechain-only sends survive save + reopen for both canonical save and autosave paths.
- `[x][P1][G-009a]` Strip-level route visibility
  - compact strip summaries now surface route truth (`Bus T2`, `Snd T2`, `SC T2`, `S+N`, `SC+N`) without falling back to inspector-length subtitles
  - Compact strip markers exist (`Bus`, `Send`, `+N`, `SC`).
  - Final visibility polish still remains.
- `[~][P1][G-014a]` Sidechain consumer breadth
  - built-in compressor path is complete and live-proofed
  - VST3 live instances now report real input bus counts so sidechain-capable inserts can be recognized honestly
  - CLAP-side capability discovery is still deferred
  - Built-in `Aestra Comp` now consumes real sidechain sends with live GR proof.
  - Broader third-party/plugin capability coverage still remains.

---

## EPIC H — Transport + timing (tempo/metronome/latency semantics) (P0)

**Done means:** the DAW’s timing is credible; tempo is not hardcoded; recording/playback aligns.

- [P0][H-001] Tempo control UI + internal tempo source is authoritative.
- [P0][H-002] Time signature representation (even if Beta is limited to 4/4, be explicit).
- [P0][H-003] Metronome (playback + recording), with gain control.
- [P0][H-004] Pre-roll count-in option for recording.
- [P0][H-005] Loop region UX (set loop in/out, toggle loop).
- [P1][H-006] Tap tempo (optional).

---

## EPIC I — Recording reliability (P0)

**Done means:** users can record takes without losing audio, and recorded items land correctly.

- `[~][P0][I-001]` Input device selection UX (per project/global policy).
  - Global settings page now exposes separate input-device selection and switches the live engine input device.
  - Startup now prefers saved device selections and avoids monitor/loopback-style fallback inputs where possible.
  - Remaining gap: clarify project-vs-global persistence policy and validate failure cases on real hardware.
- `[~][P0][I-002]` Track/lane arming + clear armed state UI.
  - Mixer and playlist track arming now both drive the real channel armed state used by recording capture.
  - Live waveform capture preview is now tied to those armed tracks during record.
  - Record start now only opens a capture session when at least one lane is actually armed, so transport record-arm alone does not silently trigger count-in/capture behavior.
  - Remaining gap: unify arm affordances across all recording entry points and validate multitrack behavior on real sessions.
- `[~][P0][I-003]` Monitoring policy (software monitoring on/off; avoid feedback).
  - New channels now default monitoring to off, so record-arm no longer implies live input monitor by default.
  - Track `R` right-click now exposes explicit `Arm Only` / `Arm + Monitor` modes, and the mixer `I/O` tab shows live input diagnostics before record.
  - Remaining gap: validate monitor-mode behavior under multitrack/count-in sessions and real device changes.
- `[~][P0][I-004]` Record start/stop correctness (file handles, buffer flushing, no truncated files).
  - Record-arm no longer captures while stopped; capture starts when transport rolls and finalizes on stop/pause.
  - Count-in now delays capture until the target beat instead of writing preroll, and only engages when transport record is armed and at least one track is armed.
  - Current take commit writes a float WAV per armed track and places it into the playlist.
  - New default capture mode is `Auto`, which downmixes available hardware inputs instead of assuming `Input 1`.
- `[~][P0][I-005]` File naming + storage rules (inside project folder, stable relink).
  - Current rule writes takes to a `Recordings/` folder beside the active project path when one exists; otherwise it falls back to `~/Documents/Aestra/Recordings/`.
  - Remaining gap: persist fully explicit project save/load rules and relink semantics.
- `[~][P0][I-006]` Recorded clip placement alignment (latency semantics documented; consistent result).
  - Recorded takes are inserted at the capture start beat on the armed lane.
  - Recorded takes now also apply a conservative auto-attenuation based on captured peak so hot input does not re-enter the arrangement at unity blast level.
  - Recorded mono takes are duplicated to stereo on commit so they follow the existing arrangement playback path safely.
  - Recorded takes also remove DC offset and rein in over-hot captured peaks before clip creation.
  - Remaining gap: document/validate latency compensation semantics on real hardware.
- [P0][I-007] Recording stress test: many takes, long takes, disk under load.
- [P1][I-008] Basic punch-in/out (optional; only if stable).

---

## EPIC J — Export / offline render that matches playback (P0)

**Done means:** users can finish a track and trust the output.

- [x][P0][J-001] Define render scope: full song vs loop region, tail handling. ✅
  - `RenderScope::FullSong`, `RenderScope::LoopRegion`, `RenderScope::Selection`
  - Tail seconds configurable, converted to beats for render loop
- [x][P0][J-002] Implement offline render/bounce pipeline. ✅
  - `AudioExporter` rewritten to use `AudioRenderer::renderBlock()` (same path as `bounceRangeToWav()`)
  - Position advances correctly between blocks
  - Duration computed from `PlaylistModel::getTotalDurationBeats()`
- [x][P0][J-003] Ensure export uses the same signal path as realtime playback. ✅
  - `AudioRenderer::renderBlock()` + `processArsenalUnits()` for master-routed units
  - Master output stage: DC blocking, soft clipping, TPDF dither for PCM
- [x][P0][J-004] Render to WAV (minimum). Sample rate/bit depth selection policy. ✅
  - 16-bit PCM, 24-bit PCM (32-bit containers), 32-bit IEEE float
  - Sample rate configurable (defaults to engine sample rate)
- [P0][J-005] Dither policy (if 16-bit is supported) or explicitly omit for Beta.
  - TPDF dither applied for PCM output (16-bit and 24-bit), disabled for float
  - Deterministic seed for reproducibility
- [P0][J-006] Render verification tests: compare realtime capture vs offline render (within tolerance).
- [P1][J-007] Render progress UI + cancel.
  - Progress callback wired; cancel check supported
  - File > Export Audio menu logs progress; no visual progress dialog yet

---

## EPIC K — Audio device resilience + dropout strategy (P0)

**Done means:** device changes and underruns don’t hard-crash the app; failures degrade gracefully.

- [P0][K-001] Underrun detection + reporting (counters + logs + user-visible indicator).
- [P0][K-002] Device disconnect handling (USB interface unplug, default device change).
- [P0][K-003] Graceful fallback policy (exclusive → shared → fallback backend → dummy).
- [P0][K-004] Audio thread safety audits (no locks, no allocations in RT path).
- [P0][K-005] Soak tests: 30–60 minute playback under load, repeated start/stop.
- [P1][K-006] Latency reporting (input/output reported to UI).

---

## EPIC L — UI responsiveness + workflow ergonomics (P0)

**Done means:** UI does not stutter under audio load; common actions are fast.

- [P0][L-001] Performance budgets (audio callback time, UI frame time) and metrics tracking.
- [P0][L-002] Input latency: fix “click stutter” and high-frequency UI events.
- [P0][L-003] Keyboard shortcuts for the supported workflow (transport, split, delete, duplicate, undo/redo).
- [P0][L-004] Context menus for core objects (clips/tracks) with minimal, reliable actions.
- [P0][L-005] Selection model consistency (one mental model across timeline/pattern UI).
- [P1][L-006] Onboarding flow (open project, import sample, place clip, export) surfaced in-app or in docs.

---

## EPIC M — Plugin decision gate (Sep 2026) (P0 decision)

**Goal:** decide a stable Beta posture: **no plugins** or **minimal plugins**.

**Done means:** a single, explicit decision with clear constraints.

Option A (recommended if stability is threatened):

- [P0][M-A01] Beta ships with no third-party plugins.
- [P0][M-A02] Internal Arsenal instrument/effect set is stable enough to finish tracks.

Option B (only if robust):

- [P0][M-B01] Scanner is hardened (timeouts/watchdog; no UI lockups).
- [P0][M-B02] Plugins can process audio in the graph.
- [P0][M-B03] Basic parameter control list is usable; automation can be postponed unless already stable.
- [P0][M-B04] Crash containment strategy documented (blacklist, safe mode, recovery on crash).
- [P1][M-B05] Plugin UI embedding only if it is stable; otherwise parameter-only UI.

Hard rule:

- If plugin support increases crash rate or breaks determinism, cut it for Beta.

---

## EPIC N — Testing + QA gates (P0)

**Done means:** we have repeatable ways to catch regressions before users do.

- [P0][N-001] Define Beta test matrix (hardware devices, sample rates, buffer sizes).
- [P0][N-002] Add automated smoke tests where feasible (project save/load roundtrip, command history replay).
- [P0][N-003] Add long-run soak tests (manual protocol is acceptable if automated is hard).
- [P0][N-004] Crash repro template + log collection instructions.
- [P0][N-005] “Golden session” test projects stored in repo or as downloadable fixtures (small, legal).

---

## EPIC O — Build, packaging, and release readiness (P0)

**Done means:** we can produce a signed Windows build, with basic installer, and users can report problems.

- [P0][O-001] One-command Windows release build instructions are correct and current.
- [P0][O-002] Create a basic installer pipeline (Inno Setup exists; ensure it’s wired and reproducible).
- [P0][O-003] App versioning policy (semantic versions, build metadata).
- [P0][O-004] Crash log collection strategy (local logs + optional opt-in upload if policy allows).
- [P0][O-005] “Safe mode” startup option (disable risky subsystems like plugins).
- [P1][O-006] Auto-update is out for Beta unless trivial; document manual update path.

---

## EPIC P — Documentation for Beta users (P0)

**Done means:** users can finish a track and provide actionable bug reports.

- [P0][P-001] “Finish a track in Aestra” guide (the supported workflow).
- [P0][P-002] Troubleshooting: audio device setup, buffer size guidance, known limitations.
- [P0][P-003] Crash/reporting guide (where logs are, what to attach).
- [P1][P-004] Shortcuts reference sheet.

---

## EPIC Q — Compliance, licensing, and third-party notices (P0)

**Done means:** the release is legally/operationally safe to distribute.

- [P0][Q-001] Confirm third-party license attributions are complete (NOTICE / LICENSING.md).
- [P0][Q-002] Confirm plugin SDK licensing constraints are respected (VST3, CLAP).
- [P0][Q-003] Ensure installer bundles the right notices.

---

## EPIC R — Things explicitly out of scope for v1 Beta (guardrails)

These are common “project killers” if we accidentally accept them into the Beta scope.

- [R-001] Collaboration/cloud sync/CRDT features.
- [R-002] Multi-backend renderer migration (Vulkan/Metal/D3D12). Keep renderer stable for Beta.
- [R-003] AI features.
- [R-004] Deep audio editing suite (spectral editor, advanced warping, full comping workflows).
- [R-005] Full multi-platform packaging (Linux/macOS) unless a contributor owns it end-to-end.

---

## Suggested next step (this week)

If we start immediately, the best first slice is:

1) EPIC B (reduce blast radius) + EPIC C (project roundtrip smoke test)
2) instrument logging/diagnostics enough that failures are actionable

That creates the foundation to implement everything else without drowning in regressions.

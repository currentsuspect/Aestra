# RELEASES.md — Aestra Release History and Tag Inventory

This file tracks the current tag inventory, milestone history, and release status.
AGENTS.md references this file for versioning policy (Section 27).

---

## Version Scheme

```text
v0.MINOR.PATCH-alpha    — active development
v0.MINOR.PATCH-beta.N   — public beta (current phase)
v1.0.0                  — initial public release
```

---

## Tag Inventory

| Tag                  | Status    | Date       | Notes                                     |
| -------------------- | --------- | ---------- | ----------------------------------------- |
| `v0.1.0-foundation`  | Keep      | 2025-10-26 | Historical engine foundation              |
| `v0.1.0-alpha`       | Deleted   | —          | Redundant with foundation tag             |
| `v1.0.0`             | Deleted   | —          | Premature — do not recreate until release |
| `v0.4.0-alpha`       | Superseded | 2026-05-20 | Hardening milestone: security audit, audio quality session, repo hygiene mega-pass |
| `v0.5.0-alpha`       | Superseded | 2026-05-23 | Takes system, CLAP parameters, audio quality, CI hardening, 11 PRs merged |
| `v0.6.0-alpha`       | Superseded | 2026-05-29 | Security & RT hardening, plugin host crash resilience, callback-safety architecture, 26 PRs merged |
| `v0.7.0-alpha`       | Superseded | 2026-08-16 | Routing & automation correctness, Master plugin host, PDC master latency, piano-roll workflow, reliability gates, 338 PRs merged |
| `v0.7.1-alpha`       | Superseded | 2026-09-12 | Trust Sprint: pattern-edit rescheduling, stop-at-zero, recording latency compensation, missing-asset relink, compile-time RT checking, one feature by design (fit-to-N bars), 162 commits since v0.7.0 |
| `v0.8.0-alpha`       | Superseded | 2026-10-11 | Automation clips and an authoring surface, Bounce in Place, stems export, panel Docked/Floating and Contextual/Keep Open, compact PCM sources (-43% audio memory in a 12-track session), UI tests that fail CI, 39 scoped items |
| `v0.8.1-alpha`       | Superseded | 2026-10-19 | The revamp: the Arsenal as a rack you play, a meters-first mixer, the routing graph, Audition, Versions, the v0.8.1 look, 88 PRs merged |
| `v0.8.2-alpha`       | Superseded | 2026-10-31 | Plugins in the sandbox with their own windows on Linux and Windows, FLAC and MP3 export, in-app updates, the whole piano roll and Arsenal through Muse, and the everyday fixes, 106 merges |
| `v0.8.3-alpha`       | Superseded | 2026-12-05 | The Ink look in dark and light, presets in every built-in plugin, the EQ and the Verb rebuilt, Rumble's own screen, comping and loop record, a calmer piano roll that knows your harmony, and the polish pass, about 160 merges |
| `v0.9.0-beta.1`      | Superseded | 2026-12-25 | Aestra 0.9 Beta, the first public beta: first-run card, demo song, undo inside plugins, one selection, crash recovery, over 90 merges. Built from `91d6631`; no tag yet |
| `v0.9.0-beta.2`      | Current   | 2026-12-28 | The first round of fixes: plugins in tune, notes and Punch recording, four timeline tools, loops that follow the tempo, Collect and save, sound on Windows without ASIO, 54 merges. Built from `8149aee`; no tag yet |

---

## Milestone History

### v0.9.0-beta.2: The first round of fixes (Dec 2026)

54 merges, three days after the first beta. Plugins play in tune and stay up, Aestra has sound on Windows without an ASIO driver, and opening another song no longer freezes it. Also new: recording notes, Punch, four timeline tools, loops that follow the song's tempo, automation from a right-click, and Collect and save. The full list is in `CHANGELOG.md`.

### v0.9.0-beta.1: Aestra 0.9 Beta (Dec 2026)

The first public beta (FD-109, FD-113). Finish what is there, make it safe to use, and make the first five minutes easy. Fixes follow as beta.2, beta.3 and so on, then 0.9.0. The full list is in `CHANGELOG.md`.

### v0.8.3-alpha — The Ink look, presets, Rumble, and the instrument polish (Dec 2026)

About 160 merges since v0.8.2-alpha. The last cut before the public beta.

**The look** — Ink is the new default theme in dark and light, and the design spec runs across the app from one kit. A new app icon from the official mark. Switches slide, menus pop with icons, and in dark the timeline canvas is a warm charcoal instead of black.

**Plugins** — Every built-in plugin has presets, with factory sets, project presets, A/B compare and browsing by audition. The EQ and the Verb are rebuilt as drawn in their mock. The plugin finder is Palette. Sandboxed plugins are steadier: A/B no longer crashes CLAP plugins, offline renders wait for them, and the host says why an editor did not open. Scanning moved into the helper process, saving about 71 MB at idle.

**Rumble, sounds and harmony** — Rumble has its own screen and keeps "Your 808s". Aestra knows each sound's role and can give a role a Drum Bus in one step. Key detection on audio and one KEY module with global transpose. The piano roll gained its frame, smart snap and a chord ruler, then got calmer: other patterns hidden until asked for, the row strip only while you drag, chord names that follow the zoom. MIDI import and export.

**Recording and the timeline** — Comping with swipe-to-comp, loop record and in-monitors. Crossfades when a clip lands on another. (Track Freeze was listed here by mistake: the engine can do it, but this version has no button for it.) See `CHANGELOG.md` for the full list.

### v0.8.2-alpha — Plugins in the sandbox, export formats, the everyday fixes (Oct 2026)

106 merges since v0.8.1-alpha, cut by FD-64 once every v0.8.2 item was in. Third-party plugins became usable in earnest, export gained formats, Aestra learned to update itself, and an overnight sweep of the issue list fixed what got in the way of making music.

**Plugins** — VST3 and CLAP run in the sandbox with their own editor windows on Linux and Windows, with parameters and automation through it. Plugins know the song's tempo, time signature and playhead. Dropouts in the sandbox are gone, a missed deadline snaps back into time, and lookahead plugins stay aligned. Every plugin Aestra makes is free.

**Export, files and updates** — FLAC and MP3 export beside WAV, from a simpler Export window. Save a copy. Sampler settings and projects from older versions reopen as they were saved. Aestra checks for, downloads and installs signed updates.

**Editing and the timeline** — Preview in the Sample and Audio Clip editors, FL-style Duplicate in the piano roll, the Arsenal pattern menu, a timeline toolbar, clips in their track's colour, automation lanes under their own track, untouched tracks folded into one row.

**Fixes worth naming** — Exporting right after playing a pattern rendered silence; it renders the song. The Arsenal opened an empty Pattern 1; it opens the pattern with notes. MIDI keyboards plugged in after launch now play. Project load no longer hangs on a damaged file, and the logger no longer loses lines from busy threads.

**Muse** — The piano roll and the Arsenal are fully reachable by agents (bulk notes, duplicate, chance and ratchet, pattern rename and delete), and the socket and `muse-agent` are hardened (bounded queues, strict parsing, retry with backoff, a time budget).

**Known gaps, carried openly** — Moved to v0.8.3: the new piano roll (FD-63), presets, in-app documentation, Audition part 2 and Versions compare. Plugin windows and the updater on Windows and macOS are compiled and tested in CI but not yet on a real machine of each. See `CHANGELOG.md`.

### v0.8.1-alpha — The revamp (Oct 2026)

88 PRs since v0.8.0-alpha. The surfaces a producer spends the most time in are rebuilt rather than extended. Scope was closed by FD-51: what was built ships, and the rest moved to v0.8.2 by name.

**Arsenal** — A rack you play: grouped unit rows with output pills, patterns as one-click scenes, step lanes with swing, chance and ratchets. An empty Arsenal loads a kit from a folder; a row steps through its folder's sounds without stopping playback. Place in timeline puts the pattern in the song. Hits are scheduled a quarter second ahead, so a slow frame no longer drops them.

**Mixer and routing** — Meters first: strips grouped by output, three densities, a navigator, and a master that reads integrated and short-term loudness, true peak and correlation. The routing graph draws only custom routes, traces a selected channel's chain, patches by drag and refuses loops.

**Audition and Versions** — Audition is a hub for listening: a mix and a reference play together, level-matched, with tonal, dynamics, stereo and section views. Versions replaces the History and Takes lists with a branch timeline, version bounces, bringing tracks over from another version, and a crash-recovery card.

**Fixes worth naming** — A project opens at its own tempo (it played at 120). Panel buttons bring a covered panel forward. New and Open ask about unsaved work. The startup log names the real version (it said v0.1.0 on every release).

**Known gaps, carried openly** — Moved to v0.8.2 by FD-51: presets, in-app documentation, the piano roll, Settings/Export and timeline looks, Audition part 2 and Versions compare. Bouncing a version blocks the window while it renders. The real-screen pass on the 1366x768 laptop covered the Arsenal and the panels; the rest was seen on a virtual display and in tests. A 4 GB / 2-core stress run held memory (12 four-minute tracks peaked at 1171 MB, down from 1783) with no xruns or missed hits. See `CHANGELOG.md`.

### v0.8.0-alpha — Automation, Clips and Export (Oct 2026)

All 39 scoped items landed. The milestone's story is that the parts of the app a producer touches every day are now first-class: automation is authored, undone and saved like a clip, a clip can be bounced, fitted and faded from the clip itself, export writes stems, and the UI half of the app can fail a build.

**Automation** — Any curve (volume, pan, a plugin parameter) is editable, every edit is one undo step, points snap to the grid, tension is audible behind a versioned project-format migration (v4), and automation clips move, copy, split and delete as objects.

**Clips** — Fit-to-bars suggests the five musical lengths and says what each does; Bounce in Place bakes a track's effects into a clip (fader and pan stay live, effect tails are cut, instrument tracks are refused); fades are draggable on the timeline; left-trimmed MIDI clips play where they are drawn.

**Mixing, plugins, export** — Insert slots grow past ten (to 64); plugin-parameter automation has a render-thread contract any plugin format can satisfy; the plugin browser remembers recent plugins; every panel can be Docked or Floating and Contextual or Keep Open; stems export one file per sounding track plus the master; the export window is rebuilt on the app's own controls.

**Memory (the 4 GB laptop)** — 16- and 24-bit PCM sources are kept as PCM (bit-identical output), imports decode off the UI thread, and the anti-alias copy of higher-rate files is streamed and made only for played sources. `scripts/aestra-4gb.sh` runs Aestra under a 4 GB, 2-core cap for performance work.

**Trust infrastructure** — UI scenarios, UI architectural guards and a budget gate fail CI; placeholders were deleted rather than shipped.

**Known gaps, carried openly** — Several features are covered by tests that drive the real code but were not clicked through in the running app (Bounce in Place, automation clips, the export window, the panel menus, the eleventh insert row). VST3/CLAP parameter automation still needs a host adapter. An idle timeline costs about 12 ms per frame on the target laptop. Presets and in-app documentation are deferred to v0.8.1. See `CHANGELOG.md`.

### v0.7.1-alpha — Trust Sprint (Sep 2026)

162 commits since v0.7.0-alpha. Reliability is the feature: the milestone carried exactly one new capability by design (FD-13), and everything else removes a reason a first session ends badly.

**The reported seam** — nine founder-reported bugs the week before the sprint were one family: the UI said one thing and the engine did another. Pattern edits now reach playback (split, delete, mute, solo, undo and drop all reschedule); a single stop lands the playhead at zero; recording is placed with device latency compensated and the capture stamped from the engine frame.

**Losing work is harder** — a project whose audio has moved opens with a relink dialog instead of failing quietly, and recovery no longer returns every track twice.

**The one feature** — fit audio clip to N bars, varispeed tempo-fit riding the existing ratio pipe. No new DSP, no format change.

**Trust infrastructure** — `AESTRA_RT_NONBLOCKING` makes allocation, locks and throws on an annotated real-time path a build error rather than a review note, enforced in CI; `reportRealtimeMisuse` is now the only RT reporting call, replacing a split surface that reported "clean" for thread state it never observed; engine ownership is documented and no singleton accessor survives.

**Known gaps, carried openly** — the intermittent resize failure (P0) has no reliable reproduction and stays open rather than being silently closed. Automation *authoring* remains parked for v0.8.0; the backend machinery exists, the interaction does not.

### v0.7.0-alpha — Routing, Automation & Hosting Milestone (Aug 2026)

338 PRs merged (#624–#775). The milestone's story is coherence: routing and gain staging are correct end to end, automation lanes are actually automatable, the Master channel is a real plugin host whose latency sits in the compensation graph, and the piano roll grew from an editor into a workflow.

**Routing & Mixing** — Unity gain law across live, export, isolated bounce, audition, and monitoring; single-store fader/pan; routing command seam with cycle rejection and stable send IDs; Master as a plugin host with chain latency in the PDC graph; master clips obey the live solo gate (isolation contract pinned both ways).

**Automation** — Instance-identity contract (curves follow the plugin, not the slot); automatable empty lanes; demo automation removed from default and saved projects.

**Piano Roll** — Subdivision, proportional stretching, chord-aware strokes, harmony persistence, contextual editor.

**UI** — Design constitution pass; Audio Clip editor pitching/trim/waveform/resize; timeline geometry authority.

**Reliability** — Security/durability/realtime contract lanes CI-authoritative; decision-citation and test-contract gates; plugin hosting compiled in CI, Windows plugins sandboxed; four review rounds (20 findings) on the triage branch; undici CVEs cleaned.

**PRs merged** — #624–#775 (338 PRs).

### v0.6.0-alpha — Security & RT Hardening (May 2026)

**Security** — Take snapshot path traversal guards, plugin ID shadowing prevention, premium lease hardening, CLAP SIGPIPE guard, nightly token permissions.

**RT Safety** — Waveform callback lifetime, bounded preview decodes, mixer state clamping, master limiter reshaped to cubic Hermite knee, ARM64 denormals guarded.

**Plugin Hosting** — VST3 crash handling hardened, non-finite output quarantine, effect-chain fault state ownership.

**Callback Safety** — Triple-buffer EngineState, double-buffered routing snapshot, PDC edge ownership, TSan CI.

**Serialization** — Pattern restore, BPM sync, migration roundtrip proven.

**CI/Build** — LSan advisory job, GitHub Pages deploy toggle renamed to `DISABLE_GITHUB_PAGES`.

**PRs merged** — #308, #310–#312, #331–#335, #337–#347, #350, #358, #360, #365, #367–#368 (26 PRs).

### v0.5.0-alpha — Feature & CI Milestone (May 2026)

**Takes system** — Multi-take recording with manifest, snapshots, transactional switching, path traversal guards, and UI integration.

**CLAP parameter support** — ClapParamInfo, ClapPluginParams structs, CLAP core constant definitions, null paramsExt fix.

**Audio quality** — K-weight race fix, ARM64 denormals, send gain smoother coefficient fix, audition queue deadlock fix, autosave atomic rename.

**CI hardening** — Removed jwlawson/actions-setup-cmake@v2 from all jobs, system cmake, DelayLine off-by-one fix (Capacity+1 buffer), Windows path separator fix, 13 tests registered, platform guards.

**PRs merged** — #291-#305 (11 PRs), develop→main merge (#304, 51 commits).

### v0.4.0-alpha — Hardening Milestone (May 2026)

**Security audit** — 11 findings, 8 fixed (project load hardening, crash recovery, archive extraction), 3 deferred with justification.

**Audio quality** — BS.1770 K-weighting, TPDF dither, export quantization fix, denormal protection, Boost removal.

**RT safety** — Lock-free GC flush, SPSC retirement, effect chain snapshot race fix, fadeOutActive atomic, EngineSupervisor, RTGuard, AsyncCleanupManager.

**CI/CD** — Nightly builds with ASan/UBSan, versioning/tagging policy, macOS test exclusions, CodeRabbit review fixes.

**Project infrastructure** — 69 issues opened with full taxonomy, GitHub Projects board with 5 sprints through December beta.

**Known P0 beta-blockers** — OOP plugin parameters no-ops (#238), autosave data race (#239), routing bugs (#240-#243), CLAP MIDI unimplemented (#244).

### v0.1.0-foundation — Engine Foundation (Oct 2025)

- Initial engine architecture
- Core audio pipeline
- Basic plugin hosting

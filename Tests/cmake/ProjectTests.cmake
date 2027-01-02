# =============================================================================
# Project Tests — clips, lanes, drag/drop and project dirty state.
# =============================================================================
#
# Split out of Tests/CMakeLists.txt so parallel branches stop colliding (#635),
# following the pattern #614 established for Commands tests. Every new target in
# this area used to be appended at the same line, so two independent PRs adding
# unrelated tests conflicted on it — and because develop dismisses stale
# approvals on ANY new commit, each trivial "keep both blocks" resolution cost a
# full review cycle.
#
# WHEN ADDING A TEST: append it at the END of this file. This fragment is
# append-only, so branches adding to different fragments never touch the same
# lines. Resist inserting next to a target your test merely resembles — that
# recreates the shared insertion point this split removed.
# =============================================================================

# Drop-as-one-undo-step regression test (#551)
add_executable(DropTransactionTest AestraAudio/DropTransactionTest.cpp)
target_link_libraries(DropTransactionTest PRIVATE AestraAudioCore)
target_include_directories(DropTransactionTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME DropTransactionTest COMMAND DropTransactionTest)
set_tests_properties(DropTransactionTest PROPERTIES LABELS "audio;commands;project;contract:application")

# Cancelled-drag history regression test (#551)
add_executable(CancelledDragHistoryTest AestraAudio/CancelledDragHistoryTest.cpp)
target_link_libraries(CancelledDragHistoryTest PRIVATE AestraAudioCore)
target_include_directories(CancelledDragHistoryTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME CancelledDragHistoryTest COMMAND CancelledDragHistoryTest)
set_tests_properties(CancelledDragHistoryTest PROPERTIES LABELS "audio;commands;project;contract:application")

# Project dirty-state integrity regression test (#551)
add_executable(ProjectDirtyStateTest AestraAudio/ProjectDirtyStateTest.cpp)
target_link_libraries(ProjectDirtyStateTest PRIVATE AestraAudioCore)
target_include_directories(ProjectDirtyStateTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME ProjectDirtyStateTest COMMAND ProjectDirtyStateTest)
set_tests_properties(ProjectDirtyStateTest PROPERTIES LABELS "audio;commands;project;contract:durability")

# Audio clip instance gain, pan, and fade rendering regression test
add_executable(AudioClipInstanceRenderTest AestraAudio/AudioClipInstanceRenderTest.cpp)
target_link_libraries(AudioClipInstanceRenderTest PRIVATE AestraAudioCore)
target_include_directories(AudioClipInstanceRenderTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AudioClipInstanceRenderTest COMMAND AudioClipInstanceRenderTest)
set_tests_properties(AudioClipInstanceRenderTest PROPERTIES LABELS "audio;routing;contract:audio")

# Project-format compatibility policy: migration completeness, observable
# outcomes, historical fixtures, and non-destructive unsupported-version loads.
add_executable(ProjectCompatibilityPolicyTest
    Integration/ProjectCompatibilityPolicyTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
)
target_link_libraries(ProjectCompatibilityPolicyTest PRIVATE AestraAudio)
target_include_directories(ProjectCompatibilityPolicyTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/DSP
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Playback
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/IO
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Drivers
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Commands
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Headless
    ${CMAKE_SOURCE_DIR}/AestraCore/include
    ${CMAKE_SOURCE_DIR}/Source
)
target_compile_definitions(ProjectCompatibilityPolicyTest PRIVATE
    AESTRA_PROJECT_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/ProjectFormat"
)
add_test(NAME ProjectCompatibilityPolicyTest COMMAND ProjectCompatibilityPolicyTest)
set_tests_properties(ProjectCompatibilityPolicyTest PROPERTIES
    LABELS "integration;serialization;migration;compatibility;contract:durability"
)

# Source/ has no linkable application-layer target (#666), so this narrow
# source guard keeps the load lifecycle call site from reverting to an
# unconditional clean until the application layer can have a behavioral test.
add_test(
    NAME ProjectMigrationLifecycleGuardTest
    COMMAND ${CMAKE_COMMAND}
        -DAESTRA_SOURCE_ROOT=${CMAKE_SOURCE_DIR}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/Guards/verify_project_migration_lifecycle.cmake
)
set_tests_properties(ProjectMigrationLifecycleGuardTest PROPERTIES
    LABELS "project;migration;compatibility;guard;contract:durability"
)

add_test(NAME ProjectFixtureImmutabilityTest
    COMMAND ${CMAKE_COMMAND}
        "-DFIXTURE_ROOT=${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/ProjectFormat"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/Guards/verify_project_fixture_manifest.cmake"
)
set_tests_properties(ProjectFixtureImmutabilityTest PROPERTIES
    LABELS "serialization;fixtures;compatibility;contract:durability"
)

# --- Crash-flag lifecycle (#675) -------------------------------------------
# Header-only holder, so this links nothing from Source/ — which is why it can
# exist at all while Source/ has no library target (#666).
add_executable(CrashFlagPathTest App/CrashFlagPathTest.cpp)
target_include_directories(CrashFlagPathTest PRIVATE ${CMAKE_SOURCE_DIR}/Source/App)
add_test(NAME CrashFlagPathTest COMMAND CrashFlagPathTest)
set_tests_properties(CrashFlagPathTest PROPERTIES LABELS "app;recovery;regression;contract:durability")

# Source guard: the shutdown ORDERING is the invariant that makes the crash flag
# meaningful, and it is not expressible in a unit test while Source/ cannot be
# linked. Path resolution lives in Tests/Guards/ so the blast-radius classifier
# does not treat the app source path as a compiled input (lesson from #669).
add_test(
    NAME CrashFlagShutdownOrderGuardTest
    COMMAND ${CMAKE_COMMAND}
        -DAESTRA_SOURCE_ROOT=${CMAKE_SOURCE_DIR}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/Guards/verify_crash_flag_shutdown_order.cmake
)
set_tests_properties(CrashFlagShutdownOrderGuardTest PROPERTIES
    LABELS "app;recovery;guard;contract:durability"
)

add_test(
    NAME ProjectLoadReportLifecycleGuardTest
    COMMAND ${CMAKE_COMMAND}
        -DAESTRA_SOURCE_ROOT=${CMAKE_SOURCE_DIR}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/Guards/verify_project_load_report_lifecycle.cmake
)
set_tests_properties(ProjectLoadReportLifecycleGuardTest PROPERTIES
    LABELS "app;project;muse;recovery;guard;contract:durability"
)

# Source guard: New, Open and the engine never delete a recorded take.
add_test(
    NAME RecordingsKeptGuardTest
    COMMAND ${CMAKE_COMMAND}
        -DAESTRA_SOURCE_ROOT=${CMAKE_SOURCE_DIR}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/Guards/verify_recordings_kept.cmake
)
set_tests_properties(RecordingsKeptGuardTest PROPERTIES
    LABELS "app;project;recording;guard;contract:durability"
)

# Source guard (#1607): Muse requests wait while a project open decodes, so the
# open cannot replace an agent edit made in between. The main loop has no
# headless harness, so the gate is pinned in the source.
add_test(
    NAME MuseWaitsForProjectOpenGuardTest
    COMMAND ${CMAKE_COMMAND}
        -DAESTRA_SOURCE_ROOT=${CMAKE_SOURCE_DIR}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/Guards/verify_muse_waits_for_project_open.cmake
)
set_tests_properties(MuseWaitsForProjectOpenGuardTest PROPERTIES
    LABELS "app;project;muse;guard;contract:durability"
)

# Source guard (#1514): the first-run plugin scan runs through AestraContent::scanPlugins(), whose completion
# republishes every finder. Same reason as above for a guard rather than a unit test.
add_test(
    NAME FirstPluginScanPathGuardTest
    COMMAND ${CMAKE_COMMAND}
        -DAESTRA_SOURCE_ROOT=${CMAKE_SOURCE_DIR}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/Guards/verify_first_plugin_scan_path.cmake
)
set_tests_properties(FirstPluginScanPathGuardTest PROPERTIES
    LABELS "app;plugins;guard;contract:plugins"
)

# SourceManager revision counter — the change signal TrackManagerUI uses to
# notice sources that are ready but still have no waveform cache.
add_executable(SourceManagerRevisionTest AestraAudio/SourceManagerRevisionTest.cpp)
target_link_libraries(SourceManagerRevisionTest PRIVATE AestraAudioCore)
target_include_directories(SourceManagerRevisionTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME SourceManagerRevisionTest COMMAND SourceManagerRevisionTest)
set_tests_properties(SourceManagerRevisionTest PROPERTIES LABELS "audio;waveform;contract:application")

# Readiness invariant, end to end: any buffer attachment that flips a managed
# ClipSource to ready must move the revision the waveform-cache sweep watches
# (canonical attach AND plain setBuffer), and a failed project-load decode must
# leave its source genuinely unready — retryable — instead of poisoning it with
# an empty fallback buffer.
add_executable(SourceReadinessInvariantTest AestraAudio/SourceReadinessInvariantTest.cpp)
target_link_libraries(SourceReadinessInvariantTest PRIVATE AestraAudioCore)
target_include_directories(SourceReadinessInvariantTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME SourceReadinessInvariantTest COMMAND SourceReadinessInvariantTest)
set_tests_properties(SourceReadinessInvariantTest PROPERTIES LABELS "audio;waveform;contract:application")

# SPEC 3 §6.7: SIGTERM/SIGINT are recorded for an autosave-and-exit, never left to
# SDL's close-button path and its unsaved-changes prompt.
add_executable(TerminationSignalTest App/TerminationSignalTest.cpp)
target_include_directories(TerminationSignalTest PRIVATE ${CMAKE_SOURCE_DIR}/Source/App)
add_test(NAME TerminationSignalTest COMMAND TerminationSignalTest)
set_tests_properties(TerminationSignalTest PROPERTIES LABELS "app;recovery;regression;contract:durability")

# #865: a recorded source at 2x trimmed to 1 beat consumes span x speed on the live path, with no wrap.
add_executable(VarispeedTrimLiveTest AestraAudio/VarispeedTrimLiveTest.cpp)
target_link_libraries(VarispeedTrimLiveTest PRIVATE AestraAudioCore)
target_include_directories(VarispeedTrimLiveTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraAudio/include ${CMAKE_SOURCE_DIR}/AestraCore/include)
add_test(NAME VarispeedTrimLiveTest COMMAND VarispeedTrimLiveTest)
set_tests_properties(VarispeedTrimLiveTest PROPERTIES TIMEOUT 60 LABELS "audio;varispeed;regression;contract:audio")
# #866: doubled track records from pre-#864 saves are merged or dropped on load (header-only rule).
add_executable(LegacyTrackRepairTest AestraAudio/LegacyTrackRepairTest.cpp)
target_link_libraries(LegacyTrackRepairTest PRIVATE AestraAudioCore)
target_include_directories(LegacyTrackRepairTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraAudio/include ${CMAKE_SOURCE_DIR}/AestraCore/include)
add_test(NAME LegacyTrackRepairTest COMMAND LegacyTrackRepairTest)
set_tests_properties(LegacyTrackRepairTest PROPERTIES LABELS "project;serialization;regression;contract:durability")

# Follow tempo: a loop keeps its beats and its pitch when the song's tempo changes, measured on what the engine plays.
add_executable(TempoFollowTest AestraAudio/TempoFollowTest.cpp)
target_link_libraries(TempoFollowTest PRIVATE AestraAudio)
target_include_directories(TempoFollowTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME TempoFollowTest COMMAND TempoFollowTest)
set_tests_properties(TempoFollowTest PROPERTIES TIMEOUT 300 LABELS "audio;model;tempo;contract:durability")

# The stretcher itself: hits keep their attack and their moment, tones stay clean, nothing ticks.
add_executable(TimeStretchTest AestraAudio/TimeStretchTest.cpp)
target_link_libraries(TimeStretchTest PRIVATE AestraAudioCore)
target_include_directories(TimeStretchTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraAudio/include)
add_test(NAME TimeStretchTest COMMAND TimeStretchTest)
set_tests_properties(TimeStretchTest PROPERTIES TIMEOUT 300 LABELS "audio;dsp;contract:core")

# The timeline tools: Stretch keeps the audio and the far end, Slip keeps the clip, Brush never overlaps.
add_executable(ClipToolsTest AestraAudio/ClipToolsTest.cpp)
target_link_libraries(ClipToolsTest PRIVATE AestraAudio)
target_include_directories(ClipToolsTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME ClipToolsTest COMMAND ClipToolsTest)
set_tests_properties(ClipToolsTest PROPERTIES TIMEOUT 120 LABELS "audio;model;tempo;contract:durability")

# setBPM re-derived an audio clip's beat span without the varispeed, so a project load flattened every stretched clip.
add_executable(SetBpmKeepsClipStretchTest AestraAudio/SetBpmKeepsClipStretchTest.cpp)
target_link_libraries(SetBpmKeepsClipStretchTest PRIVATE AestraAudio)
target_include_directories(SetBpmKeepsClipStretchTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME SetBpmKeepsClipStretchTest COMMAND SetBpmKeepsClipStretchTest)
set_tests_properties(SetBpmKeepsClipStretchTest PROPERTIES TIMEOUT 60 LABELS "audio;model;varispeed;regression;contract:durability")

# Undo and redo give a clip back its own length, whatever its Speed, Pitch and the tempo by then (AUD-07)
add_executable(ClipUndoKeepsLengthTest AestraAudio/ClipUndoKeepsLengthTest.cpp)
target_link_libraries(ClipUndoKeepsLengthTest PRIVATE AestraAudio)
target_include_directories(ClipUndoKeepsLengthTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME ClipUndoKeepsLengthTest COMMAND ClipUndoKeepsLengthTest)
set_tests_properties(ClipUndoKeepsLengthTest PROPERTIES TIMEOUT 60 LABELS "audio;model;varispeed;regression;contract:durability")

# Renders and recordings go beside the project file even when it has no extension (Projects/EROS is a file, not a folder).
add_executable(ProjectSubfolderTest AestraAudio/ProjectSubfolderTest.cpp)
target_link_libraries(ProjectSubfolderTest PRIVATE AestraAudio)
target_include_directories(ProjectSubfolderTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME ProjectSubfolderTest COMMAND ProjectSubfolderTest)
set_tests_properties(ProjectSubfolderTest PROPERTIES TIMEOUT 60 LABELS "audio;project;recording;regression;contract:durability")

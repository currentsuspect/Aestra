# =============================================================================
# Commands Tests — undo/redo system, the Muse surface, and host capabilities.
# =============================================================================
#
# Split out of Tests/CMakeLists.txt so parallel branches stop colliding. Every
# new target here used to be appended just above add_executable(MuseSocketServerTest),
# so two independent PRs adding unrelated tests conflicted on that one line —
# four rebases in a single day, none of them about anything real, and each one
# costing a full review cycle because a force-push dismisses approval.
#
# WHEN ADDING A TEST: append it at the END of the sub-section it belongs to.
# Sub-sections are append-only, so two branches adding to different sub-sections
# never touch the same lines. Resist inserting next to a target your test merely
# resembles — that recreates the shared insertion point this split removed.
# =============================================================================

# CommandHistory Test
# --- Undo/redo core ----------------------------------------------------------
# History, transactions, macros and the command registry itself.
# Append new targets for this group at the END of this sub-section.

add_executable(CommandHistoryTest Commands/CommandHistoryTest.cpp)
target_link_libraries(CommandHistoryTest PRIVATE AestraAudioCore)
target_include_directories(CommandHistoryTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME CommandHistoryTest COMMAND CommandHistoryTest)
set_tests_properties(CommandHistoryTest PROPERTIES LABELS "commands;phase2;contract:application")

# MoveClipCommand Test
add_executable(MoveClipCommandTest Commands/MoveClipCommandTest.cpp)
target_link_libraries(MoveClipCommandTest PRIVATE AestraAudioCore)
target_include_directories(MoveClipCommandTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME MoveClipCommandTest COMMAND MoveClipCommandTest)
set_tests_properties(MoveClipCommandTest PROPERTIES LABELS "commands;phase2;contract:application")

# MacroCommand Test
add_executable(MacroCommandTest Commands/MacroCommandTest.cpp)
target_link_libraries(MacroCommandTest PRIVATE AestraAudioCore)
target_include_directories(MacroCommandTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME MacroCommandTest COMMAND MacroCommandTest)
set_tests_properties(MacroCommandTest PROPERTIES LABELS "commands;phase2;contract:application")

# Note Commands Test (AddNote, RemoveNote, MoveNote, ResizeNote)
add_executable(NoteCommandsTest Commands/NoteCommandsTest.cpp)
target_link_libraries(NoteCommandsTest PRIVATE AestraAudioCore)
target_include_directories(NoteCommandsTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME NoteCommandsTest COMMAND NoteCommandsTest)
set_tests_properties(NoteCommandsTest PROPERTIES LABELS "commands;phase2;contract:application")

# EditPatternNotesCommand (#822): Arsenal grid gestures push one whole-vector
# notes command per gesture so Ctrl+Z restores them.
add_executable(EditPatternNotesCommandTest Commands/EditPatternNotesCommandTest.cpp)
target_link_libraries(EditPatternNotesCommandTest PRIVATE AestraAudioCore)
target_include_directories(EditPatternNotesCommandTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME EditPatternNotesCommandTest COMMAND EditPatternNotesCommandTest)
set_tests_properties(EditPatternNotesCommandTest PROPERTIES LABELS "commands;phase2;regression;contract:application")

# Arsenal unit lifecycle: creation/deletion restore stable ids and owned default patterns.
add_executable(ArsenalUnitCommandsTest Commands/ArsenalUnitCommandsTest.cpp)
target_link_libraries(ArsenalUnitCommandsTest PRIVATE AestraAudioCore)
target_include_directories(ArsenalUnitCommandsTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include)
add_test(NAME ArsenalUnitCommandsTest COMMAND ArsenalUnitCommandsTest)
set_tests_properties(ArsenalUnitCommandsTest PROPERTIES LABELS "commands;arsenal;regression;contract:ownership")

# Arsenal pattern menu (V82-AR1, FD-52): Rename, Duplicate and Delete are one undo step each.
add_executable(PatternMenuCommandsTest Commands/PatternMenuCommandsTest.cpp)
target_link_libraries(PatternMenuCommandsTest PRIVATE AestraAudioCore)
target_include_directories(PatternMenuCommandsTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME PatternMenuCommandsTest COMMAND PatternMenuCommandsTest)
set_tests_properties(PatternMenuCommandsTest PROPERTIES LABELS "commands;regression;contract:application")

# NoteDiff Test (headless diffing logic for piano roll save path)
add_executable(NoteDiffTest Commands/NoteDiffTest.cpp)
target_link_libraries(NoteDiffTest PRIVATE AestraAudioCore)
target_include_directories(NoteDiffTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME NoteDiffTest COMMAND NoteDiffTest)
set_tests_properties(NoteDiffTest PROPERTIES LABELS "commands;phase2;contract:application")

# ScaleContext Test (scale context default values and helpers)
add_executable(ScaleContextTest AestraAudio/ScaleContextTest.cpp)
target_link_libraries(ScaleContextTest PRIVATE AestraAudioCore)
target_include_directories(ScaleContextTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME ScaleContextTest COMMAND ScaleContextTest)
set_tests_properties(ScaleContextTest PROPERTIES LABELS "audio;scale;music;contract:application")

# Mixer Commands Test (Volume, Pan, Mute, Solo)
add_executable(MixerCommandsTest Commands/MixerCommandsTest.cpp)
target_link_libraries(MixerCommandsTest PRIVATE AestraAudioCore)
target_include_directories(MixerCommandsTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME MixerCommandsTest COMMAND MixerCommandsTest)
set_tests_properties(MixerCommandsTest PROPERTIES LABELS "commands;phase2;mixer;contract:application")

# Clip Commands Test (Trim, Duplicate)
add_executable(ClipCommandsTest Commands/ClipCommandsTest.cpp)
target_link_libraries(ClipCommandsTest PRIVATE AestraAudioCore)
target_include_directories(ClipCommandsTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME ClipCommandsTest COMMAND ClipCommandsTest)
set_tests_properties(ClipCommandsTest PROPERTIES LABELS "commands;phase2;clip;contract:application")

# CommandTransaction Test
add_executable(CommandTransactionTest Commands/CommandTransactionTest.cpp)
target_link_libraries(CommandTransactionTest PRIVATE AestraAudioCore)
target_include_directories(CommandTransactionTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME CommandTransactionTest COMMAND CommandTransactionTest)
set_tests_properties(CommandTransactionTest PROPERTIES LABELS "commands;phase2;contract:application")

# CommandRegistry Parse Safety Test (regression for #197)
add_executable(CommandRegistryParseSafetyTest Commands/CommandRegistryParseSafetyTest.cpp)
target_include_directories(CommandRegistryParseSafetyTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME CommandRegistryParseSafetyTest COMMAND CommandRegistryParseSafetyTest)
set_tests_properties(CommandRegistryParseSafetyTest PROPERTIES LABELS "commands;regression;contract:application")

# MuseService — the structured JSON surface agents drive Aestra through.
add_executable(DeleteTrackUndoTest Commands/DeleteTrackUndoTest.cpp)
target_link_libraries(DeleteTrackUndoTest PRIVATE AestraAudioCore)
target_include_directories(DeleteTrackUndoTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME DeleteTrackUndoTest COMMAND DeleteTrackUndoTest)
set_tests_properties(DeleteTrackUndoTest PROPERTIES LABELS "commands;regression;contract:application")

# "+ Add Channel" (Clip Editor output + Arsenal router): create a mixer channel
# and route the source to it in one undoable step.
add_executable(AddChannelAndRouteCommandTest Commands/AddChannelAndRouteCommandTest.cpp)
target_link_libraries(AddChannelAndRouteCommandTest PRIVATE AestraAudioCore)
target_include_directories(AddChannelAndRouteCommandTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AddChannelAndRouteCommandTest COMMAND AddChannelAndRouteCommandTest)
set_tests_properties(AddChannelAndRouteCommandTest PROPERTIES LABELS "commands;mixer;routing;regression;contract:application")

# --- Muse surface ------------------------------------------------------------
# The JSON verb surface agents drive Aestra through, and its clients.
# Append new targets for this group at the END of this sub-section.

add_executable(MuseServiceTest Commands/MuseServiceTest.cpp)
target_link_libraries(MuseServiceTest PRIVATE AestraAudioCore)
target_include_directories(MuseServiceTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME MuseServiceTest COMMAND MuseServiceTest)
set_tests_properties(MuseServiceTest PROPERTIES LABELS "commands;muse;contract:application")

add_executable(MuseValidationHardeningTest Commands/MuseValidationHardeningTest.cpp)
target_link_libraries(MuseValidationHardeningTest PRIVATE AestraAudioCore)
target_include_directories(MuseValidationHardeningTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME MuseValidationHardeningTest COMMAND MuseValidationHardeningTest)
set_tests_properties(MuseValidationHardeningTest PROPERTIES LABELS "commands;muse;contract:application")

add_executable(MuseCliRequestTest Commands/MuseCliRequestTest.cpp)
target_include_directories(MuseCliRequestTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/MuseAgent
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME MuseCliRequestTest COMMAND MuseCliRequestTest)
set_tests_properties(MuseCliRequestTest PROPERTIES LABELS "commands;muse;contract:application")

add_executable(MuseAgentCliArgsTest Commands/MuseAgentCliArgsTest.cpp)
target_include_directories(MuseAgentCliArgsTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/MuseAgent
)
add_test(NAME MuseAgentCliArgsTest COMMAND MuseAgentCliArgsTest)
set_tests_properties(MuseAgentCliArgsTest PROPERTIES LABELS "commands;muse;contract:application")

add_executable(ProjectLoadReportTest
    Commands/ProjectLoadReportTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/App/MuseProjectLoadReport.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
)
target_link_libraries(ProjectLoadReportTest PRIVATE AestraAudio)
target_include_directories(ProjectLoadReportTest PRIVATE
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
    ${CMAKE_CURRENT_SOURCE_DIR}
)
target_compile_definitions(ProjectLoadReportTest PRIVATE
    AESTRA_PROJECT_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/ProjectFormat"
)
add_test(NAME ProjectLoadReportTest COMMAND ProjectLoadReportTest)
set_tests_properties(ProjectLoadReportTest PROPERTIES LABELS "commands;muse;project;serialization;contract:application")

add_executable(RoutingGraphTest Commands/RoutingGraphTest.cpp)
target_link_libraries(RoutingGraphTest PRIVATE AestraAudioCore)
target_include_directories(RoutingGraphTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME RoutingGraphTest COMMAND RoutingGraphTest)
set_tests_properties(RoutingGraphTest PROPERTIES LABELS "commands;muse;routing;contract:application")

add_executable(LatencyReportTest Commands/LatencyReportTest.cpp)
target_link_libraries(LatencyReportTest PRIVATE AestraAudioCore)
target_include_directories(LatencyReportTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
    ${CMAKE_CURRENT_SOURCE_DIR}/Headless
)
add_test(NAME LatencyReportTest COMMAND LatencyReportTest)
set_tests_properties(LatencyReportTest PROPERTIES LABELS "commands;muse;latency;pdc;contract:application")

add_executable(CompSidechainEndToEndTest Commands/CompSidechainEndToEndTest.cpp)
target_link_libraries(CompSidechainEndToEndTest PRIVATE AestraAudioCore)
target_include_directories(CompSidechainEndToEndTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME CompSidechainEndToEndTest COMMAND CompSidechainEndToEndTest)
set_tests_properties(CompSidechainEndToEndTest PROPERTIES LABELS "commands;muse;routing;sidechain;contract:application")

add_executable(MuseRenderScopeTest Commands/MuseRenderScopeTest.cpp)
target_link_libraries(MuseRenderScopeTest PRIVATE AestraAudioCore)
target_include_directories(MuseRenderScopeTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME MuseRenderScopeTest COMMAND MuseRenderScopeTest)
set_tests_properties(MuseRenderScopeTest PROPERTIES LABELS "commands;muse;contract:application")

# #1273: Muse renders are offline; they leave the live transport alone and are refused while recording.
add_executable(MuseRenderTransportTest Commands/MuseRenderTransportTest.cpp)
target_link_libraries(MuseRenderTransportTest PRIVATE AestraAudioCore)
target_include_directories(MuseRenderTransportTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME MuseRenderTransportTest COMMAND MuseRenderTransportTest)
set_tests_properties(MuseRenderTransportTest PROPERTIES LABELS "commands;muse;contract:application")

add_executable(MuseCreatedIdsTest Commands/MuseCreatedIdsTest.cpp)
target_link_libraries(MuseCreatedIdsTest PRIVATE AestraAudioCore)
target_include_directories(MuseCreatedIdsTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME MuseCreatedIdsTest COMMAND MuseCreatedIdsTest)
set_tests_properties(MuseCreatedIdsTest PROPERTIES LABELS "commands;muse;contract:application")

add_executable(MuseMixerRoutingTest Commands/MuseMixerRoutingTest.cpp)
target_link_libraries(MuseMixerRoutingTest PRIVATE AestraAudioCore)
target_include_directories(MuseMixerRoutingTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME MuseMixerRoutingTest COMMAND MuseMixerRoutingTest)
set_tests_properties(MuseMixerRoutingTest PROPERTIES LABELS "commands;muse;routing;contract:application")

add_executable(MuseMasterEffectsTest Commands/MuseMasterEffectsTest.cpp)
target_link_libraries(MuseMasterEffectsTest PRIVATE AestraAudioCore)
target_include_directories(MuseMasterEffectsTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME MuseMasterEffectsTest COMMAND MuseMasterEffectsTest)
set_tests_properties(MuseMasterEffectsTest PROPERTIES LABELS "commands;muse;mastering;contract:application")

# --- Host capabilities -------------------------------------------------------
# The seam the application registers settings./view./browser. verbs into.
# Append new targets for this group at the END of this sub-section.

add_executable(HostVerbRegistryTest Commands/HostVerbRegistryTest.cpp)
target_link_libraries(HostVerbRegistryTest PRIVATE AestraAudioCore)
target_include_directories(HostVerbRegistryTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME HostVerbRegistryTest COMMAND HostVerbRegistryTest)
set_tests_properties(HostVerbRegistryTest PROPERTIES LABELS "commands;muse;contract:application")

add_executable(MuseSocketServerTest Commands/MuseSocketServerTest.cpp)
target_link_libraries(MuseSocketServerTest PRIVATE AestraAudioCore)
target_include_directories(MuseSocketServerTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME MuseSocketServerTest COMMAND MuseSocketServerTest)
set_tests_properties(MuseSocketServerTest PROPERTIES LABELS "commands;muse;contract:application")

add_executable(MuseDeferredReplyTest Commands/MuseDeferredReplyTest.cpp)
target_link_libraries(MuseDeferredReplyTest PRIVATE AestraAudioCore)
target_include_directories(MuseDeferredReplyTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME MuseDeferredReplyTest COMMAND MuseDeferredReplyTest)
set_tests_properties(MuseDeferredReplyTest PROPERTIES LABELS "commands;muse;contract:application")

# FD-105: the shared child-process helper extracted from the snapshot runner.
add_executable(ChildProcessTest ${CMAKE_SOURCE_DIR}/Tests/AestraCore/ChildProcessTest.cpp)
target_link_libraries(ChildProcessTest PRIVATE AestraCore)
add_test(NAME ChildProcessTest COMMAND ChildProcessTest)
set_tests_properties(ChildProcessTest PROPERTIES LABELS "core;contract:core" TIMEOUT 60)

# Where long jobs keep their audio: disk, private, swept (never the system temp folder).
add_executable(JobScratchTest ${CMAKE_SOURCE_DIR}/Tests/AestraCore/JobScratchTest.cpp)
target_link_libraries(JobScratchTest PRIVATE AestraCore)
add_test(NAME JobScratchTest COMMAND JobScratchTest)
set_tests_properties(JobScratchTest PROPERTIES LABELS "core;contract:core" TIMEOUT 60)

# FD-104: the app's snapshot runner, against fake helper scripts (POSIX).
add_executable(MuseRenderOffloadTest
    Commands/MuseRenderOffloadTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/App/MuseRenderOffload.cpp
)
target_link_libraries(MuseRenderOffloadTest PRIVATE AestraAudioCore AestraCore)
target_include_directories(MuseRenderOffloadTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/App
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME MuseRenderOffloadTest COMMAND MuseRenderOffloadTest)
set_tests_properties(MuseRenderOffloadTest PROPERTIES LABELS "commands;muse;contract:application" TIMEOUT 120)

if(TARGET MuseAgentCore)
    add_executable(MuseAgentLoopTest Commands/MuseAgentLoopTest.cpp)
    target_link_libraries(MuseAgentLoopTest PRIVATE MuseAgentCore AestraAudioCore)
    target_include_directories(MuseAgentLoopTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME MuseAgentLoopTest COMMAND MuseAgentLoopTest)
    set_tests_properties(MuseAgentLoopTest PROPERTIES LABELS "commands;muse;contract:application")

    if(NOT WIN32)
        add_executable(MuseHttpClientCapTest Commands/MuseHttpClientCapTest.cpp)
        target_link_libraries(MuseHttpClientCapTest PRIVATE MuseAgentCore Threads::Threads)
        add_test(NAME MuseHttpClientCapTest COMMAND MuseHttpClientCapTest)
        set_tests_properties(MuseHttpClientCapTest PROPERTIES LABELS "commands;muse;contract:application")
        add_executable(MuseSocketClientHostTest Commands/MuseSocketClientHostTest.cpp)
        target_link_libraries(MuseSocketClientHostTest PRIVATE MuseAgentCore)
        add_test(NAME MuseSocketClientHostTest COMMAND MuseSocketClientHostTest)
        set_tests_properties(MuseSocketClientHostTest PROPERTIES LABELS "commands;muse;contract:application")
    endif()
    add_executable(MuseAgentRetryTest Commands/MuseAgentRetryTest.cpp)
    target_link_libraries(MuseAgentRetryTest PRIVATE MuseAgentCore)
    add_test(NAME MuseAgentRetryTest COMMAND MuseAgentRetryTest)
    set_tests_properties(MuseAgentRetryTest PROPERTIES LABELS "commands;muse;contract:application")
    if(NOT WIN32) # LineReader is POSIX-only
        add_executable(MuseAgentDeadlineTest Commands/MuseAgentDeadlineTest.cpp)
        target_link_libraries(MuseAgentDeadlineTest PRIVATE MuseAgentCore)
        add_test(NAME MuseAgentDeadlineTest COMMAND MuseAgentDeadlineTest)
        set_tests_properties(MuseAgentDeadlineTest PROPERTIES LABELS "commands;muse;contract:application")
    endif()
endif()

# Rumble state and migration are deterministic pure-logic coverage. Keep this in
# the normal test tier so stable parameter IDs cannot drift behind a runtime gate.
# --- Premium plugin commands -------------------------------------------------
# Aestra's own plugins always build (FD-57, FD-80), so these always run.
# Append new targets for this group at the END of this sub-section.

# TARGET AestraRumble is required as well as AestraPremiumPlugins: the Linux
# branch below links AestraRumble by name, and AestraPlugins only defines that
# target when its AestraRumble subdirectory is present. Without this, a premium
# build with Rumble absent emits -lAestraRumble and fails to link. AestraPlugins
# guards its own use the same way (if(TARGET AestraRumble)).
if(TARGET AestraAudioCore AND TARGET AestraPremiumPlugins AND TARGET AestraRumble
   AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Commands/RumbleStateTest.cpp")
    add_executable(RumbleStateTest Commands/RumbleStateTest.cpp)
    if(UNIX AND NOT APPLE)
        target_link_libraries(RumbleStateTest PRIVATE -Wl,--start-group -Wl,--whole-archive AestraRumble -Wl,--no-whole-archive AestraAudioCore -Wl,--end-group)
    else()
        target_link_libraries(RumbleStateTest PRIVATE AestraPremiumPlugins AestraAudioCore)
    endif()
    target_include_directories(RumbleStateTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME RumbleStateTest COMMAND RumbleStateTest)
    set_tests_properties(RumbleStateTest PROPERTIES LABELS "plugins;rumble;state;contract:durability")
endif()

# TARGET AestraRumble is required as well as AestraPremiumPlugins: the Linux
# branch below links AestraRumble by name, and AestraPlugins only defines that
# target when its AestraRumble subdirectory is present. Without this, a premium
# build with Rumble absent emits -lAestraRumble and fails to link. AestraPlugins
# guards its own use the same way (if(TARGET AestraRumble)).
if(TARGET AestraAudioCore AND TARGET AestraPremiumPlugins AND TARGET AestraRumble
   AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Commands/RumbleSilentOutputTest.cpp")
    add_executable(RumbleSilentOutputTest Commands/RumbleSilentOutputTest.cpp)
    if(UNIX AND NOT APPLE)
        target_link_libraries(RumbleSilentOutputTest PRIVATE -Wl,--start-group -Wl,--whole-archive AestraRumble -Wl,--no-whole-archive AestraAudioCore -Wl,--end-group)
    else()
        target_link_libraries(RumbleSilentOutputTest PRIVATE AestraPremiumPlugins AestraAudioCore)
    endif()
    target_include_directories(RumbleSilentOutputTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_SOURCE_DIR}/AestraPlugins/AestraRumble/include
    )
    add_test(NAME RumbleSilentOutputTest COMMAND RumbleSilentOutputTest)
    set_tests_properties(RumbleSilentOutputTest PROPERTIES LABELS "plugins;rumble;safety;contract:audio")
endif()

if(TARGET AestraAudioCore AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Commands/ClipRenderServiceTest.cpp")
    add_executable(ClipRenderServiceTest Commands/ClipRenderServiceTest.cpp)
    target_link_libraries(ClipRenderServiceTest PRIVATE AestraAudioCore)
    target_include_directories(ClipRenderServiceTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ClipRenderServiceTest COMMAND ClipRenderServiceTest)
    set_tests_properties(ClipRenderServiceTest PROPERTIES LABELS "commands;audio;clip-render;contract:audio")
endif()

if(TARGET AestraAudioCore AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Commands/RenderAudioClipCommandTest.cpp")
    add_executable(RenderAudioClipCommandTest Commands/RenderAudioClipCommandTest.cpp)
    target_link_libraries(RenderAudioClipCommandTest PRIVATE AestraAudioCore)
    target_include_directories(RenderAudioClipCommandTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME RenderAudioClipCommandTest COMMAND RenderAudioClipCommandTest)
    set_tests_properties(RenderAudioClipCommandTest PROPERTIES LABELS "commands;audio;clip-render;undo;contract:audio")
endif()

# SPEC-030 Denoise (FD-105): the command and the processor (fake helper everywhere, real deep-filter when
# $AESTRA_DEEPFILTER_PATH names one).
if(TARGET AestraAudioCore)
    add_executable(DenoiseTest Commands/DenoiseTest.cpp)
    target_link_libraries(DenoiseTest PRIVATE AestraAudioCore)
    target_include_directories(DenoiseTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME DenoiseTest COMMAND DenoiseTest)
    set_tests_properties(DenoiseTest PROPERTIES LABELS "commands;audio;denoise;undo;contract:audio" TIMEOUT 180)
endif()

# FD-105 / FD-106: the app's Denoise and Bounce in Place services against fake helpers (POSIX).
if(NOT WIN32 AND TARGET AestraAudioCore AND TARGET AestraLicense)
    add_executable(ClipJobServicesTest
        Commands/ClipJobServicesTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/App/DenoiseHelperInstaller.cpp
        ${CMAKE_SOURCE_DIR}/Source/App/DenoiseService.cpp
        ${CMAKE_SOURCE_DIR}/Source/App/BounceService.cpp
        ${CMAKE_SOURCE_DIR}/Source/App/MuseRenderOffload.cpp
    )
    target_link_libraries(ClipJobServicesTest PRIVATE AestraAudioCore AestraCore AestraLicense)
    target_include_directories(ClipJobServicesTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/App
        ${CMAKE_SOURCE_DIR}/AestraLicense/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ClipJobServicesTest COMMAND ClipJobServicesTest)
    set_tests_properties(ClipJobServicesTest PROPERTIES LABELS "commands;audio;denoise;bounce;contract:application" TIMEOUT 180)
endif()

# The demo song is fetched on request, never shipped (owner, 22 Dec 2026)
if(TARGET AestraLicense AND TARGET AestraCore)
    add_executable(ContentPackTest Commands/ContentPackTest.cpp ${CMAKE_SOURCE_DIR}/Source/App/ContentPack.cpp)
    target_link_libraries(ContentPackTest PRIVATE AestraCore AestraLicense)
    target_include_directories(ContentPackTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/App
        ${CMAKE_SOURCE_DIR}/AestraLicense/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ContentPackTest COMMAND ContentPackTest)
    set_tests_properties(ContentPackTest PROPERTIES LABELS "commands;packs;contract:application" TIMEOUT 60)
endif()

# Delete Silence (founder request 2026-11-07): detector on synthetic speech, then the one-undo-step command
foreach(_ds_test SilenceDetectorTest DeleteSilenceCommandTest TimeRangeCommandTest)
    if(TARGET AestraAudioCore AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Commands/${_ds_test}.cpp")
        add_executable(${_ds_test} Commands/${_ds_test}.cpp)
        target_link_libraries(${_ds_test} PRIVATE AestraAudioCore)
        target_include_directories(${_ds_test} PRIVATE
            ${CMAKE_SOURCE_DIR}/AestraAudio/include
            ${CMAKE_SOURCE_DIR}/AestraCore/include
        )
        add_test(NAME ${_ds_test} COMMAND ${_ds_test})
        set_tests_properties(${_ds_test} PROPERTIES LABELS "commands;audio;silence;undo;contract:audio")
    endif()
endforeach()

if(TARGET AestraAudioCore AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Commands/MuseClipRoundTripTest.cpp")
    add_executable(MuseClipRoundTripTest Commands/MuseClipRoundTripTest.cpp)
    target_link_libraries(MuseClipRoundTripTest PRIVATE AestraAudioCore)
    target_include_directories(MuseClipRoundTripTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME MuseClipRoundTripTest COMMAND MuseClipRoundTripTest)
    set_tests_properties(MuseClipRoundTripTest PROPERTIES LABELS "commands;muse;clip;roundtrip;contract:application")
endif()

# Append-only: add new targets at the end so parallel branches do not collide.
if(TARGET AestraAudioCore AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Commands/MuseVerifyRenderTest.cpp")
    add_executable(MuseVerifyRenderTest Commands/MuseVerifyRenderTest.cpp)
    target_link_libraries(MuseVerifyRenderTest PRIVATE AestraAudioCore)
    target_include_directories(MuseVerifyRenderTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME MuseVerifyRenderTest COMMAND MuseVerifyRenderTest)
    set_tests_properties(MuseVerifyRenderTest PROPERTIES LABELS "commands;muse;render;verify;contract:application")
endif()

if(TARGET AestraAudioCore AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/ClipRenderCharacterizationTest.cpp")
    add_executable(ClipRenderCharacterizationTest AestraAudio/ClipRenderCharacterizationTest.cpp)
    target_link_libraries(ClipRenderCharacterizationTest PRIVATE AestraAudioCore)
    target_include_directories(ClipRenderCharacterizationTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ClipRenderCharacterizationTest COMMAND ClipRenderCharacterizationTest)
    set_tests_properties(ClipRenderCharacterizationTest PROPERTIES LABELS "audio;clip-render;characterization;contract:audio")
endif()

if(TARGET AestraAudioCore AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/ClipSrcTelemetryTest.cpp")
    add_executable(ClipSrcTelemetryTest AestraAudio/ClipSrcTelemetryTest.cpp)
    target_link_libraries(ClipSrcTelemetryTest PRIVATE AestraAudioCore)
    target_include_directories(ClipSrcTelemetryTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ClipSrcTelemetryTest COMMAND ClipSrcTelemetryTest)
    set_tests_properties(ClipSrcTelemetryTest PROPERTIES LABELS "audio;clip-render;telemetry;contract:audio")
endif()

if(TARGET AestraAudioCore AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Commands/MuseSamplerVerbTest.cpp")
    add_executable(MuseSamplerVerbTest Commands/MuseSamplerVerbTest.cpp)
    target_link_libraries(MuseSamplerVerbTest PRIVATE AestraAudioCore)
    target_include_directories(MuseSamplerVerbTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME MuseSamplerVerbTest COMMAND MuseSamplerVerbTest)
    set_tests_properties(MuseSamplerVerbTest PROPERTIES LABELS "commands;muse;sampler;contract:application")
endif()

if(TARGET AestraAudioCore AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Commands/MuseSoundVerbsTest.cpp")
    add_executable(MuseSoundVerbsTest Commands/MuseSoundVerbsTest.cpp)
    target_link_libraries(MuseSoundVerbsTest PRIVATE AestraAudioCore)
    target_include_directories(MuseSoundVerbsTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME MuseSoundVerbsTest COMMAND MuseSoundVerbsTest)
    set_tests_properties(MuseSoundVerbsTest PROPERTIES LABELS "commands;muse;sampler;contract:application")
endif()

message(STATUS "Commands tests added - Phase 2 undo/redo system")

# V82-M3 (FD-53): the piano-roll Muse verbs — bulk notes, note length, delete a range, FL-style duplicate.
add_executable(MusePianoRollVerbsTest Commands/MusePianoRollVerbsTest.cpp)
target_link_libraries(MusePianoRollVerbsTest PRIVATE AestraAudioCore)
target_include_directories(MusePianoRollVerbsTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME MusePianoRollVerbsTest COMMAND MusePianoRollVerbsTest)
set_tests_properties(MusePianoRollVerbsTest PROPERTIES LABELS "commands;muse;contract:application")

# #1042 / #1000: Muse says which value to pass back as `track`, and that plain `play` is not the UI's Play button.
add_executable(MuseTrackAddressingTest Commands/MuseTrackAddressingTest.cpp)
target_link_libraries(MuseTrackAddressingTest PRIVATE AestraAudioCore)
target_include_directories(MuseTrackAddressingTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME MuseTrackAddressingTest COMMAND MuseTrackAddressingTest)
set_tests_properties(MuseTrackAddressingTest PROPERTIES TIMEOUT 60 LABELS "commands;muse;contract:application")
# V82-M2 (FD-53): per-step chance/ratchet and the pattern menu (rename, delete) through Muse.
add_executable(MuseStepVerbsTest Commands/MuseStepVerbsTest.cpp)
target_link_libraries(MuseStepVerbsTest PRIVATE AestraAudioCore)
target_include_directories(MuseStepVerbsTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME MuseStepVerbsTest COMMAND MuseStepVerbsTest)
set_tests_properties(MuseStepVerbsTest PROPERTIES TIMEOUT 60 LABELS "commands;muse;contract:application")

# V83-HS1 (FD-63): the harmony service — key and chord detection from MIDI, and the get_harmony Muse verb.
add_executable(HarmonyAnalysisTest Commands/HarmonyAnalysisTest.cpp)
target_link_libraries(HarmonyAnalysisTest PRIVATE AestraAudioCore)
target_include_directories(HarmonyAnalysisTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME HarmonyAnalysisTest COMMAND HarmonyAnalysisTest)
set_tests_properties(HarmonyAnalysisTest PROPERTIES TIMEOUT 120 LABELS "commands;muse;contract:application")

# The chord namer: power chords, ninths to thirteenths, minor-major sevenths, and plain chords staying plain.
add_executable(HarmonyChordNamesTest Commands/HarmonyChordNamesTest.cpp)
target_link_libraries(HarmonyChordNamesTest PRIVATE AestraAudioCore)
target_include_directories(HarmonyChordNamesTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME HarmonyChordNamesTest COMMAND HarmonyChordNamesTest)
set_tests_properties(HarmonyChordNamesTest PROPERTIES TIMEOUT 60 LABELS "commands;contract:application")

# The key offered in the transport bar: notes first, audio when they do not say, drums never.
add_executable(SongKeyTest Commands/SongKeyTest.cpp)
target_link_libraries(SongKeyTest PRIVATE AestraAudioCore)
target_include_directories(SongKeyTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME SongKeyTest COMMAND SongKeyTest)
set_tests_properties(SongKeyTest PROPERTIES TIMEOUT 60 LABELS "commands;harmony;contract:application")

# V83-KEY1 (FD-76): the harmony service guesses the key of audio (a sample, a loop, a recording).
add_executable(AudioKeyDetectTest Commands/AudioKeyDetectTest.cpp)
target_link_libraries(AudioKeyDetectTest PRIVATE AestraAudioCore)
target_include_directories(AudioKeyDetectTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AudioKeyDetectTest COMMAND AudioKeyDetectTest)
set_tests_properties(AudioKeyDetectTest PROPERTIES TIMEOUT 300 LABELS "commands;contract:application")

# V83-MU1 (FD-63): the Muse Quiet idea engine — next-bar ideas from rules.
add_executable(MuseIdeasTest Commands/MuseIdeasTest.cpp)
target_link_libraries(MuseIdeasTest PRIVATE AestraAudioCore)
target_include_directories(MuseIdeasTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME MuseIdeasTest COMMAND MuseIdeasTest)
set_tests_properties(MuseIdeasTest PROPERTIES TIMEOUT 120 LABELS "commands;muse;contract:application")
# PresetCoreTest — V83-S2 (FD-72): preset files, capture/apply, the library, Save's name, one-undo apply.
add_executable(PresetCoreTest Commands/PresetCoreTest.cpp)
target_link_libraries(PresetCoreTest PRIVATE AestraAudioCore)
target_include_directories(PresetCoreTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME PresetCoreTest COMMAND PresetCoreTest)
set_tests_properties(PresetCoreTest PROPERTIES TIMEOUT 120 LABELS "commands;plugins;presets;contract:application")

# FactoryPresetsTest — V83-S2 slice 4 (FD-72): 8 to 10 factory presets per Aestra plugin, each naming real parameters.
add_executable(FactoryPresetsTest Commands/FactoryPresetsTest.cpp)
target_link_libraries(FactoryPresetsTest PRIVATE AestraAudioCore)
target_include_directories(FactoryPresetsTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME FactoryPresetsTest COMMAND FactoryPresetsTest)
set_tests_properties(FactoryPresetsTest PROPERTIES TIMEOUT 120 LABELS "commands;plugins;presets;contract:application")

# MoveTrackCommandTest — reorder tracks (DAW Essentials Checklist P0): a row moves, its lanes travel, undo restores.
add_executable(MoveTrackCommandTest Commands/MoveTrackCommandTest.cpp)
target_link_libraries(MoveTrackCommandTest PRIVATE AestraAudioCore)
target_include_directories(MoveTrackCommandTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME MoveTrackCommandTest COMMAND MoveTrackCommandTest)
set_tests_properties(MoveTrackCommandTest PROPERTIES TIMEOUT 120 LABELS "commands;timeline;contract:application")

# RenameCommandTest — rename tracks and mixer channels; names that matched stay matched; one undo step.
add_executable(RenameCommandTest Commands/RenameCommandTest.cpp)
target_link_libraries(RenameCommandTest PRIVATE AestraAudioCore)
target_include_directories(RenameCommandTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME RenameCommandTest COMMAND RenameCommandTest)
set_tests_properties(RenameCommandTest PROPERTIES TIMEOUT 120 LABELS "commands;timeline;mixer;contract:application")

# RemoveTrackCommandTest — delete a track: lanes, track and its own channel in one undo step; a shared channel stays.
add_executable(RemoveTrackCommandTest Commands/RemoveTrackCommandTest.cpp)
target_link_libraries(RemoveTrackCommandTest PRIVATE AestraAudioCore)
target_include_directories(RemoveTrackCommandTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME RemoveTrackCommandTest COMMAND RemoveTrackCommandTest)
set_tests_properties(RemoveTrackCommandTest PROPERTIES TIMEOUT 120 LABELS "commands;timeline;mixer;contract:application")

# DuplicateTrackCommandTest — duplicate a track: own channel (settings + chain), lanes and clips, audio routed to the copy.
add_executable(DuplicateTrackCommandTest Commands/DuplicateTrackCommandTest.cpp)
target_link_libraries(DuplicateTrackCommandTest PRIVATE AestraAudioCore)
target_include_directories(DuplicateTrackCommandTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME DuplicateTrackCommandTest COMMAND DuplicateTrackCommandTest)
set_tests_properties(DuplicateTrackCommandTest PROPERTIES TIMEOUT 120 LABELS "commands;timeline;mixer;contract:application")

# MuseDiscoveryTest — what an agent can learn from the surface itself (#1409):
# host verbs (project.save) in get_schema, the connecting note, and refusals
# that name the flags/args that would have worked.
add_executable(MuseDiscoveryTest Commands/MuseDiscoveryTest.cpp)
target_link_libraries(MuseDiscoveryTest PRIVATE AestraAudioCore)
target_include_directories(MuseDiscoveryTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME MuseDiscoveryTest COMMAND MuseDiscoveryTest)
set_tests_properties(MuseDiscoveryTest PROPERTIES TIMEOUT 120 LABELS "commands;muse;contract:application")

# MuseParamUnitsTest — effect parameters read and write in their own units (#1405):
# get_effects publishes unit/min/max/curve/labels, set_effect_param accepts '3.5k',
# refusals quote the range, and every declaration matches what the plugin prints.
add_executable(MuseParamUnitsTest Commands/MuseParamUnitsTest.cpp)
target_link_libraries(MuseParamUnitsTest PRIVATE AestraAudioCore)
target_include_directories(MuseParamUnitsTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME MuseParamUnitsTest COMMAND MuseParamUnitsTest)
set_tests_properties(MuseParamUnitsTest PROPERTIES TIMEOUT 120 LABELS "commands;muse;effects;contract:application")

# QaGhostPatternRegressionTest (QA-001): an undo or redo that patches a pattern deleted outside
# the history must not mint a payload-less pattern, which made every save throw and Save abort.
add_executable(QaGhostPatternRegressionTest
    Commands/QaGhostPatternRegressionTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
)
target_link_libraries(QaGhostPatternRegressionTest PRIVATE AestraAudio)
target_include_directories(QaGhostPatternRegressionTest PRIVATE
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
add_test(NAME QaGhostPatternRegressionTest COMMAND QaGhostPatternRegressionTest)
set_tests_properties(QaGhostPatternRegressionTest PROPERTIES
    TIMEOUT 120 ENVIRONMENT "AESTRA_HEADLESS=1"
    LABELS "commands;regression;serialization;contract:durability")

# An audio clip plays through the track it is on, unless it was routed elsewhere; linked clips, undo and redo.
if(TARGET AestraAudioCore)
    add_executable(ClipFollowsTrackTest AestraAudio/ClipFollowsTrackTest.cpp)
    target_link_libraries(ClipFollowsTrackTest PRIVATE AestraAudioCore)
    target_include_directories(ClipFollowsTrackTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ClipFollowsTrackTest COMMAND ClipFollowsTrackTest)
    set_tests_properties(ClipFollowsTrackTest PROPERTIES LABELS "commands;routing;regression;contract:audio")
endif()

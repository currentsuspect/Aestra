# =============================================================================
# AESTRA Tests - Centralized Test Configuration
# =============================================================================

cmake_minimum_required(VERSION 3.22)

enable_testing()

# Runtime/integration tests can be noisy or environment-dependent in CI.
# Keep them opt-in for clean default CI signal.
option(AESTRA_ENABLE_RUNTIME_TESTS "Enable runtime/integration tests that require host audio/devices or full project semantics" OFF)
option(AESTRA_ENABLE_EXPERIMENTAL_TESTS "Enable currently unstable/under-investigation tests in default CTest run" OFF)

# Test targets must behave the same in Release as they do in Debug. Several
# legacy tests still use assert(), so keep assertions live for all test binaries.
if(MSVC)
    add_compile_options(/UNDEBUG)
else()
    add_compile_options(-UNDEBUG)
endif()

# =============================================================================
# License Tests
# =============================================================================

if(TARGET AestraLicense)
    add_executable(LocalAccountCacheTest AestraLicense/LocalAccountCacheTest.cpp)
    target_link_libraries(LocalAccountCacheTest PRIVATE AestraLicense)
    target_include_directories(LocalAccountCacheTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraLicense/include
    )
    add_test(NAME LocalAccountCacheTest COMMAND LocalAccountCacheTest)
    set_tests_properties(LocalAccountCacheTest PROPERTIES LABELS "license;account;security;contract:security")
else()
    message(STATUS "LocalAccountCacheTest skipped (AestraLicense target unavailable)")
endif()

# =============================================================================
# Integration Tests (Cross-Module)
# =============================================================================

# VST3 Plugin Test
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/VST3PluginTest.cpp")
    add_executable(VST3PluginTest Integration/VST3PluginTest.cpp)
    target_link_libraries(VST3PluginTest PRIVATE AestraAudioCore)
    target_include_directories(VST3PluginTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    # VST3 SDK integration
    set(VST3_SDK_PATH "${CMAKE_SOURCE_DIR}/AestraAudio/External/vst3sdk")
    if(EXISTS "${VST3_SDK_PATH}/pluginterfaces")
        target_compile_definitions(VST3PluginTest PRIVATE AESTRA_HAS_VST3)
        target_include_directories(VST3PluginTest PRIVATE
            ${VST3_SDK_PATH}
            ${VST3_SDK_PATH}/pluginterfaces
            ${VST3_SDK_PATH}/public.sdk
            ${VST3_SDK_PATH}/public.sdk/source
            ${VST3_SDK_PATH}/base
        )
    endif()
    if(WIN32)
        target_link_libraries(VST3PluginTest PRIVATE ole32)
    endif()
endif()

# Test temp-directory reliability stress test — proves makeUniqueTempDirectory
# never hands two callers the same path under heavy concurrency (regression
# guard for the ctest -j temp-dir collision).
add_executable(TestTempDirectoryStressTest Support/TestTempDirectoryStressTest.cpp)
find_package(Threads REQUIRED)
target_link_libraries(TestTempDirectoryStressTest PRIVATE Threads::Threads)
add_test(NAME TestTempDirectoryStressTest COMMAND TestTempDirectoryStressTest)
set_tests_properties(TestTempDirectoryStressTest PROPERTIES LABELS "support;infrastructure;contract:core")

# #1625: path text never throws on a name outside the Windows ANSI code page; headless, so the MSVC lane runs it.
add_executable(PathTextTest Support/PathTextTest.cpp)
target_include_directories(PathTextTest PRIVATE ${CMAKE_SOURCE_DIR}/Tests/Support)
add_test(NAME PathTextTest COMMAND PathTextTest)
set_tests_properties(PathTextTest PROPERTIES LABELS "support;regression;contract:core")

# Project RoundTrip Test
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/AutomationLifecycleTest.cpp")
    add_executable(AutomationLifecycleTest
        Integration/AutomationLifecycleTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
    )
    target_link_libraries(AutomationLifecycleTest PRIVATE AestraAudio)
    target_include_directories(AutomationLifecycleTest PRIVATE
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
    add_test(NAME AutomationLifecycleTest COMMAND AutomationLifecycleTest)
    set_tests_properties(AutomationLifecycleTest PROPERTIES LABELS "integration;automation;serialization;contract:durability")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/ProjectRoundTripTest.cpp")
    add_executable(ProjectRoundTripTest
        Integration/ProjectRoundTripTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
    )
    target_link_libraries(ProjectRoundTripTest PRIVATE AestraAudio)
    target_include_directories(ProjectRoundTripTest PRIVATE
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
    target_compile_definitions(ProjectRoundTripTest PRIVATE
        $<$<CONFIG:Debug>:AESTRA_ENABLE_PROJECT_LOAD_LOGS>
    )
    # Registered unconditionally: exercises ProjectSerializer + TrackManager only —
    # no audio device or host runtime needed (verified headless). Serialization is
    # AGENTS.md "Project persistence" high-risk; roundtrip coverage must run on every CI build.
    add_test(NAME ProjectRoundTripTest COMMAND ProjectRoundTripTest)
    add_test(NAME AutosaveRoundTripTest COMMAND ProjectRoundTripTest)
    set_tests_properties(ProjectRoundTripTest AutosaveRoundTripTest PROPERTIES LABELS "integration;serialization;contract:durability")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/ProjectDamageSweepTest.cpp")
    add_executable(ProjectDamageSweepTest
        Integration/ProjectDamageSweepTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
    )
    target_link_libraries(ProjectDamageSweepTest PRIVATE AestraAudio)
    target_include_directories(ProjectDamageSweepTest PRIVATE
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
    target_compile_definitions(ProjectDamageSweepTest PRIVATE
        $<$<CONFIG:Debug>:AESTRA_ENABLE_PROJECT_LOAD_LOGS>
    )
    # Registered unconditionally: exercises ProjectSerializer + TrackManager only —
    # no audio device or host runtime needed (verified headless). Serialization is
    # AGENTS.md "Project persistence" high-risk; roundtrip coverage must run on every CI build.
    add_test(NAME ProjectDamageSweepTest COMMAND ProjectDamageSweepTest)
    # The TIMEOUT is part of the test: before #1243 one bad byte in an array made load loop until memory ran out.
    set_tests_properties(ProjectDamageSweepTest PROPERTIES TIMEOUT 120 LABELS "integration;serialization;durability;regression;contract:durability")
endif()

# Fit-to-bars persistence: the fit writes the serializer-canonical
# durationSeconds (preferred over beats), so the fitted pitch+rate state and
# the #746 invariant must survive save -> load.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/ClipFitPersistenceTest.cpp")
    add_executable(ClipFitPersistenceTest
        Integration/ClipFitPersistenceTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
    )
    target_link_libraries(ClipFitPersistenceTest PRIVATE AestraAudio)
    target_include_directories(ClipFitPersistenceTest PRIVATE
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
    add_test(NAME ClipFitPersistenceTest COMMAND ClipFitPersistenceTest)
    set_tests_properties(ClipFitPersistenceTest PROPERTIES LABELS "integration;serialization;contract:durability")
endif()

# Workspace-state roundtrip test (phase-3): the optional viewFocus/pianoRollOpen/
# sequencerOpen UIState fields roundtrip, legacy files keep default, malformed
# focus names are dropped. Serialization is AGENTS.md "Project persistence" high-risk; this runs
# on every CI build alongside the other ProjectSerializer roundtrips.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/WorkspaceStateRoundTripTest.cpp")
    add_executable(WorkspaceStateRoundTripTest
        Integration/WorkspaceStateRoundTripTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/UIState.cpp
    )
    target_link_libraries(WorkspaceStateRoundTripTest PRIVATE AestraAudio)
    target_include_directories(WorkspaceStateRoundTripTest PRIVATE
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
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/Tests
    )
    add_test(NAME WorkspaceStateRoundTripTest COMMAND WorkspaceStateRoundTripTest)
    set_tests_properties(WorkspaceStateRoundTripTest PROPERTIES LABELS "integration;serialization;workspace;contract:durability")
endif()

# Session Recovery Test (autosave + crash flag + recovery flow)
add_executable(ProjectDocumentStateTest Integration/ProjectDocumentStateTest.cpp)
target_include_directories(ProjectDocumentStateTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Core
)
add_test(NAME ProjectDocumentStateTest COMMAND ProjectDocumentStateTest)
set_tests_properties(ProjectDocumentStateTest PROPERTIES LABELS "unit;project;identity;recovery;contract:durability")

# Workspace-focus model contract test (phase-3): pure, headless-constructible
# segment mapping, transition classification, and visibility derivation. No
# libraries — compiles straight against Source/Core, so it runs in every CI
# lane including headless.
add_executable(WorkspaceFocusModelTest Integration/WorkspaceFocusModelTest.cpp)
target_include_directories(WorkspaceFocusModelTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Core
)
add_test(NAME WorkspaceFocusModelTest COMMAND WorkspaceFocusModelTest)
set_tests_properties(WorkspaceFocusModelTest PROPERTIES LABELS "unit;workspace;focus;contract:core")

# Who hears a key first, the app or the focused widget: one rule for both dispatchers (KeyRouting.h). Pure header.
add_executable(KeyRoutingTest Integration/KeyRoutingTest.cpp)
target_include_directories(KeyRoutingTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Core
)
add_test(NAME KeyRoutingTest COMMAND KeyRoutingTest)
set_tests_properties(KeyRoutingTest PROPERTIES LABELS "unit;workspace;focus;contract:core")

# The sound browser stepping aside for Audition, and what is saved about it. Pure header.
add_executable(BrowserAsideTest Integration/BrowserAsideTest.cpp)
target_include_directories(BrowserAsideTest PRIVATE ${CMAKE_SOURCE_DIR}/Source/Core)
add_test(NAME BrowserAsideTest COMMAND BrowserAsideTest)
set_tests_properties(BrowserAsideTest PROPERTIES LABELS "unit;ui;contract:core")

# The one selection model: single select across surfaces, the exempt Audition slot, select modes, pressedIn,
# removeIds, subscription delivery and affectedKeys. Pure header, no libraries.
add_executable(SelectionModelTest Integration/SelectionModelTest.cpp)
target_include_directories(SelectionModelTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Core
)
add_test(NAME SelectionModelTest COMMAND SelectionModelTest)
set_tests_properties(SelectionModelTest PROPERTIES LABELS "unit;selection;contract:core")

# Mixer rework slice 1: the board's dB scale knots and the meter's height-fraction colour zones. Pure headers.
add_executable(MixerScaleRulesTest AestraUI/MixerScaleRulesTest.cpp)
target_include_directories(MixerScaleRulesTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
)
add_test(NAME MixerScaleRulesTest COMMAND MixerScaleRulesTest)
set_tests_properties(MixerScaleRulesTest PROPERTIES LABELS "unit;mixer;scale;contract:core")

# Mixer rework slice 2: the stepped LED meter's geometry (4px pitch, 18px well). Pure headers.
add_executable(MeterLedsTest AestraUI/MeterLedsTest.cpp)
target_include_directories(MeterLedsTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
)
add_test(NAME MeterLedsTest COMMAND MeterLedsTest)
set_tests_properties(MeterLedsTest PROPERTIES LABELS "unit;mixer;meter;contract:core")

add_executable(OutputMeterLayoutTest AestraUI/OutputMeterLayoutTest.cpp)
target_include_directories(OutputMeterLayoutTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
)
add_test(NAME OutputMeterLayoutTest COMMAND OutputMeterLayoutTest)
set_tests_properties(OutputMeterLayoutTest PROPERTIES LABELS "unit;mixer;meter;contract:core")

# Mixer rework slice 2: the fader slot's groove (3px plain + 1px lighter bands). Pure header.
add_executable(SlotGrooveTest AestraUI/SlotGrooveTest.cpp)
target_include_directories(SlotGrooveTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
)
add_test(NAME SlotGrooveTest COMMAND SlotGrooveTest)
set_tests_properties(SlotGrooveTest PROPERTIES LABELS "unit;mixer;fader;contract:core")

# Mixer rework slice 3: the strip lane's geometry and the dished cap's gradient. Pure headers.
add_executable(MixerLaneCapTest AestraUI/MixerLaneCapTest.cpp)
target_include_directories(MixerLaneCapTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
)
add_test(NAME MixerLaneCapTest COMMAND MixerLaneCapTest)
set_tests_properties(MixerLaneCapTest PROPERTIES LABELS "unit;mixer;fader;contract:core")

# Mixer rework slice 4: the Wash top's opacity curve. Pure header.
add_executable(StripWashTest AestraUI/StripWashTest.cpp)
target_include_directories(StripWashTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
)
add_test(NAME StripWashTest COMMAND StripWashTest)
set_tests_properties(StripWashTest PROPERTIES LABELS "unit;mixer;strip;contract:core")

# Mixer rework slice 7: the inspector collapse handle's tab and hit rect. Pure header.
add_executable(InspectorHandleTest AestraUI/InspectorHandleTest.cpp)
target_include_directories(InspectorHandleTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
)
add_test(NAME InspectorHandleTest COMMAND InspectorHandleTest)
set_tests_properties(InspectorHandleTest PROPERTIES LABELS "unit;mixer;inspector;contract:core")

# Mixer rework slice 5: the correlation meter as dotted LEDs. Pure header.
add_executable(CorrelationLedsTest AestraUI/CorrelationLedsTest.cpp)
target_include_directories(CorrelationLedsTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
)
add_test(NAME CorrelationLedsTest COMMAND CorrelationLedsTest)
set_tests_properties(CorrelationLedsTest PROPERTIES LABELS "unit;mixer;meter;contract:core")

# Mixer rework slice 6: where a label sits in its slot. Pure header.
add_executable(SlotTextTest AestraUI/SlotTextTest.cpp)
target_include_directories(SlotTextTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
)
add_test(NAME SlotTextTest COMMAND SlotTextTest)
set_tests_properties(SlotTextTest PROPERTIES LABELS "unit;mixer;text;contract:core")

# Selection System Spec 2.3: selecting repaints what changed and nothing else. Header-only; NUITypes.h for the rect.
add_executable(SelectionSurfaceTest Integration/SelectionSurfaceTest.cpp)
target_include_directories(SelectionSurfaceTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Core
    ${CMAKE_SOURCE_DIR}/AestraUI/Core
    ${CMAKE_SOURCE_DIR}/AestraUI/Base
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME SelectionSurfaceTest COMMAND SelectionSurfaceTest)
set_tests_properties(SelectionSurfaceTest PROPERTIES LABELS "unit;selection;contract:core")

# Arsenal unit naming: pure header, no libraries. A new unit takes the lowest free number for its kind.
add_executable(ArsenalUnitNamingTest Integration/ArsenalUnitNamingTest.cpp)
target_include_directories(ArsenalUnitNamingTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
)
add_test(NAME ArsenalUnitNamingTest COMMAND ArsenalUnitNamingTest)
set_tests_properties(ArsenalUnitNamingTest PROPERTIES LABELS "unit;arsenal;naming;contract:core")

# The "no sound yet" notice: what empty means per unit type, the copy, once per unit per session, the wait while
# recording, the 6 s hold-under-pointer timer and the room the list gives up. Pure headers, no libraries.
add_executable(ArsenalEmptyNoticeTest Integration/ArsenalEmptyNoticeTest.cpp)
target_include_directories(ArsenalEmptyNoticeTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Panels
    ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
)
add_test(NAME ArsenalEmptyNoticeTest COMMAND ArsenalEmptyNoticeTest)
set_tests_properties(ArsenalEmptyNoticeTest PROPERTIES LABELS "unit;arsenal;toast;contract:core")

# What the app says when third-party plugins crash. Pure header.
add_executable(PluginStoppedNoticeTest Integration/PluginStoppedNoticeTest.cpp)
target_include_directories(PluginStoppedNoticeTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Core
)
add_test(NAME PluginStoppedNoticeTest COMMAND PluginStoppedNoticeTest)
set_tests_properties(PluginStoppedNoticeTest PROPERTIES LABELS "unit;plugins;toast;contract:core")

# After "+ Add a sound" the list scrolls so the new row (and the add line under it) is in view. Pure header.
add_executable(ArsenalScrollIntoViewTest Integration/ArsenalScrollIntoViewTest.cpp)
target_include_directories(ArsenalScrollIntoViewTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Panels
)
add_test(NAME ArsenalScrollIntoViewTest COMMAND ArsenalScrollIntoViewTest)
set_tests_properties(ArsenalScrollIntoViewTest PROPERTIES LABELS "unit;arsenal;scroll;contract:core")

# Arsenal playhead in timeline mode: pure header, no libraries. The step grid
# follows the timeline clip playing the active pattern (pattern-local beat),
# and pattern mode keeps its existing loop beat.
add_executable(ArsenalTimelinePlayheadTest AestraUI/ArsenalTimelinePlayheadTest.cpp)
target_include_directories(ArsenalTimelinePlayheadTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Panels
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
add_test(NAME ArsenalTimelinePlayheadTest COMMAND ArsenalTimelinePlayheadTest)
set_tests_properties(ArsenalTimelinePlayheadTest PROPERTIES LABELS "unit;arsenal;playhead;contract:core")

add_executable(ProjectLifecycleInteractionTest
    Integration/ProjectLifecycleInteractionTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
)
target_link_libraries(ProjectLifecycleInteractionTest PRIVATE AestraAudio)
target_include_directories(ProjectLifecycleInteractionTest PRIVATE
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
    ${CMAKE_SOURCE_DIR}/Source/Core
    ${CMAKE_SOURCE_DIR}/Tests
)
add_test(NAME ProjectLifecycleInteractionTest COMMAND ProjectLifecycleInteractionTest)
set_tests_properties(ProjectLifecycleInteractionTest PROPERTIES LABELS "integration;project;recovery;integrity;contract:durability")

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/SessionRecoveryTest.cpp")
    add_executable(SessionRecoveryTest
        Integration/SessionRecoveryTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
    )
    target_link_libraries(SessionRecoveryTest PRIVATE AestraAudio)
    target_include_directories(SessionRecoveryTest PRIVATE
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
    target_compile_definitions(SessionRecoveryTest PRIVATE
        $<$<CONFIG:Debug>:AESTRA_ENABLE_PROJECT_LOAD_LOGS>
    )
    add_test(NAME SessionRecoveryTest COMMAND SessionRecoveryTest)
    set_tests_properties(SessionRecoveryTest PROPERTIES LABELS "integration;recovery;autosave;contract:durability")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/AutosaveRecoveryCorruptionContractTest.cpp")
    add_executable(AutosaveRecoveryCorruptionContractTest
        Integration/AutosaveRecoveryCorruptionContractTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
    )
    target_link_libraries(AutosaveRecoveryCorruptionContractTest PRIVATE AestraAudio)
    target_include_directories(AutosaveRecoveryCorruptionContractTest PRIVATE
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
    target_compile_definitions(AutosaveRecoveryCorruptionContractTest PRIVATE
        $<$<CONFIG:Debug>:AESTRA_ENABLE_PROJECT_LOAD_LOGS>
    )
    add_test(NAME AutosaveRecoveryCorruptionContractTest COMMAND AutosaveRecoveryCorruptionContractTest)
    set_tests_properties(AutosaveRecoveryCorruptionContractTest PROPERTIES
        LABELS "integration;recovery;autosave;contract:durability" TIMEOUT 120)
endif()

# AutosaveManager unit test (background thread, dirty tracking, backup rotation)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/AutosaveManagerTest.cpp")
    add_executable(AutosaveManagerTest AestraAudio/AutosaveManagerTest.cpp)
    target_link_libraries(AutosaveManagerTest PRIVATE AestraAudioCore)
    target_include_directories(AutosaveManagerTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME AutosaveManagerTest COMMAND AutosaveManagerTest)
    set_tests_properties(AutosaveManagerTest PROPERTIES LABELS "unit;autosave;recovery;contract:durability")
endif()

# State journal (SPEC-033): codec diff/frames/replay + journal manager ticks.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/JournalManagerTest.cpp")
    add_executable(JournalManagerTest AestraAudio/JournalManagerTest.cpp)
    target_link_libraries(JournalManagerTest PRIVATE AestraAudioCore)
    target_include_directories(JournalManagerTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_SOURCE_DIR}/Source
    )
    add_test(NAME JournalManagerTest COMMAND JournalManagerTest)
    set_tests_properties(JournalManagerTest PROPERTIES LABELS "unit;journal;recovery;contract:durability" TIMEOUT 120)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/StreamingDecoderStartTest.cpp")
    add_executable(StreamingDecoderStartTest AestraAudio/StreamingDecoderStartTest.cpp)
    target_link_libraries(StreamingDecoderStartTest PRIVATE AestraAudioCore)
    target_include_directories(StreamingDecoderStartTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_SOURCE_DIR}/Source
    )
    add_test(NAME StreamingDecoderStartTest COMMAND StreamingDecoderStartTest)
    set_tests_properties(StreamingDecoderStartTest PROPERTIES LABELS "unit;streaming;contract:audio" TIMEOUT 60)
endif()

# Project Round-Trip Integrity Test
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/ProjectRoundTripIntegrityTest.cpp")
    add_executable(ProjectRoundTripIntegrityTest
        Integration/ProjectRoundTripIntegrityTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
    )
    target_link_libraries(ProjectRoundTripIntegrityTest PRIVATE AestraAudio)
    target_include_directories(ProjectRoundTripIntegrityTest PRIVATE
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
    target_compile_definitions(ProjectRoundTripIntegrityTest PRIVATE
        $<$<CONFIG:Debug>:AESTRA_ENABLE_PROJECT_LOAD_LOGS>
    )
    # Registered unconditionally: pure serializer/model roundtrip, no device
    # dependency (verified headless). See ProjectRoundTripTest note above.
    add_test(NAME ProjectRoundTripIntegrityTest COMMAND ProjectRoundTripIntegrityTest)
    set_tests_properties(ProjectRoundTripIntegrityTest PROPERTIES LABELS "integration;serialization;contract:durability")
endif()

# Sample fingerprint (#264): a sample replaced since the save is reported, not loaded silently as the song's audio.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/SampleFingerprintTest.cpp")
    add_executable(SampleFingerprintTest
        Integration/SampleFingerprintTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
    )
    target_link_libraries(SampleFingerprintTest PRIVATE AestraAudio)
    target_include_directories(SampleFingerprintTest PRIVATE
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
    add_test(NAME SampleFingerprintTest COMMAND SampleFingerprintTest)
    set_tests_properties(SampleFingerprintTest PROPERTIES LABELS "integration;serialization;contract:durability")
endif()

# Project Integrity Check Test — corrupt files must not load silently (#263)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/ProjectIntegrityCheckTest.cpp")
    add_executable(ProjectIntegrityCheckTest
        Integration/ProjectIntegrityCheckTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
    )
    target_link_libraries(ProjectIntegrityCheckTest PRIVATE AestraAudio)
    target_include_directories(ProjectIntegrityCheckTest PRIVATE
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
    target_compile_definitions(ProjectIntegrityCheckTest PRIVATE
        AESTRA_PROJECT_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/ProjectFormat"
        $<$<CONFIG:Debug>:AESTRA_ENABLE_PROJECT_LOAD_LOGS>
    )
    add_test(NAME ProjectIntegrityCheckTest COMMAND ProjectIntegrityCheckTest)
    set_tests_properties(ProjectIntegrityCheckTest PROPERTIES LABELS "integration;serialization;contract:durability")
endif()

# Project Fixture Corpus Test — checked-in v1 files are the compatibility contract (#249)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/ProjectFixtureCorpusTest.cpp")
    add_executable(ProjectFixtureCorpusTest
        Integration/ProjectFixtureCorpusTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
    )
    target_link_libraries(ProjectFixtureCorpusTest PRIVATE AestraAudio)
    target_include_directories(ProjectFixtureCorpusTest PRIVATE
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
    target_compile_definitions(ProjectFixtureCorpusTest PRIVATE
        AESTRA_PROJECT_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/ProjectFormat"
        $<$<CONFIG:Debug>:AESTRA_ENABLE_PROJECT_LOAD_LOGS>
    )
    add_test(NAME ProjectFixtureCorpusTest COMMAND ProjectFixtureCorpusTest)
    set_tests_properties(ProjectFixtureCorpusTest PROPERTIES LABELS "integration;serialization;contract:durability")
endif()

# Project Value Fidelity Test — numeric fields must roundtrip bit-exactly (#273)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/ProjectValueFidelityTest.cpp")
    add_executable(ProjectValueFidelityTest
        Integration/ProjectValueFidelityTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
    )
    target_link_libraries(ProjectValueFidelityTest PRIVATE AestraAudio)
    target_include_directories(ProjectValueFidelityTest PRIVATE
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
    add_test(NAME ProjectValueFidelityTest COMMAND ProjectValueFidelityTest)
    set_tests_properties(ProjectValueFidelityTest PROPERTIES LABELS "integration;serialization;contract:durability")
endif()

# Identity stability (#446): serialized clip/lane/pattern/source IDs survive
# load, save->load->save is a byte-identical fixed point, post-load mints
# never collide with restored IDs.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/ProjectIdentityStabilityTest.cpp")
    add_executable(ProjectIdentityStabilityTest
        Integration/ProjectIdentityStabilityTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
    )
    target_link_libraries(ProjectIdentityStabilityTest PRIVATE AestraAudio)
    target_include_directories(ProjectIdentityStabilityTest PRIVATE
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
    add_test(NAME ProjectIdentityStabilityTest COMMAND ProjectIdentityStabilityTest)
    set_tests_properties(ProjectIdentityStabilityTest PROPERTIES LABELS "integration;serialization;identity;contract:durability")
endif()

# Project Load Regression Tests (routing safety, missing references, non-destructive load)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/ProjectLoadRegressionTest.cpp")
    add_executable(ProjectLoadRegressionTest
        Integration/ProjectLoadRegressionTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
    )
    target_link_libraries(ProjectLoadRegressionTest PRIVATE AestraAudio)
    target_include_directories(ProjectLoadRegressionTest PRIVATE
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
    target_compile_definitions(ProjectLoadRegressionTest PRIVATE
        AESTRA_PROJECT_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/ProjectFormat"
        $<$<CONFIG:Debug>:AESTRA_ENABLE_PROJECT_LOAD_LOGS>
    )
    add_test(NAME ProjectLoadRegressionTest COMMAND ProjectLoadRegressionTest)
    set_tests_properties(ProjectLoadRegressionTest PROPERTIES LABELS "integration;regression;routing;contract:durability")
endif()

# Opening a project decodes its audio in parallel, possibly ahead on the app's background thread
# (IO/ProjectAssetDecode.h): every source must still get exactly the samples a plain decode gives.
add_executable(ProjectParallelDecodeTest
    Integration/ProjectParallelDecodeTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
)
target_link_libraries(ProjectParallelDecodeTest PRIVATE AestraAudio)
target_include_directories(ProjectParallelDecodeTest PRIVATE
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
add_test(NAME ProjectParallelDecodeTest COMMAND ProjectParallelDecodeTest)
set_tests_properties(ProjectParallelDecodeTest PROPERTIES LABELS "integration;regression;serialization;contract:durability" TIMEOUT 120)

# Collect and save (FD-114): a song and its files in one folder, which can then be moved
add_executable(CollectAndSaveTest
    Integration/CollectAndSaveTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
)
target_link_libraries(CollectAndSaveTest PRIVATE AestraAudio)
target_include_directories(CollectAndSaveTest PRIVATE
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
add_test(NAME CollectAndSaveTest COMMAND CollectAndSaveTest)
set_tests_properties(CollectAndSaveTest PROPERTIES LABELS "integration;serialization;contract:durability")

# T-7 relink/recovery: SourceManager path-rebind contract + missing-asset
# load/save round-trip (the dialog's engine half, headless).
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/SourceManagerRelinkTest.cpp")
    add_executable(SourceManagerRelinkTest
        AestraAudio/SourceManagerRelinkTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
    )
    target_link_libraries(SourceManagerRelinkTest PRIVATE AestraAudio)
    target_include_directories(SourceManagerRelinkTest PRIVATE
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
    add_test(NAME SourceManagerRelinkTest COMMAND SourceManagerRelinkTest)
    set_tests_properties(SourceManagerRelinkTest PROPERTIES LABELS "audio;recovery;contract:durability")
endif()

# Project History Cap (issue #274 — .history directory disk-usage bound)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/ProjectHistoryCapTest.cpp")
    add_executable(ProjectHistoryCapTest
        Integration/ProjectHistoryCapTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
    )
    target_link_libraries(ProjectHistoryCapTest PRIVATE AestraAudio)
    target_include_directories(ProjectHistoryCapTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_SOURCE_DIR}/Source
    )
    add_test(NAME ProjectHistoryCapTest COMMAND ProjectHistoryCapTest)
    set_tests_properties(ProjectHistoryCapTest PROPERTIES LABELS "integration;project;serialization;contract:durability")
endif()

# Album projects, slice 1 (FD-109): the album file and how its links find moved files
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/AlbumModelTest.cpp")
    set(AESTRA_ALBUM_TEST_INCLUDES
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
        ${CMAKE_SOURCE_DIR}/Source/Core
    )
    add_executable(AlbumModelTest
        Integration/AlbumModelTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/AlbumModel.cpp
    )
    target_link_libraries(AlbumModelTest PRIVATE AestraAudio)
    target_include_directories(AlbumModelTest PRIVATE ${AESTRA_ALBUM_TEST_INCLUDES})
    add_test(NAME AlbumModelTest COMMAND AlbumModelTest)
    set_tests_properties(AlbumModelTest PROPERTIES LABELS "integration;audition;albums;contract:durability")

    add_executable(AlbumLinksTest
        Integration/AlbumLinksTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/AlbumModel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/AlbumLinks.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/TakeManager.cpp
    )
    target_link_libraries(AlbumLinksTest PRIVATE AestraAudio)
    target_include_directories(AlbumLinksTest PRIVATE ${AESTRA_ALBUM_TEST_INCLUDES})
    add_test(NAME AlbumLinksTest COMMAND AlbumLinksTest)
    set_tests_properties(AlbumLinksTest PROPERTIES LABELS "integration;audition;albums;contract:durability")
    if(MSVC)
        # The tests name folders and songs in Spanish and Japanese; read the sources as UTF-8.
        target_compile_options(AlbumModelTest PRIVATE /utf-8)
        target_compile_options(AlbumLinksTest PRIVATE /utf-8)
    endif()
endif()

# Takes manifest/snapshot regression test
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/TakeManagerTest.cpp")
    add_executable(TakeManagerTest
        Integration/TakeManagerTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/TakeManager.cpp
    )
    target_link_libraries(TakeManagerTest PRIVATE AestraAudio)
    target_include_directories(TakeManagerTest PRIVATE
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
        ${CMAKE_SOURCE_DIR}/Source/Core
    )
    add_test(NAME TakeManagerTest COMMAND TakeManagerTest)
    set_tests_properties(TakeManagerTest PROPERTIES LABELS "integration;takes;project;contract:durability")
endif()

# Aestra's own file picker: what each picker lists and hands back (owner, 16 Dec 2026)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/FilePickingTest.cpp")
    add_executable(FilePickingTest Integration/FilePickingTest.cpp)
    target_include_directories(FilePickingTest PRIVATE ${CMAKE_SOURCE_DIR}/Source)
    target_compile_definitions(FilePickingTest PRIVATE AESTRA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    add_test(NAME FilePickingTest COMMAND FilePickingTest)
    set_tests_properties(FilePickingTest PROPERTIES LABELS "integration;file-picker;regression;contract:application")
endif()

# Browse a folder in the Arsenal loads a folder of sounds into a sampler: the kit's sounds, the unit it loads into,
# the question before replacing, and one undo for the whole load
if(TARGET AestraAudio AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/KitFolderLoadTest.cpp")
    add_executable(KitFolderLoadTest Integration/KitFolderLoadTest.cpp)
    target_link_libraries(KitFolderLoadTest PRIVATE AestraAudio)
    target_include_directories(KitFolderLoadTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Commands
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_SOURCE_DIR}/Source
    )
    add_test(NAME KitFolderLoadTest COMMAND KitFolderLoadTest)
    set_tests_properties(KitFolderLoadTest PROPERTIES LABELS "integration;arsenal;regression;contract:application")
endif()

# Typed characters reach a sheet's fields (the save window's Name field) while the root tree is blocked
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/CharacterRouteTest.cpp")
    add_executable(CharacterRouteTest Integration/CharacterRouteTest.cpp)
    target_compile_definitions(CharacterRouteTest PRIVATE AESTRA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    add_test(NAME CharacterRouteTest COMMAND CharacterRouteTest)
    set_tests_properties(CharacterRouteTest PROPERTIES LABELS "integration;file-picker;regression;contract:application")
endif()

# Versions data model (SPEC-017): branches, kinds, step logs, take migration
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/TakeManagerVersionsTest.cpp")
    add_executable(TakeManagerVersionsTest
        Integration/TakeManagerVersionsTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/TakeManager.cpp
    )
    target_link_libraries(TakeManagerVersionsTest PRIVATE AestraAudio)
    target_include_directories(TakeManagerVersionsTest PRIVATE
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
        ${CMAKE_SOURCE_DIR}/Source/Core
    )
    add_test(NAME TakeManagerVersionsTest COMMAND TakeManagerVersionsTest)
    set_tests_properties(TakeManagerVersionsTest PROPERTIES LABELS "integration;takes;versions;project;contract:durability")
endif()

# Version edits (SPEC-017 criterion 4): the unsaved count after undo, and the three switch answers
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/VersionEditsTest.cpp")
    add_executable(VersionEditsTest Integration/VersionEditsTest.cpp)
    target_link_libraries(VersionEditsTest PRIVATE AestraAudio)
    target_include_directories(VersionEditsTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Commands
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Core
    )
    add_test(NAME VersionEditsTest COMMAND VersionEditsTest)
    set_tests_properties(VersionEditsTest PROPERTIES LABELS "integration;takes;versions;project;contract:durability")
endif()

# The recovery card's words (SPEC-017 criterion 7, #1309)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/RecoveryInfoTest.cpp")
    add_executable(RecoveryInfoTest
        Integration/RecoveryInfoTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/TakeManager.cpp
    )
    target_link_libraries(RecoveryInfoTest PRIVATE AestraAudio)
    target_include_directories(RecoveryInfoTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Core
    )
    add_test(NAME RecoveryInfoTest COMMAND RecoveryInfoTest)
    set_tests_properties(RecoveryInfoTest PROPERTIES LABELS "integration;takes;versions;project;contract:durability")
endif()

# Plugin Scanner Test
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/PluginScanTest.cpp")
    add_executable(AestraPluginScanTest Integration/PluginScanTest.cpp)
    target_link_libraries(AestraPluginScanTest PRIVATE AestraAudio)
    target_include_directories(AestraPluginScanTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    if(WIN32)
        target_link_libraries(AestraPluginScanTest PRIVATE ole32)
    endif()
endif()

# Rumble Plugin Factory Test (requires runtime plugin system)
if(TARGET AestraAudioCore AND TARGET AestraPremiumPlugins AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/RumblePluginFactoryTest.cpp")
    add_executable(RumblePluginFactoryTest Integration/RumblePluginFactoryTest.cpp)
    if(UNIX AND NOT APPLE)
        target_link_libraries(RumblePluginFactoryTest PRIVATE -Wl,--start-group -Wl,--whole-archive AestraRumble -Wl,--no-whole-archive AestraAudioCore -Wl,--end-group)
    else()
        target_link_libraries(RumblePluginFactoryTest PRIVATE AestraAudioCore AestraPremiumPlugins)
    endif()
    target_include_directories(RumblePluginFactoryTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    if(AESTRA_ENABLE_RUNTIME_TESTS)
        add_test(NAME RumblePluginFactoryTest COMMAND RumblePluginFactoryTest)
        set_tests_properties(RumblePluginFactoryTest PROPERTIES LABELS "plugins;rumble;factory;runtime;contract:plugins")
    else()
        message(STATUS "RumblePluginFactoryTest built but not registered (set AESTRA_ENABLE_RUNTIME_TESTS=ON to enable)")
    endif()
endif()

# Rumble Usage Path Test (requires runtime plugin system)
if(TARGET AestraAudioCore AND TARGET AestraPremiumPlugins AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/RumbleUsagePathTest.cpp")
    add_executable(RumbleUsagePathTest Integration/RumbleUsagePathTest.cpp)
    if(UNIX AND NOT APPLE)
        target_link_libraries(RumbleUsagePathTest PRIVATE -Wl,--start-group -Wl,--whole-archive AestraRumble -Wl,--no-whole-archive AestraAudioCore -Wl,--end-group)
    else()
        target_link_libraries(RumbleUsagePathTest PRIVATE AestraAudioCore AestraPremiumPlugins)
    endif()
    target_include_directories(RumbleUsagePathTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    if(AESTRA_ENABLE_RUNTIME_TESTS)
        add_test(NAME RumbleUsagePathTest COMMAND RumbleUsagePathTest)
        set_tests_properties(RumbleUsagePathTest PROPERTIES LABELS "plugins;rumble;usage;runtime;contract:plugins")
    else()
        message(STATUS "RumbleUsagePathTest built but not registered (set AESTRA_ENABLE_RUNTIME_TESTS=ON to enable)")
    endif()
endif()

# Rumble Discovery Test (requires runtime plugin system)
if(TARGET AestraAudioCore AND TARGET AestraPremiumPlugins AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/RumbleDiscoveryTest.cpp")
    add_executable(RumbleDiscoveryTest Integration/RumbleDiscoveryTest.cpp)
    if(UNIX AND NOT APPLE)
        target_link_libraries(RumbleDiscoveryTest PRIVATE -Wl,--start-group -Wl,--whole-archive AestraRumble -Wl,--no-whole-archive AestraAudioCore -Wl,--end-group)
    else()
        target_link_libraries(RumbleDiscoveryTest PRIVATE AestraAudioCore AestraPremiumPlugins)
    endif()
    target_include_directories(RumbleDiscoveryTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    if(AESTRA_ENABLE_RUNTIME_TESTS)
        add_test(NAME RumbleDiscoveryTest COMMAND RumbleDiscoveryTest)
        set_tests_properties(RumbleDiscoveryTest PROPERTIES LABELS "plugins;rumble;discovery;runtime;contract:plugins")
    else()
        message(STATUS "RumbleDiscoveryTest built but not registered (set AESTRA_ENABLE_RUNTIME_TESTS=ON to enable)")
    endif()
endif()

# Internal Plugin Project Round-Trip Test (requires runtime plugin system)
if(TARGET AestraAudio AND TARGET AestraPremiumPlugins AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/InternalPluginProjectRoundTripTest.cpp")
    add_executable(InternalPluginProjectRoundTripTest
        Integration/InternalPluginProjectRoundTripTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
    )
    target_link_libraries(InternalPluginProjectRoundTripTest PRIVATE AestraAudio)
    target_include_directories(InternalPluginProjectRoundTripTest PRIVATE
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
    target_compile_definitions(InternalPluginProjectRoundTripTest PRIVATE
        $<$<CONFIG:Debug>:AESTRA_ENABLE_PROJECT_LOAD_LOGS>
    )
    if(AESTRA_ENABLE_RUNTIME_TESTS)
        add_test(NAME InternalPluginProjectRoundTripTest COMMAND InternalPluginProjectRoundTripTest)
        set_tests_properties(InternalPluginProjectRoundTripTest PROPERTIES LABELS "integration;plugins;project;runtime;contract:durability")
    else()
        message(STATUS "InternalPluginProjectRoundTripTest built but not registered (set AESTRA_ENABLE_RUNTIME_TESTS=ON to enable)")
    endif()
endif()

# Arsenal Instrument Attachment Test (requires runtime plugin system)
if(TARGET AestraAudio AND TARGET AestraPremiumPlugins AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/ArsenalInstrumentAttachmentTest.cpp")
    add_executable(ArsenalInstrumentAttachmentTest Integration/ArsenalInstrumentAttachmentTest.cpp)
    target_link_libraries(ArsenalInstrumentAttachmentTest PRIVATE AestraAudio)
    target_include_directories(ArsenalInstrumentAttachmentTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    if(AESTRA_ENABLE_RUNTIME_TESTS)
        add_test(NAME ArsenalInstrumentAttachmentTest COMMAND ArsenalInstrumentAttachmentTest)
        set_tests_properties(ArsenalInstrumentAttachmentTest PROPERTIES LABELS "integration;arsenal;plugins;runtime;contract:plugins")
    else()
        message(STATUS "ArsenalInstrumentAttachmentTest built but not registered (set AESTRA_ENABLE_RUNTIME_TESTS=ON to enable)")
    endif()
endif()

# Resampler Benchmark
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/ResamplerBenchmark.cpp")
    add_executable(ResamplerBenchmark Integration/ResamplerBenchmark.cpp)
    target_link_libraries(ResamplerBenchmark PRIVATE AestraAudioCore)
    target_include_directories(ResamplerBenchmark PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    if(WIN32)
        target_link_libraries(ResamplerBenchmark PRIVATE ole32)
    endif()
    # NOTE: No forced AVX flags here. SampleRateConverter uses runtime SIMD dispatch
    # (#pragma / hasAVX() checks). Forcing -mavx2 breaks on CPUs without AVX2 support.
endif()

# Waveform Query Benchmark
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/WaveformQueryBenchmark.cpp")
    add_executable(WaveformQueryBenchmark Integration/WaveformQueryBenchmark.cpp)
    target_link_libraries(WaveformQueryBenchmark PRIVATE AestraAudio)
    target_include_directories(WaveformQueryBenchmark PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
endif()

# Resampler War Test: deterministic SRC quality gate with optional references.
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(SAMPLERATE QUIET samplerate)
    pkg_check_modules(SOXR QUIET soxr)
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/ResamplerWarTest.cpp")
    add_executable(ResamplerWarTest Integration/ResamplerWarTest.cpp)
    target_link_libraries(ResamplerWarTest PRIVATE AestraAudioCore)
    target_include_directories(ResamplerWarTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    target_compile_definitions(ResamplerWarTest PRIVATE AESTRA_SRC_TEST_ACCESS=1)
    if(SAMPLERATE_FOUND)
        target_link_libraries(ResamplerWarTest PRIVATE ${SAMPLERATE_LIBRARIES})
        target_include_directories(ResamplerWarTest PRIVATE ${SAMPLERATE_INCLUDE_DIRS})
        target_compile_options(ResamplerWarTest PRIVATE ${SAMPLERATE_CFLAGS_OTHER})
        target_compile_definitions(ResamplerWarTest PRIVATE AESTRA_HAS_LIBSAMPLERATE=1)
    endif()
    if(SOXR_FOUND)
        target_link_libraries(ResamplerWarTest PRIVATE ${SOXR_LIBRARIES})
        target_include_directories(ResamplerWarTest PRIVATE ${SOXR_INCLUDE_DIRS})
        target_compile_options(ResamplerWarTest PRIVATE ${SOXR_CFLAGS_OTHER})
        target_compile_definitions(ResamplerWarTest PRIVATE AESTRA_HAS_SOXR=1)
    endif()
    add_test(NAME ResamplerWarTest COMMAND ResamplerWarTest)
    set_tests_properties(ResamplerWarTest PROPERTIES LABELS "audio;dsp;resampler;quality;contract:audio")
endif()

# =============================================================================
# AestraAudio Tests
# =============================================================================

# Audio Test (runtime/device-dependent)
add_executable(AestraAudioTest AestraAudio/AudioTest.cpp)
target_link_libraries(AestraAudioTest PRIVATE AestraAudio)
if(AESTRA_ENABLE_RUNTIME_TESTS)
    add_test(NAME AestraAudioTest COMMAND AestraAudioTest)
    set_tests_properties(AestraAudioTest PROPERTIES LABELS "audio;runtime;device;contract:audio")
else()
    message(STATUS "AestraAudioTest built but not registered (set AESTRA_ENABLE_RUNTIME_TESTS=ON to enable)")
endif()

# Soak Test (runtime/device-dependent)
add_executable(AestraAudioSoakTest AestraAudio/AudioEngineSoakTest.cpp)
target_link_libraries(AestraAudioSoakTest PRIVATE AestraAudio)
if(AESTRA_ENABLE_RUNTIME_TESTS)
    add_test(NAME AestraAudioSoakTest COMMAND AestraAudioSoakTest)
    set_tests_properties(AestraAudioSoakTest PROPERTIES LABELS "audio;runtime;soak;long;contract:realtime")
else()
    message(STATUS "AestraAudioSoakTest built but not registered (set AESTRA_ENABLE_RUNTIME_TESTS=ON to enable)")
endif()

# Long-session resource growth harness (#830): pattern/CommandHistory churn
# while playing, with a fitted RSS-slope verdict. Runtime-gated like the soaks,
# and registered only where RSS telemetry is collectible (Linux/Windows).
add_executable(LongSessionResourceGrowthTest AestraAudio/LongSessionResourceGrowthTest.cpp)
target_link_libraries(LongSessionResourceGrowthTest PRIVATE AestraAudio)
if(AESTRA_ENABLE_RUNTIME_TESTS AND (CMAKE_SYSTEM_NAME STREQUAL "Linux" OR WIN32))
    add_test(NAME LongSessionResourceGrowthTest COMMAND LongSessionResourceGrowthTest)
    set_tests_properties(LongSessionResourceGrowthTest
        PROPERTIES LABELS "audio;runtime;soak;long;contract:audio")
else()
    message(STATUS "LongSessionResourceGrowthTest built but not registered (needs AESTRA_ENABLE_RUNTIME_TESTS=ON and RSS telemetry: Linux/Windows)")
endif()

# K-005: Driver-level Soak Test (runtime/device-dependent, exercises real audio path)
add_executable(AestraAudioDriverSoakTest AestraAudio/AudioDriverSoakTest.cpp)
target_link_libraries(AestraAudioDriverSoakTest PRIVATE AestraAudio AestraAudioCore)
if(AESTRA_ENABLE_RUNTIME_TESTS)
    add_test(NAME AestraAudioDriverSoakTest COMMAND AestraAudioDriverSoakTest --duration-sec 60)
    set_tests_properties(AestraAudioDriverSoakTest PROPERTIES LABELS "audio;runtime;soak;driver;long;contract:realtime")
else()
    message(STATUS "AestraAudioDriverSoakTest built but not registered (set AESTRA_ENABLE_RUNTIME_TESTS=ON to enable)")
endif()

# Performance Stress Test
add_executable(AestraAudioPerformanceTest
    AestraAudio/PerformanceStressTest.cpp
    ${CMAKE_SOURCE_DIR}/AestraAudio/src/DSP/Oscillator.cpp
)
target_link_libraries(AestraAudioPerformanceTest PRIVATE AestraAudio)
target_include_directories(AestraAudioPerformanceTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraAudioPerformanceTest COMMAND AestraAudioPerformanceTest)
set_tests_properties(AestraAudioPerformanceTest PROPERTIES LABELS "contract:realtime")
if(WIN32)
    target_link_libraries(AestraAudioPerformanceTest PRIVATE avrt)
endif()

add_executable(AestraRealtimePathStressTest AestraAudio/RealtimePathStressTest.cpp)
target_link_libraries(AestraRealtimePathStressTest PRIVATE AestraAudio)
target_include_directories(AestraRealtimePathStressTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Playback
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
if(AESTRA_ENABLE_RUNTIME_TESTS)
    add_test(NAME AestraRealtimePathStressTest COMMAND AestraRealtimePathStressTest)
    set_tests_properties(AestraRealtimePathStressTest PROPERTIES LABELS "audio;realtime;stress;contract:realtime")
else()
    message(STATUS "AestraRealtimePathStressTest built but not registered (set AESTRA_ENABLE_RUNTIME_TESTS=ON to enable)")
endif()

add_executable(RealtimeObjectPublisherTest AestraAudio/RealtimeObjectPublisherTest.cpp)
target_link_libraries(RealtimeObjectPublisherTest PRIVATE Threads::Threads)
target_include_directories(RealtimeObjectPublisherTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME RealtimeObjectPublisherTest COMMAND RealtimeObjectPublisherTest)
set_tests_properties(RealtimeObjectPublisherTest PROPERTIES LABELS "audio;rt-safety;reclamation;regression;contract:realtime")

# V82: the transport bar's DSP load readout (pure header, runs on every lane).
add_executable(DspLoadReadoutTest AestraUI/DspLoadReadoutTest.cpp)
target_include_directories(DspLoadReadoutTest PRIVATE ${CMAKE_SOURCE_DIR}/Source)
add_test(NAME DspLoadReadoutTest COMMAND DspLoadReadoutTest)
set_tests_properties(DspLoadReadoutTest PROPERTIES LABELS "ui;transport;regression;contract:application")

# FLAC and MP3 export (v0.8.2, FD-61): round trip through the runtime-loaded encoders; skips (77) without them.
add_executable(EncodedAudioWriterTest AestraAudio/EncodedAudioWriterTest.cpp)
target_link_libraries(EncodedAudioWriterTest PRIVATE AestraAudioCore)
target_include_directories(EncodedAudioWriterTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraAudio/include ${CMAKE_SOURCE_DIR}/AestraCore/include)
add_test(NAME EncodedAudioWriterTest COMMAND EncodedAudioWriterTest)
set_tests_properties(EncodedAudioWriterTest PROPERTIES SKIP_RETURN_CODE 77 LABELS "audio;export;regression;contract:audio")
# V82-T2: which timeline tracks fold into "N empty tracks · show" (header-only rule, runs on every lane).
# #999: with nothing on show, the Arsenal and piano roll open a pattern with notes (header-only rule).
add_executable(ArsenalPatternPickTest AestraUI/ArsenalPatternPickTest.cpp)
target_include_directories(ArsenalPatternPickTest PRIVATE ${CMAKE_SOURCE_DIR}/Source)
add_test(NAME ArsenalPatternPickTest COMMAND ArsenalPatternPickTest)
set_tests_properties(ArsenalPatternPickTest PROPERTIES LABELS "ui;arsenal;regression;contract:application")
# Corners of a stroked line are round, never spiked (owner, 22 Dec 2026).
add_executable(PolylineStrokeTest AestraUI/PolylineStrokeTest.cpp)
target_include_directories(PolylineStrokeTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraUI ${CMAKE_SOURCE_DIR}/AestraUI/Core ${CMAKE_SOURCE_DIR}/AestraCore/include)
add_test(NAME PolylineStrokeTest COMMAND PolylineStrokeTest)
set_tests_properties(PolylineStrokeTest PROPERTIES LABELS "ui;rendering;regression;contract:application")

add_executable(TimelineFoldTest AestraUI/TimelineFoldTest.cpp)
target_link_libraries(TimelineFoldTest PRIVATE AestraAudioCore)
target_include_directories(TimelineFoldTest PRIVATE ${CMAKE_SOURCE_DIR}/Source ${CMAKE_SOURCE_DIR}/AestraAudio/include ${CMAKE_SOURCE_DIR}/AestraCore/include)
add_test(NAME TimelineFoldTest COMMAND TimelineFoldTest)
set_tests_properties(TimelineFoldTest PROPERTIES LABELS "ui;timeline;regression;contract:application")

add_executable(SandboxBlockFifoTest AestraAudio/SandboxBlockFifoTest.cpp)
target_include_directories(SandboxBlockFifoTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraAudio/include)
add_test(NAME SandboxBlockFifoTest COMMAND SandboxBlockFifoTest)
set_tests_properties(SandboxBlockFifoTest PROPERTIES LABELS "audio;plugins;rt-safety;regression;contract:plugins")

# #1229: a missed helper deadline must not leave the sandbox a chunk late for good.
add_executable(SandboxStallResyncTest AestraAudio/SandboxStallResyncTest.cpp)
target_link_libraries(SandboxStallResyncTest PRIVATE AestraAudioCore)
target_include_directories(SandboxStallResyncTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include)
target_compile_definitions(SandboxStallResyncTest PRIVATE AESTRA_ENABLE_TEST_HOOKS)
add_test(NAME SandboxStallResyncTest COMMAND SandboxStallResyncTest)
set_tests_properties(SandboxStallResyncTest PROPERTIES LABELS "audio;plugins;rt-safety;regression;contract:plugins")

add_executable(RealtimeSharedSlotTest AestraAudio/RealtimeSharedSlotTest.cpp)
target_link_libraries(RealtimeSharedSlotTest PRIVATE Threads::Threads)
target_include_directories(RealtimeSharedSlotTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME RealtimeSharedSlotTest COMMAND RealtimeSharedSlotTest)
set_tests_properties(RealtimeSharedSlotTest PROPERTIES LABELS "audio;rt-safety;reclamation;regression;contract:realtime")

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/SamplerStereoParityTest.cpp")
    add_executable(SamplerStereoParityTest AestraAudio/SamplerStereoParityTest.cpp)
    target_link_libraries(SamplerStereoParityTest PRIVATE AestraAudio)
    target_include_directories(SamplerStereoParityTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME SamplerStereoParityTest COMMAND SamplerStereoParityTest)
    set_tests_properties(SamplerStereoParityTest PROPERTIES LABELS "audio;sampler;regression;contract:audio")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/SamplerReleaseAllTest.cpp")
    add_executable(SamplerReleaseAllTest AestraAudio/SamplerReleaseAllTest.cpp)
    target_link_libraries(SamplerReleaseAllTest PRIVATE AestraAudio)
    target_include_directories(SamplerReleaseAllTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME SamplerReleaseAllTest COMMAND SamplerReleaseAllTest)
    set_tests_properties(SamplerReleaseAllTest PROPERTIES LABELS "audio;sampler;regression;contract:audio")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/SamplerCutSelfTest.cpp")
    add_executable(SamplerCutSelfTest AestraAudio/SamplerCutSelfTest.cpp)
    target_link_libraries(SamplerCutSelfTest PRIVATE AestraAudio)
    target_include_directories(SamplerCutSelfTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME SamplerCutSelfTest COMMAND SamplerCutSelfTest)
    set_tests_properties(SamplerCutSelfTest PROPERTIES LABELS "audio;sampler;regression;contract:audio")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/RoutingContractTest.cpp")
    add_executable(RoutingContractTest AestraAudio/RoutingContractTest.cpp)
    target_link_libraries(RoutingContractTest PRIVATE AestraAudio)
    target_include_directories(RoutingContractTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME RoutingContractTest COMMAND RoutingContractTest)
    set_tests_properties(RoutingContractTest PROPERTIES LABELS "audio;routing;contract:audio")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/RoutingModelTest.cpp")
    add_executable(RoutingModelTest AestraAudio/RoutingModelTest.cpp)
    target_link_libraries(RoutingModelTest PRIVATE AestraAudio)
    target_include_directories(RoutingModelTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME RoutingModelTest COMMAND RoutingModelTest)
    set_tests_properties(RoutingModelTest PROPERTIES LABELS "audio;routing;contract:audio")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/RoutingRenderSemanticsTest.cpp")
    add_executable(RoutingRenderSemanticsTest AestraAudio/RoutingRenderSemanticsTest.cpp)
    target_link_libraries(RoutingRenderSemanticsTest PRIVATE AestraAudio)
    target_include_directories(RoutingRenderSemanticsTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME RoutingRenderSemanticsTest COMMAND RoutingRenderSemanticsTest)
    set_tests_properties(RoutingRenderSemanticsTest PROPERTIES LABELS "audio;routing;contract:audio")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/AudioPiecesTest.cpp")
    add_executable(AudioPiecesTest AestraAudio/AudioPiecesTest.cpp)
    target_include_directories(AudioPiecesTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraAudio/include)
    add_test(NAME AudioPiecesTest COMMAND AudioPiecesTest)
    set_tests_properties(AudioPiecesTest PROPERTIES LABELS "audio;clip-editor;contract:audio")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/ClipPiecesEngineTest.cpp")
    add_executable(ClipPiecesEngineTest AestraAudio/ClipPiecesEngineTest.cpp)
    target_link_libraries(ClipPiecesEngineTest PRIVATE AestraAudio)
    target_include_directories(ClipPiecesEngineTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_SOURCE_DIR}/Source/Core
    )
    add_test(NAME ClipPiecesEngineTest COMMAND ClipPiecesEngineTest)
    set_tests_properties(ClipPiecesEngineTest PROPERTIES LABELS "audio;clip-editor;regression;contract:audio")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/AudioPiecesEditTest.cpp")
    add_executable(AudioPiecesEditTest AestraAudio/AudioPiecesEditTest.cpp)
    target_link_libraries(AudioPiecesEditTest PRIVATE AestraAudio)
    target_include_directories(AudioPiecesEditTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraAudio/include)
    add_test(NAME AudioPiecesEditTest COMMAND AudioPiecesEditTest)
    set_tests_properties(AudioPiecesEditTest PROPERTIES LABELS "audio;clip-editor;contract:audio")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/PatternContentEditDuringPlaybackTest.cpp")
    add_executable(PatternContentEditDuringPlaybackTest AestraAudio/PatternContentEditDuringPlaybackTest.cpp)
    target_link_libraries(PatternContentEditDuringPlaybackTest PRIVATE AestraAudio)
    target_include_directories(PatternContentEditDuringPlaybackTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME PatternContentEditDuringPlaybackTest COMMAND PatternContentEditDuringPlaybackTest)
    set_tests_properties(PatternContentEditDuringPlaybackTest
        PROPERTIES LABELS "audio;playback;regression;contract:audio")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/PatternEditLaggingRefillTest.cpp")
    add_executable(PatternEditLaggingRefillTest AestraAudio/PatternEditLaggingRefillTest.cpp)
    target_link_libraries(PatternEditLaggingRefillTest PRIVATE AestraAudio)
    target_include_directories(PatternEditLaggingRefillTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME PatternEditLaggingRefillTest COMMAND PatternEditLaggingRefillTest)
    set_tests_properties(PatternEditLaggingRefillTest
        PROPERTIES LABELS "audio;playback;regression;contract:audio")
endif()

# V83-KEY2 (FD-76): the project key and the global transpose; key-following units sound transposed.
add_executable(GlobalTransposePlaybackTest AestraAudio/GlobalTransposePlaybackTest.cpp)
target_link_libraries(GlobalTransposePlaybackTest PRIVATE AestraAudio)
target_include_directories(GlobalTransposePlaybackTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME GlobalTransposePlaybackTest COMMAND GlobalTransposePlaybackTest)
set_tests_properties(GlobalTransposePlaybackTest PROPERTIES TIMEOUT 120 LABELS "audio;playback;contract:audio")

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/PatternLateRefillTest.cpp")
    add_executable(PatternLateRefillTest AestraAudio/PatternLateRefillTest.cpp)
    target_link_libraries(PatternLateRefillTest PRIVATE AestraAudio)
    target_include_directories(PatternLateRefillTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME PatternLateRefillTest COMMAND PatternLateRefillTest)
    set_tests_properties(PatternLateRefillTest
        PROPERTIES LABELS "audio;playback;regression;contract:audio")
endif()

add_executable(TimelineLoopSchedulingTest AestraAudio/TimelineLoopSchedulingTest.cpp)
target_link_libraries(TimelineLoopSchedulingTest PRIVATE AestraAudio)
target_include_directories(TimelineLoopSchedulingTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME TimelineLoopSchedulingTest COMMAND TimelineLoopSchedulingTest)
set_tests_properties(TimelineLoopSchedulingTest PROPERTIES LABELS "audio;playback;timeline;regression;contract:audio")

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/PatternRepeatPlaybackTest.cpp")
    add_executable(PatternRepeatPlaybackTest AestraAudio/PatternRepeatPlaybackTest.cpp)
    target_link_libraries(PatternRepeatPlaybackTest PRIVATE AestraAudio)
    target_include_directories(PatternRepeatPlaybackTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME PatternRepeatPlaybackTest COMMAND PatternRepeatPlaybackTest)
    set_tests_properties(PatternRepeatPlaybackTest
        PROPERTIES LABELS "audio;playback;regression;contract:audio")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/PatternPlacementTest.cpp")
    add_executable(PatternPlacementTest AestraAudio/PatternPlacementTest.cpp)
    target_include_directories(PatternPlacementTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraAudio/include)
    add_test(NAME PatternPlacementTest COMMAND PatternPlacementTest)
    set_tests_properties(PatternPlacementTest PROPERTIES LABELS "audio;playback;regression;contract:audio")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/NoteExpressionTest.cpp")
    add_executable(NoteExpressionTest AestraAudio/NoteExpressionTest.cpp)
    target_link_libraries(NoteExpressionTest PRIVATE AestraAudio)
    target_include_directories(NoteExpressionTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME NoteExpressionTest COMMAND NoteExpressionTest)
    set_tests_properties(NoteExpressionTest PROPERTIES LABELS "audio;playback;regression;contract:audio")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/SamplerLoopModeTest.cpp")
    add_executable(SamplerLoopModeTest AestraAudio/SamplerLoopModeTest.cpp)
    target_link_libraries(SamplerLoopModeTest PRIVATE AestraAudio)
    target_include_directories(SamplerLoopModeTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME SamplerLoopModeTest COMMAND SamplerLoopModeTest)
    set_tests_properties(SamplerLoopModeTest PROPERTIES LABELS "audio;sampler;loop;regression;contract:audio")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/SamplerVelocityCurveTest.cpp")
    add_executable(SamplerVelocityCurveTest AestraAudio/SamplerVelocityCurveTest.cpp)
    target_link_libraries(SamplerVelocityCurveTest PRIVATE AestraAudio)
    target_include_directories(SamplerVelocityCurveTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME SamplerVelocityCurveTest COMMAND SamplerVelocityCurveTest)
    set_tests_properties(SamplerVelocityCurveTest PROPERTIES LABELS "audio;sampler;velocity;regression;contract:audio")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/PatternPlaybackTempoChangeTest.cpp")
    add_executable(PatternPlaybackTempoChangeTest AestraAudio/PatternPlaybackTempoChangeTest.cpp)
    target_link_libraries(PatternPlaybackTempoChangeTest PRIVATE AestraAudio)
    target_include_directories(PatternPlaybackTempoChangeTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Playback
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME PatternPlaybackTempoChangeTest COMMAND PatternPlaybackTempoChangeTest)
    set_tests_properties(PatternPlaybackTempoChangeTest PROPERTIES LABELS "audio;transport;pattern;regression;contract:audio")
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/SeekAndRetimeTest.cpp")
    add_executable(SeekAndRetimeTest AestraAudio/SeekAndRetimeTest.cpp)
    target_link_libraries(SeekAndRetimeTest PRIVATE AestraAudio)
    target_include_directories(SeekAndRetimeTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Playback
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME SeekAndRetimeTest COMMAND SeekAndRetimeTest)
    set_tests_properties(SeekAndRetimeTest PROPERTIES LABELS "audio;transport;pattern;regression;contract:audio")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/PatternSliceSchedulingTest.cpp")
    add_executable(PatternSliceSchedulingTest AestraAudio/PatternSliceSchedulingTest.cpp)
    target_link_libraries(PatternSliceSchedulingTest PRIVATE AestraAudio)
    target_include_directories(PatternSliceSchedulingTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Playback
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME PatternSliceSchedulingTest COMMAND PatternSliceSchedulingTest)
    set_tests_properties(PatternSliceSchedulingTest PROPERTIES LABELS "audio;pattern;regression;contract:audio")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/MuteSoloCommandRebuildTest.cpp")
    add_executable(MuteSoloCommandRebuildTest AestraAudio/MuteSoloCommandRebuildTest.cpp)
    target_link_libraries(MuteSoloCommandRebuildTest PRIVATE AestraAudio)
    target_include_directories(MuteSoloCommandRebuildTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Commands
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME MuteSoloCommandRebuildTest COMMAND MuteSoloCommandRebuildTest)
    set_tests_properties(MuteSoloCommandRebuildTest PROPERTIES LABELS "audio;mixer;regression;contract:audio")
endif()

# Timeline track-header mute/solo is undoable (owner, 21 Nov 2026)
add_executable(LaneMuteSoloUndoTest Commands/LaneMuteSoloUndoTest.cpp)
target_link_libraries(LaneMuteSoloUndoTest PRIVATE AestraAudio)
target_include_directories(LaneMuteSoloUndoTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Commands)
add_test(NAME LaneMuteSoloUndoTest COMMAND LaneMuteSoloUndoTest)
set_tests_properties(LaneMuteSoloUndoTest PROPERTIES LABELS "audio;mixer;regression;contract:audio")

# Sinc Interpolator Benchmark
add_executable(AestraSincBenchmark AestraAudio/SincBenchmark.cpp)
target_link_libraries(AestraSincBenchmark PRIVATE AestraAudioCore)


# MiMoClaw listening pack generators
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/ListeningPack002.cpp")
    add_executable(AestraListeningPack002 AestraAudio/ListeningPack002.cpp)
    target_link_libraries(AestraListeningPack002 PRIVATE AestraAudio)
    target_include_directories(AestraListeningPack002 PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/ListeningPack003.cpp")
    add_executable(AestraListeningPack003 AestraAudio/ListeningPack003.cpp)
    target_link_libraries(AestraListeningPack003 PRIVATE AestraAudio)
    target_include_directories(AestraListeningPack003 PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/ListeningPack004.cpp")
    add_executable(AestraListeningPack004 AestraAudio/ListeningPack004.cpp)
    target_link_libraries(AestraListeningPack004 PRIVATE AestraAudio)
    target_include_directories(AestraListeningPack004 PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
endif()

# Stress benchmark companion used by dsp-benchmark workflow
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/AestraStressTest.cpp")
    add_executable(AestraStressTest Integration/AestraStressTest.cpp)
    target_link_libraries(AestraStressTest PRIVATE AestraAudioCore)
    target_include_directories(AestraStressTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
endif()

# Waveform Lock Test
add_executable(AestraWaveformLockTest
    AestraAudio/WaveformLockTest.cpp
    ${CMAKE_SOURCE_DIR}/AestraAudio/src/IO/WaveformCache.cpp
)
target_link_libraries(AestraWaveformLockTest PRIVATE AestraAudio)
if(AESTRA_ENABLE_EXPERIMENTAL_TESTS)
    add_test(NAME AestraWaveformLockTest COMMAND AestraWaveformLockTest)
    set_tests_properties(AestraWaveformLockTest PROPERTIES LABELS "experimental;unstable;contract:application")
else()
    message(STATUS "AestraWaveformLockTest built but not registered (set AESTRA_ENABLE_EXPERIMENTAL_TESTS=ON to enable)")
endif()

# Waveform Cache Correctness Test
add_executable(AestraWaveformCacheTest
    AestraAudio/WaveformCacheTest.cpp
    ${CMAKE_SOURCE_DIR}/AestraAudio/src/IO/WaveformCache.cpp
)
target_link_libraries(AestraWaveformCacheTest PRIVATE AestraAudio)
if(AESTRA_ENABLE_EXPERIMENTAL_TESTS)
    add_test(NAME AestraWaveformCacheTest COMMAND AestraWaveformCacheTest)
    set_tests_properties(AestraWaveformCacheTest PROPERTIES LABELS "experimental;unstable;contract:audio")
else()
    message(STATUS "AestraWaveformCacheTest built but not registered (set AESTRA_ENABLE_EXPERIMENTAL_TESTS=ON to enable)")
endif()

# Atomic Save Test (self-contained filesystem atomic-write smoke test)
# SPEC-capable audio memory: the PulseAudio client pool is 4 MB, not 64 MB per connection.
add_executable(PulseClientConfigTest AestraAudio/PulseClientConfigTest.cpp)
target_include_directories(PulseClientConfigTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraAudio/include)
add_test(NAME PulseClientConfigTest COMMAND PulseClientConfigTest)
set_tests_properties(PulseClientConfigTest PROPERTIES LABELS "audio;regression;performance;contract:audio")

add_executable(AestraAtomicSaveTest AestraAudio/AtomicSaveTest.cpp)
target_link_libraries(AestraAtomicSaveTest PRIVATE)
add_test(NAME AestraAtomicSaveTest COMMAND AestraAtomicSaveTest)
set_tests_properties(AestraAtomicSaveTest PROPERTIES LABELS "contract:durability")

# Deferred destruction / resource reclamation test
add_executable(AestraGarbageCollectorTest AestraAudio/GarbageCollectorTest.cpp)
target_link_libraries(AestraGarbageCollectorTest PRIVATE AestraAudio)
target_include_directories(AestraGarbageCollectorTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraGarbageCollectorTest COMMAND AestraGarbageCollectorTest)
set_tests_properties(AestraGarbageCollectorTest PROPERTIES LABELS "audio;memory;reclamation;contract:realtime")

# Connection/ScopedCallback regression tests
add_executable(AestraConnectionTest AestraAudio/ConnectionTest.cpp)
target_link_libraries(AestraConnectionTest PRIVATE)
target_include_directories(AestraConnectionTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraCore/include
    ${CMAKE_SOURCE_DIR}
)
add_test(NAME AestraConnectionTest COMMAND AestraConnectionTest)
set_tests_properties(AestraConnectionTest PROPERTIES LABELS "audio;regression;contract:audio")

# EffectChain Snapshot Test (Pass 1: immutable snapshot type)
add_executable(AestraEffectChainSnapshotTest AestraAudio/EffectChainSnapshotTest.cpp)
target_link_libraries(AestraEffectChainSnapshotTest PRIVATE AestraAudio)
target_include_directories(AestraEffectChainSnapshotTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraEffectChainSnapshotTest COMMAND AestraEffectChainSnapshotTest)
set_tests_properties(AestraEffectChainSnapshotTest PROPERTIES LABELS "audio;plugin;contract:plugins")

# An insert's dry/wet knob and on/off switch: no cancelled frequencies, no clicks, no old echoes.
add_executable(EffectChainDryWetTest AestraAudio/EffectChainDryWetTest.cpp)
target_link_libraries(EffectChainDryWetTest PRIVATE AestraAudio)
target_include_directories(EffectChainDryWetTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME EffectChainDryWetTest COMMAND EffectChainDryWetTest)
set_tests_properties(EffectChainDryWetTest PROPERTIES LABELS "audio;plugin;contract:plugins")

# The sound an open plugin editor draws: captured by the chain, read by the UI without locks
add_executable(PluginPictureFeedTest AestraAudio/PluginPictureFeedTest.cpp)
target_link_libraries(PluginPictureFeedTest PRIVATE AestraAudio)
target_include_directories(PluginPictureFeedTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME PluginPictureFeedTest COMMAND PluginPictureFeedTest)
set_tests_properties(PluginPictureFeedTest PROPERTIES LABELS "audio;plugin;contract:plugins")

# Stretch-to-Target (V8-W1, SPEC-001): the generator and ranker, checked against hand-worked rankings.
add_executable(StretchTargetsTest AestraAudio/StretchTargetsTest.cpp)
target_include_directories(StretchTargetsTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraAudio/include)
add_test(NAME StretchTargetsTest COMMAND StretchTargetsTest)
set_tests_properties(StretchTargetsTest PROPERTIES LABELS "audio;clips;contract:audio")

# Dynamic insert slots (V8-S3): the chain grows past ten without breaking RT-safety,
# slot-index addressing, automation identity or the project format.
add_executable(AestraEffectChainDynamicSlotsTest AestraAudio/EffectChainDynamicSlotsTest.cpp)
target_link_libraries(AestraEffectChainDynamicSlotsTest PRIVATE AestraAudio)
target_include_directories(AestraEffectChainDynamicSlotsTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraEffectChainDynamicSlotsTest COMMAND AestraEffectChainDynamicSlotsTest)
set_tests_properties(AestraEffectChainDynamicSlotsTest PROPERTIES LABELS "audio;plugin;contract:plugins")

add_executable(AestraEffectChainStateVersionTest AestraAudio/EffectChainStateVersionTest.cpp)
target_link_libraries(AestraEffectChainStateVersionTest PRIVATE AestraAudio)
target_include_directories(AestraEffectChainStateVersionTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraEffectChainStateVersionTest COMMAND AestraEffectChainStateVersionTest)
set_tests_properties(AestraEffectChainStateVersionTest PROPERTIES LABELS "audio;plugin;serialization;contract:durability")

# AudioEngine EffectChain prepare regression test
add_executable(AestraAudioEngineEffectChainPrepareTest AestraAudio/AudioEngineEffectChainPrepareTest.cpp)
target_link_libraries(AestraAudioEngineEffectChainPrepareTest PRIVATE AestraAudio)
target_include_directories(AestraAudioEngineEffectChainPrepareTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraAudioEngineEffectChainPrepareTest COMMAND AestraAudioEngineEffectChainPrepareTest)
set_tests_properties(AestraAudioEngineEffectChainPrepareTest PROPERTIES LABELS "audio;plugin;regression;contract:plugins")

# The plugin helper's availability check and the wording of a failed external plugin load (founder: Surge XT drop did nothing)
add_executable(PluginHostStatusTest AestraAudio/PluginHostStatusTest.cpp)
target_link_libraries(PluginHostStatusTest PRIVATE AestraAudio)
target_include_directories(PluginHostStatusTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME PluginHostStatusTest COMMAND PluginHostStatusTest)
set_tests_properties(PluginHostStatusTest PROPERTIES LABELS "audio;plugin;regression;contract:plugins")

# Plugin insert/remove graph invalidation regression tests
add_executable(AestraPluginGraphInvalidationTest AestraAudio/PluginGraphInvalidationTest.cpp)
target_link_libraries(AestraPluginGraphInvalidationTest PRIVATE AestraAudio)
target_include_directories(AestraPluginGraphInvalidationTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME PluginInsertTakesEffectWithoutClipMoveTest COMMAND AestraPluginGraphInvalidationTest)
add_test(NAME PluginRemoveTakesEffectWithoutClipMoveTest COMMAND AestraPluginGraphInvalidationTest)
set_tests_properties(PluginInsertTakesEffectWithoutClipMoveTest PluginRemoveTakesEffectWithoutClipMoveTest
    PROPERTIES LABELS "audio;plugin;regression;contract:audio")

# AestraMixerChannelScratchBufferTest was removed with MixerChannel::processAudio
# in the v0.7.1 dead-code pass. It was the only caller of that path, so it was
# testing code production never ran -- coverage of a route the audio never took.
# The live route (EffectChain -> getEffectChainSnapshot -> AudioGraphBuilder ->
# renderGraph) is covered by EffectChainSnapshotTest,
# EffectChainInstanceIdentityTest, MasterEffectChainTest and
# PluginGraphInvalidationTest, which is why removing it opens no real gap.

# .ogg and .opus files open whole, in preview and while streaming; damaged ones are refused or cut short, never a crash.
add_executable(OggDecodersTest AestraAudio/OggDecodersTest.cpp)
target_link_libraries(OggDecodersTest PRIVATE AestraAudio)
target_include_directories(OggDecodersTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
target_compile_definitions(OggDecodersTest PRIVATE AESTRA_OGG_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/ogg")
add_test(NAME OggDecodersTest COMMAND OggDecodersTest)
set_tests_properties(OggDecodersTest PROPERTIES LABELS "audio;decode;contract:audio")

# Transient shaper material tests (P-1, TS-3)
add_executable(AestraTransientTest AestraAudio/AestraTransientTest.cpp)
target_link_libraries(AestraTransientTest PRIVATE AestraAudio)
target_include_directories(AestraTransientTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraTransientTest COMMAND AestraTransientTest)
set_tests_properties(AestraTransientTest PROPERTIES LABELS "audio;plugin;contract:audio")

# RenderSummary: the numbers AestraHeadless --check judges a render by (levels,
# DC, clipping, NaN/Inf, silence padding, the bit-exact hash and the golden diff).
add_executable(RenderSummaryTest AestraAudio/RenderSummaryTest.cpp)
target_link_libraries(RenderSummaryTest PRIVATE AestraAudio)
target_include_directories(RenderSummaryTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME RenderSummaryTest COMMAND RenderSummaryTest)
set_tests_properties(RenderSummaryTest PROPERTIES LABELS "audio;headless;contract:audio")

# Analysis service (V8-S8): R128 loudness against EBU Tech 3341/3342 cases, true
# peak, correlation, band energy, and the cache that computes each analysis once.
add_executable(AudioAnalysisTest AestraAudio/AudioAnalysisTest.cpp)
target_link_libraries(AudioAnalysisTest PRIVATE AestraAudio)
target_include_directories(AudioAnalysisTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AudioAnalysisTest COMMAND AudioAnalysisTest)
set_tests_properties(AudioAnalysisTest PROPERTIES LABELS "audio;analysis;headless;contract:audio")

# Reference measurements for Audition's tools (FD-26, V81-AU2): PLR, stereo width and mono
# problems, section detection, level matching, tonal balance.
add_executable(ReferenceAnalysisTest AestraAudio/ReferenceAnalysisTest.cpp)
target_link_libraries(ReferenceAnalysisTest PRIVATE AestraAudio)
target_include_directories(ReferenceAnalysisTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME ReferenceAnalysisTest COMMAND ReferenceAnalysisTest)
set_tests_properties(ReferenceAnalysisTest PROPERTIES LABELS "audio;analysis;headless;contract:audio")

# #845 regression: recording in a session with existing clips + patterns
add_executable(RecordingSessionContentTest AestraAudio/RecordingSessionContentTest.cpp)
target_link_libraries(RecordingSessionContentTest PRIVATE AestraAudio)
target_include_directories(RecordingSessionContentTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME RecordingSessionContentTest COMMAND RecordingSessionContentTest)
set_tests_properties(RecordingSessionContentTest PROPERTIES LABELS "audio;recording;regression;contract:audio")

# #855: non-finite hardware input must not poison capture rings or takes
add_executable(RecordingInputSanitizeTest AestraAudio/RecordingInputSanitizeTest.cpp)
target_link_libraries(RecordingInputSanitizeTest PRIVATE AestraAudio)
target_include_directories(RecordingInputSanitizeTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME RecordingInputSanitizeTest COMMAND RecordingInputSanitizeTest)
set_tests_properties(RecordingInputSanitizeTest PROPERTIES LABELS "audio;recording;regression;contract:audio")

# A pair of inputs records in stereo (FD-114)
add_executable(StereoRecordingTest AestraAudio/StereoRecordingTest.cpp)
target_link_libraries(StereoRecordingTest PRIVATE AestraAudio)
target_include_directories(StereoRecordingTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME StereoRecordingTest COMMAND StereoRecordingTest)
set_tests_properties(StereoRecordingTest PROPERTIES LABELS "audio;recording;contract:audio")

# Punch in and out (FD-114)
add_executable(PunchRecordTest AestraAudio/PunchRecordTest.cpp)
target_link_libraries(PunchRecordTest PRIVATE AestraAudio)
target_include_directories(PunchRecordTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME PunchRecordTest COMMAND PunchRecordTest)
set_tests_properties(PunchRecordTest PROPERTIES LABELS "audio;recording;contract:audio")

# The Record button's tooltip names what it would record (FD-114)
add_executable(RecordHintTest AestraAudio/RecordHintTest.cpp)
target_link_libraries(RecordHintTest PRIVATE AestraAudio)
target_include_directories(RecordHintTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME RecordHintTest COMMAND RecordHintTest)
set_tests_properties(RecordHintTest PROPERTIES LABELS "audio;midi;recording;contract:audio")

# Record MIDI: a take of notes lands on the timeline (FD-114)
add_executable(RecordNotesTakeTest AestraAudio/RecordNotesTakeTest.cpp)
target_link_libraries(RecordNotesTakeTest PRIVATE AestraAudio)
target_include_directories(RecordNotesTakeTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME RecordNotesTakeTest COMMAND RecordNotesTakeTest)
set_tests_properties(RecordNotesTakeTest PROPERTIES LABELS "audio;midi;recording;contract:audio")


# AudioEngineDiagnostics Test
add_executable(AestraAudioEngineDiagnosticsTest AestraAudio/AudioEngineDiagnosticsTest.cpp)
target_link_libraries(AestraAudioEngineDiagnosticsTest PRIVATE AestraAudio)
target_include_directories(AestraAudioEngineDiagnosticsTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
)
add_test(NAME AestraAudioEngineDiagnosticsTest COMMAND AestraAudioEngineDiagnosticsTest)
set_tests_properties(AestraAudioEngineDiagnosticsTest PROPERTIES LABELS "audio;diagnostics;rt-safety;contract:realtime")

# AudioDeviceManager race/coherence coverage with a deterministic fake driver (#391)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/DeviceManagerRaceTest.cpp")
    add_executable(DeviceManagerRaceTest AestraAudio/DeviceManagerRaceTest.cpp)
    target_link_libraries(DeviceManagerRaceTest PRIVATE AestraAudio)
    target_include_directories(DeviceManagerRaceTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    find_package(Threads REQUIRED)
    target_link_libraries(DeviceManagerRaceTest PRIVATE Threads::Threads)
    add_test(NAME DeviceManagerRaceTest COMMAND DeviceManagerRaceTest)
    set_tests_properties(DeviceManagerRaceTest PROPERTIES LABELS "audio;device;rt-safety;concurrency;contract:realtime" TIMEOUT 60)
endif()

# MainThreadQueue submission failure is explicit (plugin approval bridges fail closed)
add_executable(ContentTaskQueueTest App/ContentTaskQueueTest.cpp)
target_include_directories(ContentTaskQueueTest PRIVATE ${CMAKE_SOURCE_DIR}/Source/Core)
add_test(NAME ContentTaskQueueTest COMMAND ContentTaskQueueTest)
set_tests_properties(ContentTaskQueueTest PROPERTIES LABELS "app;concurrency;contract:application" TIMEOUT 30)

add_executable(MainThreadQueueTest App/MainThreadQueueTest.cpp)
target_include_directories(MainThreadQueueTest PRIVATE ${CMAKE_SOURCE_DIR}/Source ${CMAKE_SOURCE_DIR}/Source/App)
add_test(NAME MainThreadQueueTest COMMAND MainThreadQueueTest)
set_tests_properties(MainThreadQueueTest PROPERTIES LABELS "app;concurrency;contract:application" TIMEOUT 30)

# #650 (FD-64): the wording the user sees when the audio interface drops out and returns. Header-only, no UI.
# The real audio driver is missing at startup: the manager keeps the cause and reports it with the fallback (#1274)
add_executable(DriverRegistrationFailureTest AestraAudio/DriverRegistrationFailureTest.cpp)
target_link_libraries(DriverRegistrationFailureTest PRIVATE AestraAudio)
target_include_directories(DriverRegistrationFailureTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Drivers
    ${CMAKE_SOURCE_DIR}/AestraAudio/src
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME DriverRegistrationFailureTest COMMAND DriverRegistrationFailureTest)
set_tests_properties(DriverRegistrationFailureTest PROPERTIES LABELS "audio;device;regression;contract:audio" TIMEOUT 60)

add_executable(AboutPanelLayoutTest App/AboutPanelLayoutTest.cpp)
target_include_directories(AboutPanelLayoutTest PRIVATE ${CMAKE_SOURCE_DIR}/Source)
add_test(NAME AboutPanelLayoutTest COMMAND AboutPanelLayoutTest)
set_tests_properties(AboutPanelLayoutTest PROPERTIES LABELS "ui;layout;regression;contract:application" TIMEOUT 30)
add_executable(AboutMarkRestTest App/AboutMarkRestTest.cpp)
target_include_directories(AboutMarkRestTest PRIVATE ${CMAKE_SOURCE_DIR}/Source)
add_test(NAME AboutMarkRestTest COMMAND AboutMarkRestTest)
set_tests_properties(AboutMarkRestTest PROPERTIES LABELS "ui;regression;contract:application" TIMEOUT 30)

# The project loading animation's timing and geometry (header-only model, no window): runs in the headless lane.
add_executable(OldTextTest AestraAudio/OldTextTest.cpp)
aestra_utf8_file_names(OldTextTest) # as the app
target_link_libraries(OldTextTest PRIVATE AestraAudioCore AestraCore)
add_test(NAME OldTextTest COMMAND OldTextTest)
set_tests_properties(OldTextTest PROPERTIES LABELS "regression;contract:durability" TIMEOUT 30)

add_executable(ProjectLoadingMarkTest App/ProjectLoadingMarkTest.cpp)
target_include_directories(ProjectLoadingMarkTest PRIVATE ${CMAKE_SOURCE_DIR}/Source)
add_test(NAME ProjectLoadingMarkTest COMMAND ProjectLoadingMarkTest)
set_tests_properties(ProjectLoadingMarkTest PROPERTIES LABELS "ui;regression;contract:application" TIMEOUT 30)

add_executable(ReportDetailsTest App/ReportDetailsTest.cpp)
target_include_directories(ReportDetailsTest PRIVATE ${CMAKE_SOURCE_DIR}/Source)
add_test(NAME ReportDetailsTest COMMAND ReportDetailsTest)
set_tests_properties(ReportDetailsTest PROPERTIES LABELS "regression;contract:application" TIMEOUT 30)

add_executable(StartFailureTest App/StartFailureTest.cpp)
target_include_directories(StartFailureTest PRIVATE ${CMAKE_SOURCE_DIR}/Source)
add_test(NAME StartFailureTest COMMAND StartFailureTest)
set_tests_properties(StartFailureTest PROPERTIES LABELS "regression;contract:application" TIMEOUT 30)

add_executable(CrashCatcherTest App/CrashCatcherTest.cpp ${CMAKE_SOURCE_DIR}/Source/App/CrashCatcher.cpp)
target_link_libraries(CrashCatcherTest PRIVATE Threads::Threads)
if(WIN32)
    # The helper is looked for beside the program, as it is beside Aestra.
    add_dependencies(CrashCatcherTest AestraCrashHelper)
    add_custom_command(TARGET CrashCatcherTest POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:AestraCrashHelper> $<TARGET_FILE_DIR:CrashCatcherTest>)
endif()
if(TARGET AestraLicense) # the sanitizer builds leave it out
    add_executable(CrashReportTest App/CrashReportTest.cpp ${CMAKE_SOURCE_DIR}/Source/App/CrashReport.cpp)
    target_include_directories(CrashReportTest PRIVATE ${CMAKE_SOURCE_DIR}/Source)
    target_link_libraries(CrashReportTest PRIVATE AestraLicense)
    add_test(NAME CrashReportTest COMMAND CrashReportTest)
    set_tests_properties(CrashReportTest PROPERTIES LABELS "regression;contract:application" TIMEOUT 30)
endif()
add_test(NAME CrashCatcherTest COMMAND CrashCatcherTest)
set_tests_properties(CrashCatcherTest PROPERTIES LABELS "regression;contract:application" TIMEOUT 120)

add_executable(AudioDeviceNoticeTest App/AudioDeviceNoticeTest.cpp)
target_include_directories(AudioDeviceNoticeTest PRIVATE ${CMAKE_SOURCE_DIR}/Source)
add_test(NAME AudioDeviceNoticeTest COMMAND AudioDeviceNoticeTest)
set_tests_properties(AudioDeviceNoticeTest PROPERTIES LABELS "audio;device;regression;contract:application" TIMEOUT 30)

# PathologicalChaosStressTest
if(EXISTS "${CMAKE_SOURCE_DIR}/AestraAudio/PathologicalChaosStressTest.cpp")
    add_executable(AestraPathologicalChaosStressTest AestraAudio/PathologicalChaosStressTest.cpp)
    target_link_libraries(AestraPathologicalChaosStressTest PRIVATE AestraAudio)
    target_include_directories(AestraPathologicalChaosStressTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
    )
    add_test(NAME AestraPathologicalChaosStressTest COMMAND AestraPathologicalChaosStressTest)
    set_tests_properties(AestraPathologicalChaosStressTest PROPERTIES LABELS "audio;stress;rt-safety")
else()
    message(STATUS "AestraPathologicalChaosStressTest skipped (source file not found)")
endif()

# AudioQualityRegressionTest
add_executable(AestraAudioQualityRegressionTest AestraAudio/AudioQualityRegressionTest.cpp)
target_link_libraries(AestraAudioQualityRegressionTest PRIVATE AestraAudioCore)
target_include_directories(AestraAudioQualityRegressionTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraAudioQualityRegressionTest COMMAND AestraAudioQualityRegressionTest)
set_tests_properties(AestraAudioQualityRegressionTest PROPERTIES LABELS "audio;quality;regression;contract:audio")

# Playback path signal-integrity diagnostics
add_executable(AestraPlaybackPathSignalIntegrityTest AestraAudio/PlaybackPathSignalIntegrityTest.cpp)
target_link_libraries(AestraPlaybackPathSignalIntegrityTest PRIVATE AestraAudio)
add_test(NAME AestraPlaybackPathSignalIntegrityTest COMMAND AestraPlaybackPathSignalIntegrityTest)
set_tests_properties(AestraPlaybackPathSignalIntegrityTest PROPERTIES LABELS "audio;quality;regression;playback;contract:audio")

add_executable(TrackManagerMasterDuckingAuditTest AestraAudio/TrackManagerMasterDuckingAuditTest.cpp)
target_link_libraries(TrackManagerMasterDuckingAuditTest PRIVATE AestraAudio)
add_test(NAME TrackManagerMasterDuckingAuditTest COMMAND TrackManagerMasterDuckingAuditTest)
set_tests_properties(TrackManagerMasterDuckingAuditTest PROPERTIES LABELS "audio;quality;regression;playback;metering;contract:audio")

# Mute, solo and trim stay with their own track when another track is deleted or put back (AUD-04)
add_executable(TrackStateFollowsTrackTest AestraAudio/TrackStateFollowsTrackTest.cpp)
target_link_libraries(TrackStateFollowsTrackTest PRIVATE AestraAudio)
add_test(NAME TrackStateFollowsTrackTest COMMAND TrackStateFollowsTrackTest)
set_tests_properties(TrackStateFollowsTrackTest PROPERTIES LABELS "audio;mixer;regression;contract:audio")

# AudioEngine output channel safety regression test
add_executable(AestraAudioEngineOutputChannelTest AestraAudio/AudioEngineOutputChannelTest.cpp)
target_link_libraries(AestraAudioEngineOutputChannelTest PRIVATE AestraAudioCore)
target_include_directories(AestraAudioEngineOutputChannelTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraAudioEngineOutputChannelTest COMMAND AestraAudioEngineOutputChannelTest)
set_tests_properties(AestraAudioEngineOutputChannelTest PROPERTIES LABELS "audio;rt-safety;regression;contract:audio")

# Short loop: a block that wraps several times renders every pass from the loop start
add_executable(AestraShortLoopMultiWrapTest AestraAudio/ShortLoopMultiWrapTest.cpp)
target_link_libraries(AestraShortLoopMultiWrapTest PRIVATE AestraAudio)
target_include_directories(AestraShortLoopMultiWrapTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraShortLoopMultiWrapTest COMMAND AestraShortLoopMultiWrapTest)
set_tests_properties(AestraShortLoopMultiWrapTest PROPERTIES LABELS "audio;timeline;regression;contract:audio")

# Tempo change keeps the playhead on its beat (playing and stopped)
add_executable(AestraTempoChangeKeepsBeatTest AestraAudio/TempoChangeKeepsBeatTest.cpp)
target_link_libraries(AestraTempoChangeKeepsBeatTest PRIVATE AestraAudioCore)
target_include_directories(AestraTempoChangeKeepsBeatTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraTempoChangeKeepsBeatTest COMMAND AestraTempoChangeKeepsBeatTest)
set_tests_properties(AestraTempoChangeKeepsBeatTest PROPERTIES LABELS "audio;transport;regression;contract:audio")

# Sends added while the audio thread renders: send-gain storage never reallocates under it
add_executable(AestraSendGrowthDuringPlaybackTest AestraAudio/SendGrowthDuringPlaybackTest.cpp)
target_link_libraries(AestraSendGrowthDuringPlaybackTest PRIVATE AestraAudio Threads::Threads)
target_include_directories(AestraSendGrowthDuringPlaybackTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraSendGrowthDuringPlaybackTest COMMAND AestraSendGrowthDuringPlaybackTest)
set_tests_properties(AestraSendGrowthDuringPlaybackTest PROPERTIES LABELS "audio;routing;rt-safety;regression;contract:audio" TIMEOUT 120)

# Manual renders (export, bounce, Muse) never run alongside the live callback
add_executable(AestraManualRenderLeaseTest AestraAudio/ManualRenderLeaseTest.cpp)
target_link_libraries(AestraManualRenderLeaseTest PRIVATE AestraAudioCore Threads::Threads)
target_include_directories(AestraManualRenderLeaseTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraManualRenderLeaseTest COMMAND AestraManualRenderLeaseTest)
set_tests_properties(AestraManualRenderLeaseTest PROPERTIES LABELS "audio;rt-safety;export;regression;contract:audio" TIMEOUT 60)

# Transport edges: sample-accurate play start, stop releases plugin notes, play starts clean
add_executable(AestraTransportEdgesTest AestraAudio/TransportEdgesTest.cpp)
target_link_libraries(AestraTransportEdgesTest PRIVATE AestraAudio)
target_include_directories(AestraTransportEdgesTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
    ${CMAKE_SOURCE_DIR}/Tests
)
add_test(NAME AestraTransportEdgesTest COMMAND AestraTransportEdgesTest)
set_tests_properties(AestraTransportEdgesTest PROPERTIES LABELS "audio;transport;playback;regression;contract:audio" TIMEOUT 120)

# Notes keep being queued while the main loop is stuck in a present (a hidden desktop workspace)
add_executable(AestraNoteScheduleKeeperTest AestraAudio/NoteScheduleKeeperTest.cpp)
target_link_libraries(AestraNoteScheduleKeeperTest PRIVATE AestraAudio)
target_include_directories(AestraNoteScheduleKeeperTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
    ${CMAKE_SOURCE_DIR}/Tests
)
add_test(NAME AestraNoteScheduleKeeperTest COMMAND AestraNoteScheduleKeeperTest)
set_tests_properties(AestraNoteScheduleKeeperTest PROPERTIES LABELS "audio;playback;regression;contract:audio" TIMEOUT 120)

# A stop releases every sampler unit, including ones added after the engine was wired
add_executable(AestraStopReleasesLateSamplerTest AestraAudio/StopReleasesLateSamplerTest.cpp)
target_link_libraries(AestraStopReleasesLateSamplerTest PRIVATE AestraAudio)
target_include_directories(AestraStopReleasesLateSamplerTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
    ${CMAKE_SOURCE_DIR}/Tests
)
add_test(NAME AestraStopReleasesLateSamplerTest COMMAND AestraStopReleasesLateSamplerTest)
set_tests_properties(AestraStopReleasesLateSamplerTest PROPERTIES LABELS "audio;sampler;transport;regression;contract:audio" TIMEOUT 120)

# Oversized driver block: processBlock splits it into capacity-sized chunks
add_executable(AestraOversizedDriverBlockTest AestraAudio/OversizedDriverBlockTest.cpp)
target_link_libraries(AestraOversizedDriverBlockTest PRIVATE AestraAudio)
target_include_directories(AestraOversizedDriverBlockTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraOversizedDriverBlockTest COMMAND AestraOversizedDriverBlockTest)
set_tests_properties(AestraOversizedDriverBlockTest PROPERTIES LABELS "audio;rt-safety;regression;contract:audio")

# Watchdog Test (requires VST3 SDK headers)
if(EXISTS "${CMAKE_SOURCE_DIR}/AestraAudio/External/vst3sdk/pluginterfaces/vst/ivstaudioprocessor.h")
    add_executable(AestraWatchdogTest AestraAudio/WatchdogTest.cpp)
    target_link_libraries(AestraWatchdogTest PRIVATE AestraAudio)
    add_test(NAME AestraWatchdogTest COMMAND AestraWatchdogTest)
    # Labelled so label-based selection can find it. These two are the only tests in
    # the tree gated on the VST3 SDK, and they were unlabelled — so the plugin-host
    # lane compiled them and then never ran them, because its `ctest -L "plugin|clap"`
    # had nothing to match on. Compiled is not executed.
    set_tests_properties(AestraWatchdogTest PROPERTIES LABELS "plugin;vst3;watchdog;contract:plugins")
    target_include_directories(AestraWatchdogTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/External/vst3sdk
        ${CMAKE_SOURCE_DIR}/AestraAudio/External/vst3sdk/pluginterfaces
        ${CMAKE_SOURCE_DIR}/AestraAudio/External/vst3sdk/base
        ${CMAKE_SOURCE_DIR}/AestraAudio/External/vst3sdk/public.sdk
    )
else()
    message(STATUS "AestraWatchdogTest skipped (VST3 SDK headers not found)")
endif()

# Crash Test (requires VST3 SDK headers)
if(EXISTS "${CMAKE_SOURCE_DIR}/AestraAudio/External/vst3sdk/pluginterfaces/vst/ivstaudioprocessor.h")
    add_executable(AestraCrashTest AestraAudio/CrashTest.cpp)
    target_link_libraries(AestraCrashTest PRIVATE AestraAudio)
    add_test(NAME AestraCrashTest COMMAND AestraCrashTest)
    set_tests_properties(AestraCrashTest PROPERTIES LABELS "plugin;vst3;crash;contract:plugins")
    target_include_directories(AestraCrashTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/External/vst3sdk
        ${CMAKE_SOURCE_DIR}/AestraAudio/External/vst3sdk/pluginterfaces
        ${CMAKE_SOURCE_DIR}/AestraAudio/External/vst3sdk/base
        ${CMAKE_SOURCE_DIR}/AestraAudio/External/vst3sdk/public.sdk
    )
else()
    message(STATUS "AestraCrashTest skipped (VST3 SDK headers not found)")
endif()

# Wav Loader Test
add_executable(AestraWavLoaderTest AestraAudio/WavLoaderTest.cpp)
target_link_libraries(AestraWavLoaderTest PRIVATE AestraAudio)
add_test(NAME AestraWavLoaderTest COMMAND AestraWavLoaderTest)
set_tests_properties(AestraWavLoaderTest PROPERTIES LABELS "contract:audio")

# Arsenal content-type transition regression
add_executable(ArsenalUnitGroupTest AestraAudio/ArsenalUnitGroupTest.cpp)
target_link_libraries(ArsenalUnitGroupTest PRIVATE AestraAudio)
add_test(NAME ArsenalUnitGroupTest COMMAND ArsenalUnitGroupTest)
set_tests_properties(ArsenalUnitGroupTest PROPERTIES LABELS "arsenal;regression;contract:application")
# The piano roll writes notes only under an Arsenal unit that exists (missing-unit warnings on load).
add_executable(EditingUnitTest AestraAudio/EditingUnitTest.cpp)
target_link_libraries(EditingUnitTest PRIVATE AestraAudio)
add_test(NAME EditingUnitTest COMMAND EditingUnitTest)
set_tests_properties(EditingUnitTest PROPERTIES LABELS "arsenal;pianoroll;regression;contract:application")
add_executable(ArsenalUnitTypeTransitionTest AestraAudio/ArsenalUnitTypeTransitionTest.cpp)
target_link_libraries(ArsenalUnitTypeTransitionTest PRIVATE AestraAudio)
add_test(NAME ArsenalUnitTypeTransitionTest COMMAND ArsenalUnitTypeTransitionTest)
set_tests_properties(ArsenalUnitTypeTransitionTest PROPERTIES LABELS "audio;arsenal;unit-type;contract:audio")

# Audition Engine lifecycle regression
add_executable(AestraAuditionEngineLifecycleTest AestraAudio/AuditionEngineLifecycleTest.cpp)
target_link_libraries(AestraAuditionEngineLifecycleTest PRIVATE AestraAudio)
add_test(NAME AestraAuditionEngineLifecycleTest COMMAND AestraAuditionEngineLifecycleTest)
set_tests_properties(AestraAuditionEngineLifecycleTest PROPERTIES LABELS "contract:application")

# A pause during a pending Audition decode must survive the decode landing (preview takeover pauses Audition).
add_executable(AuditionPendingDecodePauseTest AestraAudio/AuditionPendingDecodePauseTest.cpp)
target_link_libraries(AuditionPendingDecodePauseTest PRIVATE AestraAudio)
add_test(NAME AuditionPendingDecodePauseTest COMMAND AuditionPendingDecodePauseTest)
set_tests_properties(AuditionPendingDecodePauseTest PROPERTIES LABELS "audio;audition;preview;contract:audio")

# Synchronised dual playback in the Audition engine (V81-E2, FD-26).
add_executable(AuditionDualPlaybackTest AestraAudio/AuditionDualPlaybackTest.cpp)
target_link_libraries(AuditionDualPlaybackTest PRIVATE AestraAudio)
add_test(NAME AuditionDualPlaybackTest COMMAND AuditionDualPlaybackTest)
set_tests_properties(AuditionDualPlaybackTest PROPERTIES LABELS "audio;audition;contract:audio")

# A reference longer than the mix is cut where the mix ends, with no buzz (owner, 16 Nov 2026).
add_executable(AuditionReferenceEndTest AestraAudio/AuditionReferenceEndTest.cpp)
target_link_libraries(AuditionReferenceEndTest PRIVATE AestraAudio)
add_test(NAME AuditionReferenceEndTest COMMAND AuditionReferenceEndTest)
set_tests_properties(AuditionReferenceEndTest PROPERTIES LABELS "audio;audition;regression;contract:audio")

# What is measured is what is heard: a longer reference is trimmed to the mix before it is compared.
add_executable(AuditionCompareTrimTest Integration/AuditionCompareTrimTest.cpp)
target_link_libraries(AuditionCompareTrimTest PRIVATE AestraAudio)
target_include_directories(AuditionCompareTrimTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
    ${CMAKE_SOURCE_DIR}/Source
)
add_test(NAME AuditionCompareTrimTest COMMAND AuditionCompareTrimTest)
set_tests_properties(AuditionCompareTrimTest PROPERTIES LABELS "audio;audition;regression;contract:audio")

add_executable(PreviewAuditionGainParityTest AestraAudio/PreviewAuditionGainParityTest.cpp)
target_link_libraries(PreviewAuditionGainParityTest PRIVATE AestraAudio)
add_test(NAME PreviewAuditionGainParityTest COMMAND PreviewAuditionGainParityTest)
set_tests_properties(PreviewAuditionGainParityTest PROPERTIES LABELS "audio;preview;audition;gain;regression;contract:audio")

add_executable(PreviewStopDuringDecodeTest AestraAudio/PreviewStopDuringDecodeTest.cpp)
target_link_libraries(PreviewStopDuringDecodeTest PRIVATE AestraAudio)
add_test(NAME PreviewStopDuringDecodeTest COMMAND PreviewStopDuringDecodeTest)
set_tests_properties(PreviewStopDuringDecodeTest PROPERTIES LABELS "audio;preview;regression;contract:audio")

# A version's bounce plays on the shared preview voice, whole, in every view (the Versions dock's play button).
add_executable(VersionBouncePreviewTest AestraAudio/VersionBouncePreviewTest.cpp)
target_link_libraries(VersionBouncePreviewTest PRIVATE AestraAudio)
add_test(NAME VersionBouncePreviewTest COMMAND VersionBouncePreviewTest)
set_tests_properties(VersionBouncePreviewTest PROPERTIES LABELS "audio;preview;versions;regression;contract:audio")

# Follow tempo in the preview: comes in on the song's next bar, hits on its beats.
add_executable(PreviewInTimeTest AestraAudio/PreviewInTimeTest.cpp)
target_link_libraries(PreviewInTimeTest PRIVATE AestraAudio)
add_test(NAME PreviewInTimeTest COMMAND PreviewInTimeTest)
set_tests_properties(PreviewInTimeTest PROPERTIES TIMEOUT 60 LABELS "audio;preview;tempo;contract:audio")

# Device Manager Test (Windows only)
if(WIN32 AND AESTRA_ENABLE_RUNTIME_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/DeviceManagerTest.cpp")
    add_executable(AestraDeviceManagerTest AestraAudio/DeviceManagerTest.cpp)
    target_link_libraries(AestraDeviceManagerTest PRIVATE AestraAudio)
    target_link_libraries(AestraDeviceManagerTest PRIVATE avrt)
    add_test(NAME RuntimeAestraDeviceManagerTest COMMAND AestraDeviceManagerTest)
    set_tests_properties(RuntimeAestraDeviceManagerTest PROPERTIES LABELS "Runtime;audio;device")
elseif(WIN32)
    message(STATUS "AestraDeviceManagerTest skipped in deterministic test mode (set AESTRA_ENABLE_RUNTIME_TESTS=ON to enable)")
endif()

# Audio Callback Test
add_executable(AestraAudioCallbackTest AestraAudio/AudioCallbackTest.cpp)
target_link_libraries(AestraAudioCallbackTest PRIVATE AestraAudio)
if(AESTRA_ENABLE_EXPERIMENTAL_TESTS)
    add_test(NAME AestraAudioCallbackTest COMMAND AestraAudioCallbackTest)
    set_tests_properties(AestraAudioCallbackTest PROPERTIES LABELS "experimental;unstable;contract:core")
else()
    message(STATUS "AestraAudioCallbackTest built but not registered (set AESTRA_ENABLE_EXPERIMENTAL_TESTS=ON to enable)")
endif()

# Oscillator Test
add_executable(AestraOscillatorTest AestraAudio/OscillatorTest.cpp)
target_link_libraries(AestraOscillatorTest PRIVATE AestraAudio)
target_compile_definitions(AestraOscillatorTest PRIVATE AESTRA_HEADLESS)
add_test(NAME AestraOscillatorTest COMMAND AestraOscillatorTest)
set_tests_properties(AestraOscillatorTest PROPERTIES LABELS "contract:audio")

# Automation Stress Test
add_executable(AutomationStressTest AestraAudio/AutomationStressTest.cpp)
target_link_libraries(AutomationStressTest PRIVATE AestraAudio)
target_compile_definitions(AutomationStressTest PRIVATE AESTRA_HEADLESS)
add_test(NAME AutomationStressTest COMMAND AutomationStressTest)
set_tests_properties(AutomationStressTest PROPERTIES LABELS "contract:audio")

# Arsenal Parameter Stress Test (requires runtime plugin system)
if(TARGET AestraAudioCore AND TARGET AestraPremiumPlugins)
    add_executable(ArsenalParameterStressTest AestraAudio/ArsenalParameterStressTest.cpp)
    if(UNIX AND NOT APPLE)
        target_link_libraries(ArsenalParameterStressTest PRIVATE
            -Wl,--start-group -Wl,--whole-archive AestraRumble -Wl,--no-whole-archive AestraAudioCore -Wl,--end-group
        )
    else()
        target_link_libraries(ArsenalParameterStressTest PRIVATE AestraPremiumPlugins AestraAudioCore)
    endif()
    target_compile_definitions(ArsenalParameterStressTest PRIVATE AESTRA_HEADLESS)
    if(AESTRA_ENABLE_RUNTIME_TESTS)
        add_test(NAME ArsenalParameterStressTest COMMAND ArsenalParameterStressTest)
        set_tests_properties(ArsenalParameterStressTest PROPERTIES LABELS "arsenal;plugins;runtime;contract:plugins")
    else()
        message(STATUS "ArsenalParameterStressTest built but not registered (set AESTRA_ENABLE_RUNTIME_TESTS=ON to enable)")
    endif()
endif()

# Mixer Bus Stress Test
add_executable(MixerBusStressTest AestraAudio/MixerBusStressTest.cpp)
target_link_libraries(MixerBusStressTest PRIVATE AestraAudio)
target_compile_definitions(MixerBusStressTest PRIVATE AESTRA_HEADLESS)
add_test(NAME MixerBusStressTest COMMAND MixerBusStressTest)
set_tests_properties(MixerBusStressTest PROPERTIES LABELS "contract:audio")

# Mixer Bus Test
add_executable(AestraMixerBusTest AestraAudio/MixerBusTest.cpp)
target_link_libraries(AestraMixerBusTest PRIVATE AestraAudio)
target_compile_definitions(AestraMixerBusTest PRIVATE AESTRA_HEADLESS)
add_test(NAME AestraMixerBusTest COMMAND AestraMixerBusTest)
set_tests_properties(AestraMixerBusTest PROPERTIES LABELS "contract:audio")

# AestraUUID Test (header-only, no audio hardware required)
add_executable(AestraUUIDTest AestraAudio/AestraUUIDTest.cpp)
target_link_libraries(AestraUUIDTest PRIVATE AestraAudioCore)
target_include_directories(AestraUUIDTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraUUIDTest COMMAND AestraUUIDTest)
set_tests_properties(AestraUUIDTest PROPERTIES LABELS "audio;uuid;contract:core")

# Arsenal route-mode compatibility test
add_executable(ArsenalRouteModeCompatibilityTest AestraAudio/ArsenalRouteModeCompatibilityTest.cpp)
target_link_libraries(ArsenalRouteModeCompatibilityTest PRIVATE AestraAudioCore)
target_include_directories(ArsenalRouteModeCompatibilityTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME ArsenalRouteModeCompatibilityTest COMMAND ArsenalRouteModeCompatibilityTest)
set_tests_properties(ArsenalRouteModeCompatibilityTest PROPERTIES LABELS "audio;arsenal;contract:audio")

# Arsenal processing context routing test
add_executable(ArsenalProcessingContextRoutingTest AestraAudio/ArsenalProcessingContextRoutingTest.cpp)
target_link_libraries(ArsenalProcessingContextRoutingTest PRIVATE AestraAudioCore)
target_include_directories(ArsenalProcessingContextRoutingTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME ArsenalProcessingContextRoutingTest COMMAND ArsenalProcessingContextRoutingTest)
set_tests_properties(ArsenalProcessingContextRoutingTest PROPERTIES LABELS "audio;arsenal;contract:audio")

# Stable unit-to-mixer routing and arrangement independence regression test
add_executable(UnitMixerRoutingTest AestraAudio/UnitMixerRoutingTest.cpp)
target_link_libraries(UnitMixerRoutingTest PRIVATE AestraAudioCore)
target_include_directories(UnitMixerRoutingTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME UnitMixerRoutingTest COMMAND UnitMixerRoutingTest)
set_tests_properties(UnitMixerRoutingTest PROPERTIES LABELS "audio;arsenal;routing;contract:audio")

# Arsenal route-mode project round-trip compatibility test
add_executable(ArsenalRouteModeRoundTripTest
    AestraAudio/ArsenalRouteModeRoundTripTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
)
target_link_libraries(ArsenalRouteModeRoundTripTest PRIVATE AestraAudio)
target_include_directories(ArsenalRouteModeRoundTripTest PRIVATE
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
add_test(NAME ArsenalRouteModeRoundTripTest COMMAND ArsenalRouteModeRoundTripTest)
set_tests_properties(ArsenalRouteModeRoundTripTest PROPERTIES LABELS "audio;arsenal;roundtrip;contract:durability")

# Arsenal route-mode policy contract test (Phase 2B)
add_executable(ArsenalRouteModePolicyTest AestraAudio/ArsenalRouteModePolicyTest.cpp)
target_link_libraries(ArsenalRouteModePolicyTest PRIVATE AestraAudioCore)
target_include_directories(ArsenalRouteModePolicyTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME ArsenalRouteModePolicyTest COMMAND ArsenalRouteModePolicyTest)
set_tests_properties(ArsenalRouteModePolicyTest PROPERTIES LABELS "audio;arsenal;policy;contract:application")

if(NOT WIN32)
    add_executable(PluginScannerSigpipeTest AestraAudio/PluginScannerSigpipeTest.cpp)
    target_link_libraries(PluginScannerSigpipeTest PRIVATE AestraAudioCore)
    target_include_directories(PluginScannerSigpipeTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    if(AESTRA_HAS_CLAP)
        target_compile_definitions(PluginScannerSigpipeTest PRIVATE AESTRA_TEST_HAS_CLAP=1)
    endif()
    add_test(NAME PluginScannerSigpipeTest COMMAND PluginScannerSigpipeTest)
    set_tests_properties(PluginScannerSigpipeTest PROPERTIES LABELS "audio;plugin;security;contract:security")
endif()

# First-load trust approval for third-party plugins from untrusted paths (SEC-RTM-005)
add_executable(PluginFirstLoadApprovalTest AestraAudio/PluginFirstLoadApprovalTest.cpp)
target_link_libraries(PluginFirstLoadApprovalTest PRIVATE AestraAudioCore)
target_include_directories(PluginFirstLoadApprovalTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
    ${CMAKE_SOURCE_DIR}/Tests
)
add_test(NAME PluginFirstLoadApprovalTest COMMAND PluginFirstLoadApprovalTest)
set_tests_properties(PluginFirstLoadApprovalTest PROPERTIES LABELS "audio;plugin;security;contract:security" TIMEOUT 60)

# Arsenal bridge-mode terminology contract test (Phase 2B policy-only)
add_executable(ArsenalBridgeContractTest AestraAudio/ArsenalBridgeContractTest.cpp)
target_link_libraries(ArsenalBridgeContractTest PRIVATE AestraAudioCore)
target_include_directories(ArsenalBridgeContractTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME ArsenalBridgeContractTest COMMAND ArsenalBridgeContractTest)
set_tests_properties(ArsenalBridgeContractTest PROPERTIES LABELS "arsenal;policy;contract:application")

# Arsenal export current-policy parity guard (Phase 2C)
add_executable(ArsenalExportCurrentPolicyTest AestraAudio/ArsenalExportCurrentPolicyTest.cpp)
target_link_libraries(ArsenalExportCurrentPolicyTest PRIVATE AestraAudioCore)
target_include_directories(ArsenalExportCurrentPolicyTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME ArsenalExportCurrentPolicyTest COMMAND ArsenalExportCurrentPolicyTest)
set_tests_properties(ArsenalExportCurrentPolicyTest PROPERTIES LABELS "arsenal;policy;offline;contract:audio")

# A bounce begins where the timeline begins: the intro is not cut (owner, 16 Nov 2026).
add_executable(ExportIntroStartTest AestraAudio/ExportIntroStartTest.cpp)
target_link_libraries(ExportIntroStartTest PRIVATE AestraAudio)
target_include_directories(ExportIntroStartTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
    ${CMAKE_SOURCE_DIR}/Tests
)
add_test(NAME ExportIntroStartTest COMMAND ExportIntroStartTest)
set_tests_properties(ExportIntroStartTest PROPERTIES LABELS "audio;offline;regression;contract:audio")

# An export at another rate keeps the pitch (owner, 16 Nov 2026).
add_executable(ExportPitchAcrossRatesTest AestraAudio/ExportPitchAcrossRatesTest.cpp)
target_link_libraries(ExportPitchAcrossRatesTest PRIVATE AestraAudio)
target_include_directories(ExportPitchAcrossRatesTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
    ${CMAKE_SOURCE_DIR}/Tests
)
add_test(NAME ExportPitchAcrossRatesTest COMMAND ExportPitchAcrossRatesTest)
set_tests_properties(ExportPitchAcrossRatesTest PROPERTIES LABELS "audio;offline;regression;contract:audio")

# Every plugin is told the rate it really plays at (26 Dec 2026).
add_executable(PluginSampleRateTest AestraAudio/PluginSampleRateTest.cpp)
target_link_libraries(PluginSampleRateTest PRIVATE AestraAudio)
target_include_directories(PluginSampleRateTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
    ${CMAKE_SOURCE_DIR}/Tests
)
add_test(NAME PluginSampleRateTest COMMAND PluginSampleRateTest)
set_tests_properties(PluginSampleRateTest PROPERTIES LABELS "audio;offline;regression;contract:audio")

# Arsenal live/export parity hardening test (Phase 3)
add_executable(ArsenalExportLiveParityTest AestraAudio/ArsenalExportLiveParityTest.cpp)
target_link_libraries(ArsenalExportLiveParityTest PRIVATE AestraAudio)
target_include_directories(ArsenalExportLiveParityTest PRIVATE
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
add_test(NAME ArsenalExportLiveParityTest COMMAND ArsenalExportLiveParityTest)
set_tests_properties(ArsenalExportLiveParityTest PROPERTIES LABELS "arsenal;offline;policy;regression;contract:audio")

# The audio thread reads the Arsenal snapshot through the real-time reader, never getAudioSnapshot()
add_executable(ArsenalSnapshotRealtimeReadTest AestraAudio/ArsenalSnapshotRealtimeReadTest.cpp)
target_link_libraries(ArsenalSnapshotRealtimeReadTest PRIVATE AestraAudio)
target_include_directories(ArsenalSnapshotRealtimeReadTest PRIVATE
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
add_test(NAME ArsenalSnapshotRealtimeReadTest COMMAND ArsenalSnapshotRealtimeReadTest)
set_tests_properties(ArsenalSnapshotRealtimeReadTest PROPERTIES LABELS "arsenal;rt-safety;regression;contract:audio")

# Arsenal bridge metadata round-trip persistence guard (Phase 2D)
add_executable(ArsenalBridgeModeRoundTripTest AestraAudio/ArsenalBridgeModeRoundTripTest.cpp)
target_link_libraries(ArsenalBridgeModeRoundTripTest PRIVATE AestraAudioCore)
target_include_directories(ArsenalBridgeModeRoundTripTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME ArsenalBridgeModeRoundTripTest COMMAND ArsenalBridgeModeRoundTripTest)
set_tests_properties(ArsenalBridgeModeRoundTripTest PROPERTIES LABELS "arsenal;policy;roundtrip;contract:durability")

# Roles: what a sound or track is in the song (Connected Understanding, owner brief 16 Nov 2026).
add_executable(MusicalRoleTest AestraAudio/MusicalRoleTest.cpp)
target_include_directories(MusicalRoleTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraAudio/include)
add_test(NAME MusicalRoleTest COMMAND MusicalRoleTest)
set_tests_properties(MusicalRoleTest PROPERTIES LABELS "audio;roles;policy;contract:application")

add_executable(MusicalRoleProjectTest AestraAudio/MusicalRoleProjectTest.cpp)
target_link_libraries(MusicalRoleProjectTest PRIVATE AestraAudioCore)
target_include_directories(MusicalRoleProjectTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME MusicalRoleProjectTest COMMAND MusicalRoleProjectTest)
set_tests_properties(MusicalRoleProjectTest PROPERTIES LABELS "audio;roles;roundtrip;undo;contract:durability")

# "Create a Drum Bus": sounds that share a role share a bus, in one undoable step (owner brief 16 Nov 2026).
add_executable(RoleBusTest AestraAudio/RoleBusTest.cpp)
target_link_libraries(RoleBusTest PRIVATE AestraAudioCore)
target_include_directories(RoleBusTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME RoleBusTest COMMAND RoleBusTest)
set_tests_properties(RoleBusTest PROPERTIES LABELS "audio;roles;routing;undo;contract:application")

# Sample Rate Converter Test
add_executable(AestraSampleRateConverterTest AestraAudio/SampleRateConverterTest.cpp)
target_link_libraries(AestraSampleRateConverterTest PRIVATE AestraAudio)
target_compile_definitions(AestraSampleRateConverterTest PRIVATE AESTRA_SRC_TEST_ACCESS=1)
if(AESTRA_ENABLE_EXPERIMENTAL_TESTS)
    add_test(NAME AestraSampleRateConverterTest COMMAND AestraSampleRateConverterTest)
    set_tests_properties(AestraSampleRateConverterTest PROPERTIES LABELS "experimental;unstable;contract:audio")
else()
    message(STATUS "AestraSampleRateConverterTest built but not registered (set AESTRA_ENABLE_EXPERIMENTAL_TESTS=ON to enable)")
endif()

# Recording Path Test (headless, no audio hardware required)
# FD-14 PR-1: Track model + lane ownership + load-time migration.
add_executable(TrackOwnershipTest
    AestraAudio/TrackOwnershipTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
)
target_link_libraries(TrackOwnershipTest PRIVATE AestraAudio)
target_include_directories(TrackOwnershipTest PRIVATE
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
add_test(NAME TrackOwnershipTest COMMAND TrackOwnershipTest)
set_tests_properties(TrackOwnershipTest PROPERTIES LABELS "audio;tracks;migration;contract:audio")

add_executable(RecordingPathTest
    AestraAudio/RecordingPathTest.cpp

    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
)
target_link_libraries(RecordingPathTest PRIVATE AestraAudio)
target_include_directories(RecordingPathTest PRIVATE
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
add_test(NAME RecordingPathTest COMMAND RecordingPathTest)
set_tests_properties(RecordingPathTest PROPERTIES LABELS "audio;recording;regression;contract:audio")

# Count-in → recording contract (the count-in/recording sweep): Record → Count-in
# → Recording starts, with capture aligned to the post-count-in beat.
add_executable(CountInRecordingTest
    AestraAudio/CountInRecordingTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
)
target_link_libraries(CountInRecordingTest PRIVATE AestraAudio)
target_include_directories(CountInRecordingTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
    ${CMAKE_SOURCE_DIR}/Source
    ${CMAKE_SOURCE_DIR}/Tests
)
add_test(NAME CountInRecordingTest COMMAND CountInRecordingTest)
set_tests_properties(CountInRecordingTest PROPERTIES LABELS "audio;recording;count-in;regression;contract:audio")

# Aestra never deletes a recorded take: songs in one folder share its Recordings folder.
add_executable(RecordingsKeptTest
    AestraAudio/RecordingsKeptTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
)
target_link_libraries(RecordingsKeptTest PRIVATE AestraAudio)
target_include_directories(RecordingsKeptTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
    ${CMAKE_SOURCE_DIR}/Source
    ${CMAKE_SOURCE_DIR}/Tests
)
add_test(NAME RecordingsKeptTest COMMAND RecordingsKeptTest)
set_tests_properties(RecordingsKeptTest PROPERTIES LABELS "audio;recording;project;regression;contract:durability")

# Mixer knob state fidelity (Extra Session 2026-08-21): trim/pan/width must
# survive save/reopen exactly.
add_executable(MixerSerializationTest
    AestraAudio/MixerSerializationTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
)
target_link_libraries(MixerSerializationTest PRIVATE AestraAudio)
target_include_directories(MixerSerializationTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
    ${CMAKE_SOURCE_DIR}/Source
    ${CMAKE_SOURCE_DIR}/Tests
)
add_test(NAME MixerSerializationTest COMMAND MixerSerializationTest)
set_tests_properties(MixerSerializationTest PROPERTIES LABELS "audio;mixer;serialization;regression;contract:audio")

# Phase 2 baseline of the Track/Lane/Channel migration (vault: ownership
# the current channel-based reality that the migration intentionally changes.
add_executable(RecordingBaselineTest
    AestraAudio/RecordingBaselineTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
)
target_link_libraries(RecordingBaselineTest PRIVATE AestraAudio)
target_include_directories(RecordingBaselineTest PRIVATE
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
add_test(NAME RecordingBaselineTest COMMAND RecordingBaselineTest)
set_tests_properties(RecordingBaselineTest PROPERTIES LABELS "audio;recording;baseline;contract:audio")

add_executable(RecordingTakeLengthTest
    AestraAudio/RecordingTakeLengthTest.cpp
)
target_link_libraries(RecordingTakeLengthTest PRIVATE AestraAudio)
target_include_directories(RecordingTakeLengthTest PRIVATE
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
add_test(NAME RecordingTakeLengthTest COMMAND RecordingTakeLengthTest)
set_tests_properties(RecordingTakeLengthTest PROPERTIES LABELS "audio;recording;regression;durability;contract:audio")

add_executable(RecordTakeInPlaceTest
    AestraAudio/RecordTakeInPlaceTest.cpp
)
target_link_libraries(RecordTakeInPlaceTest PRIVATE AestraAudioCore)
target_include_directories(RecordTakeInPlaceTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME RecordTakeInPlaceTest COMMAND RecordTakeInPlaceTest)
set_tests_properties(RecordTakeInPlaceTest PROPERTIES LABELS "audio;recording;routing;regression;contract:audio")

# Loop record: one take per pass of the timeline loop.
add_executable(LoopRecordTest
    AestraAudio/LoopRecordTest.cpp
)
target_link_libraries(LoopRecordTest PRIVATE AestraAudio)
target_include_directories(LoopRecordTest PRIVATE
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
add_test(NAME LoopRecordTest COMMAND LoopRecordTest)
set_tests_properties(LoopRecordTest PROPERTIES LABELS "audio;recording;regression;contract:audio")

# FD-14 phase-5: lane deletion is undoable and identity-stable (DeleteLaneCommand).
add_executable(DeleteLaneCommandTest
    AestraAudio/DeleteLaneCommandTest.cpp
)
target_link_libraries(DeleteLaneCommandTest PRIVATE AestraAudio)
target_include_directories(DeleteLaneCommandTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Commands
)
add_test(NAME DeleteLaneCommandTest COMMAND DeleteLaneCommandTest)
set_tests_properties(DeleteLaneCommandTest PROPERTIES LABELS "audio;lanes;command;contract:audio")

# Clip Movement Contract (§23, freeze 2026-08-18): cross-track moves keep clip
# identity; automation bags never follow clips.
add_executable(ClipMovementContractTest
    AestraAudio/ClipMovementContractTest.cpp
)
target_link_libraries(ClipMovementContractTest PRIVATE AestraAudio)
target_include_directories(ClipMovementContractTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Commands
)
add_test(NAME ClipMovementContractTest COMMAND ClipMovementContractTest)
set_tests_properties(ClipMovementContractTest PROPERTIES LABELS "audio;lanes;movement;contract:audio")
set_tests_properties(RecordingPathTest PROPERTIES LABELS "audio;recording;headless;contract:application")


# =============================================================================
# Audio Quality Tests (S-Tier validation suite, Spec §3, §8, §15)
# =============================================================================

# Summing Engine Test — Verifies N-track digital summing accuracy
# against mathematical reference. Pass: RMS error < -140 dB.
add_executable(SummingEngineTest AestraAudio/SummingEngineTest.cpp)
target_link_libraries(SummingEngineTest PRIVATE AestraAudio)
target_include_directories(SummingEngineTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME SummingEngineTest COMMAND SummingEngineTest)
set_tests_properties(SummingEngineTest PROPERTIES LABELS "audio;quality;summing;s-tier;contract:audio")

# Golden Reference Test — Signal-level regression against in-memory
# mathematical reference for 1kHz, 440Hz, 10kHz, and impulse signals.
add_executable(GoldenReferenceTest AestraAudio/GoldenReferenceTest.cpp)
target_link_libraries(GoldenReferenceTest PRIVATE AestraAudio)
target_include_directories(GoldenReferenceTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME GoldenReferenceTest COMMAND GoldenReferenceTest)
set_tests_properties(GoldenReferenceTest PROPERTIES LABELS "audio;quality;golden;s-tier;contract:audio")

# Golden Audio Regression — analytic golden cases for the render path:
# silence/empty project, impulse via master, multi-track gain+pan mix.
# Harness: Tests/AestraAudio/GoldenAudio/GoldenAudioHarness.h.
# Policy doc: Aestra-Internals: aestra-docs/audio-integrity-infrastructure.md.
add_executable(GoldenAudioRegressionTest AestraAudio/GoldenAudioRegressionTest.cpp)
target_link_libraries(GoldenAudioRegressionTest PRIVATE AestraAudio)
target_include_directories(GoldenAudioRegressionTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME GoldenAudioRegressionTest COMMAND GoldenAudioRegressionTest)
set_tests_properties(GoldenAudioRegressionTest PROPERTIES LABELS "audio;quality;golden;integrity;s-tier;contract:audio" TIMEOUT 180)

# Metronome restart regression — transport restart edges must clear retained
# click tails and rebase beat scheduling from the applied RT transport position.
add_executable(MetronomeRestartTest AestraAudio/MetronomeRestartTest.cpp)
target_link_libraries(MetronomeRestartTest PRIVATE AestraAudio)
target_include_directories(MetronomeRestartTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Playback
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME MetronomeRestartTest COMMAND MetronomeRestartTest)
set_tests_properties(MetronomeRestartTest PROPERTIES LABELS "audio;metronome;transport;regression;contract:audio" TIMEOUT 120)

# Count-in lifecycle through the audio command queue (count-in/recording sweep):
# the engine renders the configured count-in beats and clears when done — the
# signal the app polls to start recording.
add_executable(CountInEngineTest AestraAudio/CountInEngineTest.cpp)
target_link_libraries(CountInEngineTest PRIVATE AestraAudio)
target_include_directories(CountInEngineTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Playback
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME CountInEngineTest COMMAND CountInEngineTest)
set_tests_properties(CountInEngineTest PROPERTIES LABELS "audio;metronome;count-in;record;regression;contract:audio" TIMEOUT 120)

# Realtime/Export Parity — realtime processBlock output vs offline
# bounceRangeToWav output for the same session, plus the preview-ducking
# export-contamination probe. Doc: Aestra-Internals: aestra-docs/audio-integrity-infrastructure.md.
add_executable(RealtimeExportParityTest AestraAudio/RealtimeExportParityTest.cpp)
target_link_libraries(RealtimeExportParityTest PRIVATE AestraAudio)
target_include_directories(RealtimeExportParityTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME RealtimeExportParityTest COMMAND RealtimeExportParityTest)
set_tests_properties(RealtimeExportParityTest PROPERTIES LABELS "audio;quality;export;parity;integrity;s-tier;contract:audio" TIMEOUT 180)

# V8-W4 graph renderer: the exporter's own loop with an in-memory block sink. The memory render
# is bit-identical to the file render, matches live playback, renders sub-ranges, and a stopping
# sink leaves nothing behind.
add_executable(GraphRenderBufferTest AestraAudio/GraphRenderBufferTest.cpp)
target_link_libraries(GraphRenderBufferTest PRIVATE AestraAudio)
target_include_directories(GraphRenderBufferTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME GraphRenderBufferTest COMMAND GraphRenderBufferTest)
set_tests_properties(GraphRenderBufferTest PROPERTIES LABELS "audio;quality;export;parity;integrity;contract:audio" TIMEOUT 180)

# V8-W5: Bounce in Place -- the track-output tap, the bounce command, refusals,
# and that the project sounds the same before and after.
# Issue #1397: an export of a project that has not played must still contain its pattern clips.
add_executable(ExportSchedulesPatternsTest AestraAudio/ExportSchedulesPatternsTest.cpp)
target_link_libraries(ExportSchedulesPatternsTest PRIVATE AestraAudio)
target_include_directories(ExportSchedulesPatternsTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
    ${CMAKE_SOURCE_DIR}/Tests
)
add_test(NAME ExportSchedulesPatternsTest COMMAND ExportSchedulesPatternsTest)
set_tests_properties(ExportSchedulesPatternsTest PROPERTIES LABELS "audio;export;patterns;regression;contract:audio" TIMEOUT 180)

# V83-KEY3 (FD-98): what the transport bar's key pill does (set, step, move or just rename; undo).
add_executable(ProjectKeyCommandTest AestraAudio/ProjectKeyCommandTest.cpp)
target_link_libraries(ProjectKeyCommandTest PRIVATE AestraAudio)
target_include_directories(ProjectKeyCommandTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
    ${CMAKE_SOURCE_DIR}/Tests
)
add_test(NAME ProjectKeyCommandTest COMMAND ProjectKeyCommandTest)
set_tests_properties(ProjectKeyCommandTest PROPERTIES LABELS "audio;harmony;undo;contract:audio" TIMEOUT 120)

# V83-E10 (FD-94): overlapping audio clips crossfade; link, shape, undo, save and reopen.
add_executable(CrossfadeTest
    AestraAudio/CrossfadeTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
)
target_link_libraries(CrossfadeTest PRIVATE AestraAudio)
target_include_directories(CrossfadeTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
    ${CMAKE_SOURCE_DIR}/Source
    ${CMAKE_SOURCE_DIR}/Tests
)
add_test(NAME CrossfadeTest COMMAND CrossfadeTest)
set_tests_properties(CrossfadeTest PROPERTIES LABELS "audio;clips;export;undo;contract:audio" TIMEOUT 180)

# V83-E11: freeze a track, thaw it, including after a save and reopen.
add_executable(FreezeTrackTest
    AestraAudio/FreezeTrackTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
)
target_link_libraries(FreezeTrackTest PRIVATE AestraAudio)
target_include_directories(FreezeTrackTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
    ${CMAKE_SOURCE_DIR}/Source
    ${CMAKE_SOURCE_DIR}/Tests
)
add_test(NAME FreezeTrackTest COMMAND FreezeTrackTest)
set_tests_properties(FreezeTrackTest PROPERTIES LABELS "audio;clips;export;undo;contract:audio" TIMEOUT 180)

add_executable(BounceInPlaceTest AestraAudio/BounceInPlaceTest.cpp)
target_link_libraries(BounceInPlaceTest PRIVATE AestraAudio)
target_include_directories(BounceInPlaceTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME BounceInPlaceTest COMMAND BounceInPlaceTest)
set_tests_properties(BounceInPlaceTest PROPERTIES LABELS "audio;clips;export;undo;contract:audio" TIMEOUT 180)

# V8-S1: stems -- one file per sounding track, each after its fader, summing to the master.
add_executable(StemExportTest AestraAudio/StemExportTest.cpp)
target_link_libraries(StemExportTest PRIVATE AestraAudio)
target_include_directories(StemExportTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME StemExportTest COMMAND StemExportTest)
set_tests_properties(StemExportTest PROPERTIES LABELS "audio;export;stems;contract:audio" TIMEOUT 180)

# Loudness target on export: lands on the target, the true-peak ceiling caps the gain, silence is left alone.
add_executable(LoudnessExportTest AestraAudio/LoudnessExportTest.cpp)
target_link_libraries(LoudnessExportTest PRIVATE AestraAudio)
target_include_directories(LoudnessExportTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME LoudnessExportTest COMMAND LoudnessExportTest)
set_tests_properties(LoudnessExportTest PROPERTIES LABELS "audio;export;contract:audio" TIMEOUT 180)

# V8-A7: automation clips -- the operations, undo through the lane, and the project format.
add_executable(AutomationRegionsTest AestraAudio/AutomationRegionsTest.cpp)
target_link_libraries(AutomationRegionsTest PRIVATE AestraAudio)
target_include_directories(AutomationRegionsTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
    ${CMAKE_SOURCE_DIR}/Source/Core
)
add_test(NAME AutomationRegionsTest COMMAND AutomationRegionsTest)
set_tests_properties(AutomationRegionsTest PROPERTIES LABELS "audio;automation;undo;serialization;contract:audio" TIMEOUT 60)

# SPEC 3 section 1.1: panel mode (Floating/Docked, Contextual/Keep Open) -- defaults and store round trip.
add_executable(PanelPlacementTest AestraAudio/PanelPlacementTest.cpp ${CMAKE_SOURCE_DIR}/Source/Core/UISurfaceStore.cpp)
target_link_libraries(PanelPlacementTest PRIVATE AestraPlat)
target_include_directories(PanelPlacementTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Core
    ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
    ${CMAKE_SOURCE_DIR}/AestraUI/Base
    ${CMAKE_SOURCE_DIR}/AestraUI/Core
    ${CMAKE_SOURCE_DIR}/AestraCore/include
    ${CMAKE_SOURCE_DIR}/AestraPlat/include
)
add_test(NAME PanelPlacementTest COMMAND PanelPlacementTest)
set_tests_properties(PanelPlacementTest PROPERTIES LABELS "ui;panels;preferences;contract:application" TIMEOUT 60)
# SPEC 3 section 5.2 side finding: a left-trimmed MIDI clip plays its notes where they are drawn.
add_executable(TimelineMidiTrimTimingTest AestraAudio/TimelineMidiTrimTimingTest.cpp)
target_link_libraries(TimelineMidiTrimTimingTest PRIVATE AestraAudio)
target_include_directories(TimelineMidiTrimTimingTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME TimelineMidiTrimTimingTest COMMAND TimelineMidiTrimTimingTest)
set_tests_properties(TimelineMidiTrimTimingTest PROPERTIES LABELS "audio;midi;timeline;regression;contract:audio" TIMEOUT 60)

# Compact PCM sources: lossless storage and bit-identical rendering (memory: 16-bit is half of float32).
add_executable(CompactSourceAudioTest AestraAudio/CompactSourceAudioTest.cpp)
target_link_libraries(CompactSourceAudioTest PRIVATE AestraAudio)
target_include_directories(CompactSourceAudioTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME CompactSourceAudioTest COMMAND CompactSourceAudioTest)
set_tests_properties(CompactSourceAudioTest PROPERTIES LABELS "audio;memory;parity;contract:audio" TIMEOUT 180)

# Prefilter memory: streaming filter == bulk filter bit for bit; filtered copies only for played sources.
add_executable(PrefilterMemoryTest AestraAudio/PrefilterMemoryTest.cpp)
target_link_libraries(PrefilterMemoryTest PRIVATE AestraAudio)
target_include_directories(PrefilterMemoryTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME PrefilterMemoryTest COMMAND PrefilterMemoryTest)
set_tests_properties(PrefilterMemoryTest PROPERTIES LABELS "audio;memory;parity;contract:audio" TIMEOUT 300)

# Playlist Split/Trim Varispeed — split/trim keep source-domain invariants
# (durationSeconds, sourceOffsetSeconds) under Speed/Pitch varispeed (#746).
add_executable(PlaylistSplitVarispeedTest AestraAudio/PlaylistSplitVarispeedTest.cpp)
target_link_libraries(PlaylistSplitVarispeedTest PRIVATE AestraAudio)
target_include_directories(PlaylistSplitVarispeedTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME PlaylistSplitVarispeedTest COMMAND PlaylistSplitVarispeedTest)
set_tests_properties(PlaylistSplitVarispeedTest PROPERTIES LABELS "audio;model;split;trim;varispeed;contract:audio" TIMEOUT 60)

# RT Allocation Trap — overrides operator new/delete in the test binary and
# renders a session; asserts ZERO steady-state heap activity on the audio
# callback path (thread marked by ScopedRealtimeAudioThread in processBlock).
# Findings doc: Aestra-Internals: aestra-docs/rt-safety-audit.md.
add_executable(RTAllocationTrapTest AestraAudio/RTAllocationTrapTest.cpp)
target_link_libraries(RTAllocationTrapTest PRIVATE AestraAudio)
target_include_directories(RTAllocationTrapTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME RTAllocationTrapTest COMMAND RTAllocationTrapTest)
set_tests_properties(RTAllocationTrapTest PROPERTIES LABELS "audio;rt-safety;integrity;s-tier;contract:realtime" TIMEOUT 180)

# RT Guard Consolidation Test — pins the one-flag/one-reporting-call contract in
# RealtimeThreadGuard.h: ScopedRealtimeAudioThread is the only RT marker (depth
# counted, so nested guards behave), and reportRealtimeMisuse is the only
# violation report. Regression guard for R1 (#553) and T-2 (#257); fails if a
# parallel flag or counter is reintroduced.
add_executable(RTGuardConsolidationTest AestraAudio/RTGuardConsolidationTest.cpp)
target_link_libraries(RTGuardConsolidationTest PRIVATE AestraAudio)
target_include_directories(RTGuardConsolidationTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME RTGuardConsolidationTest COMMAND RTGuardConsolidationTest)
set_tests_properties(RTGuardConsolidationTest PROPERTIES LABELS "audio;rt-safety;integrity;contract:realtime" TIMEOUT 120)

# AudioEngine Ownership Test — pins the explicit-ownership contract that
# replaced the removed process-wide engine instance (R2): two live engines are
# independent, destroying one leaves the other intact, and lifetimes can be
# interleaved arbitrarily with no global registration.
add_executable(AudioEngineOwnershipTest AestraAudio/AudioEngineOwnershipTest.cpp)
target_link_libraries(AudioEngineOwnershipTest PRIVATE AestraAudio)
target_include_directories(AudioEngineOwnershipTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AudioEngineOwnershipTest COMMAND AudioEngineOwnershipTest)
set_tests_properties(AudioEngineOwnershipTest PROPERTIES LABELS "audio;engine;integrity;contract:core" TIMEOUT 120)

# RT-misuse accounting is per-engine (#885): a violation committed under one
# engine's audio thread is counted on that engine and no other.
add_executable(RtMisusePerEngineTest AestraAudio/RtMisusePerEngineTest.cpp)
target_link_libraries(RtMisusePerEngineTest PRIVATE AestraAudio)
target_include_directories(RtMisusePerEngineTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME RtMisusePerEngineTest COMMAND RtMisusePerEngineTest)
set_tests_properties(RtMisusePerEngineTest PROPERTIES LABELS "audio;engine;integrity;rt-safety;contract:core" TIMEOUT 120)

# Buffer Config Exception Safety Test (#731) — pins the exception-safety
# contract of AudioEngine::setBufferConfig: the RTConfigAdmission gate is
# released by RAII on every throwing path, and config values are published
# only after all allocations succeed, so a mid-config exception can never
# wedge or half-reconfigure the engine.
add_executable(BufferConfigExceptionSafetyTest AestraAudio/BufferConfigExceptionSafetyTest.cpp)
target_link_libraries(BufferConfigExceptionSafetyTest PRIVATE AestraAudio)
target_include_directories(BufferConfigExceptionSafetyTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME BufferConfigExceptionSafetyTest COMMAND BufferConfigExceptionSafetyTest)
set_tests_properties(BufferConfigExceptionSafetyTest PROPERTIES LABELS "audio;engine;rt-safety;contract:core" TIMEOUT 120)

# Zero-tolerance source guard (R2): fails if any AudioEngine global-instance
# mechanism (accessor, registration pointer) reappears anywhere in the tree.
add_test(NAME NoAudioEngineSingletonGuard
    COMMAND ${CMAKE_COMMAND}
        -DREPO_ROOT=${CMAKE_SOURCE_DIR}
        -P ${CMAKE_SOURCE_DIR}/Tests/Guards/no_audioengine_singleton.cmake)
set_tests_properties(NoAudioEngineSingletonGuard PROPERTIES LABELS "guard;architecture;contract:core" TIMEOUT 120)

# Self-test: runs the guard against fixture trees — every forbidden shape
# (including renamed static/global mechanisms) must fail, benign ownership
# patterns and the tracked CommandRegistry exemption (#559) must pass.
add_test(NAME NoAudioEngineSingletonGuardSelfTest
    COMMAND ${CMAKE_COMMAND}
        -DGUARD_SCRIPT=${CMAKE_SOURCE_DIR}/Tests/Guards/no_audioengine_singleton.cmake
        -DWORK_DIR=${CMAKE_BINARY_DIR}/guard_selftest
        -P ${CMAKE_SOURCE_DIR}/Tests/Guards/no_audioengine_singleton_selftest.cmake)
set_tests_properties(NoAudioEngineSingletonGuardSelfTest PROPERTIES LABELS "guard;architecture;contract:core" TIMEOUT 120)

# Zero-tolerance source guard: fails if any process() body reaches CPU feature
# detection. CPUDetection::get() is a guarded singleton whose constructor runs
# __cpuid/xgetbv — a VM exit on a virtualised host, on the callback, mid-render.
# Issue #1009. Complements check-rt-effects.sh, which cannot see a plugin that is
# not yet annotated.
add_test(NAME NoRtThreadCpuDetectionGuard
    COMMAND ${CMAKE_COMMAND}
        -DREPO_ROOT=${CMAKE_SOURCE_DIR}
        -P ${CMAKE_SOURCE_DIR}/Tests/Guards/no_rt_thread_cpu_detection.cmake)
set_tests_properties(NoRtThreadCpuDetectionGuard PROPERTIES LABELS "guard;architecture;realtime;contract:core" TIMEOUT 120)

# Self-test: the guard must actually catch the defect. A textual tripwire that
# cannot fail is worse than none, so each CPU token is injected into a fixture
# process() body — including one buried mid-body, which is where all three
# AestraVerb sites were — and benign resolve-in-initialize shapes must pass.
add_test(NAME NoRtThreadCpuDetectionGuardSelfTest
    COMMAND ${CMAKE_COMMAND}
        -DGUARD_SCRIPT=${CMAKE_SOURCE_DIR}/Tests/Guards/no_rt_thread_cpu_detection.cmake
        -DWORK_DIR=${CMAKE_BINARY_DIR}/guard_selftest_rt_cpu
        -P ${CMAKE_SOURCE_DIR}/Tests/Guards/no_rt_thread_cpu_detection_selftest.cmake)
set_tests_properties(NoRtThreadCpuDetectionGuardSelfTest PROPERTIES LABELS "guard;architecture;realtime;contract:core" TIMEOUT 120)

# User-facing text style: no em dash in a string the user reads, and every key name in a tooltip
# badge or a menu shortcut column spelled one way (Ctrl, Shift, Alt, Delete, F1..F12, Ctrl+Z / Ctrl+Y).
# Owner request 21 Dec 2026 after shortcuts were found that the app described but did not have.
# cmake -P only, so it runs under AESTRA_CI=ON with the other guards.
add_test(NAME UserTextStyleGuard
    COMMAND ${CMAKE_COMMAND}
        -DREPO_ROOT=${CMAKE_SOURCE_DIR}
        -P ${CMAKE_SOURCE_DIR}/Tests/Guards/user_text_style.cmake)
set_tests_properties(UserTextStyleGuard PROPERTIES LABELS "guard;ui;contract:application" TIMEOUT 300)

# Self-test: the guard must actually catch each defect (typed and escaped em dashes, a non-canonical badge,
# a non-canonical shortcut column) and must pass comments, log calls and ordinary parentheticals.
add_test(NAME UserTextStyleGuardSelfTest
    COMMAND ${CMAKE_COMMAND}
        -DGUARD_SCRIPT=${CMAKE_SOURCE_DIR}/Tests/Guards/user_text_style.cmake
        -DWORK_DIR=${CMAKE_BINARY_DIR}/guard_selftest_user_text
        -P ${CMAKE_SOURCE_DIR}/Tests/Guards/user_text_style_selftest.cmake)
set_tests_properties(UserTextStyleGuardSelfTest PROPERTIES LABELS "guard;ui;contract:application" TIMEOUT 300)

# V8-C14 step 4 surface-resolution ratchet: today's known R2/R4/R5/R6 violations
# are pinned as a baseline table; the build fails if any count rises, if a pattern
# spreads to a file outside the table, or if a count falls without the table being
# updated (stale baseline). Step 5 migrates the floating panels to
# resolveSurfacePlacement and drives the table toward zero, after which these
# patterns become zero-tolerance. cmake -P only: no AestraUI target dependency,
# so this runs under AESTRA_CI=ON like the audio guards.
add_test(NAME UISurfaceResolutionGuard
    COMMAND ${CMAKE_COMMAND}
        -DREPO_ROOT=${CMAKE_SOURCE_DIR}
        -P ${CMAKE_SOURCE_DIR}/Tests/Guards/ui_surface_resolution.cmake)
set_tests_properties(UISurfaceResolutionGuard PROPERTIES LABELS "guard;architecture;contract:application" TIMEOUT 120)

# Self-test: runs the guard against fixture trees — the exact baseline must pass;
# a risen count, out-of-table spread, stale (lowered) count, and the
# dragStartRect-is-counted shape must fail; the capture* names, R6 file scoping,
# and */External/* controls must pass.
add_test(NAME UISurfaceResolutionGuardSelfTest
    COMMAND ${CMAKE_COMMAND}
        -DGUARD_SCRIPT=${CMAKE_SOURCE_DIR}/Tests/Guards/ui_surface_resolution.cmake
        -DWORK_DIR=${CMAKE_BINARY_DIR}/ui_surface_guard_selftest
        -P ${CMAKE_SOURCE_DIR}/Tests/Guards/ui_surface_resolution_selftest.cmake)
set_tests_properties(UISurfaceResolutionGuardSelfTest PROPERTIES LABELS "guard;architecture;contract:application" TIMEOUT 120)

# File-size ratchet: no first-party source file may pass 1500 lines, and the
# files already over it are pinned in Tests/Guards/file_size_baseline.txt at
# their exact count. They may shrink, never grow, and a shrink must lower the
# row so the improvement is kept. The cheap half of keeping a hub from forming:
# it bounds size, not coupling.
add_test(NAME FileSizeRatchetGuard
    COMMAND ${CMAKE_COMMAND}
        -DREPO_ROOT=${CMAKE_SOURCE_DIR}
        -P ${CMAKE_SOURCE_DIR}/Tests/Guards/file_size_ratchet.cmake)
set_tests_properties(FileSizeRatchetGuard PROPERTIES LABELS "guard;architecture;contract:core" TIMEOUT 120)

# Self-test: the exact baseline and at-cap files pass; growth, a stale row, a
# row for a file now under the cap, a missing pinned file, an unpinned file over
# the cap and a malformed row each fail with their own message.
add_test(NAME FileSizeRatchetGuardSelfTest
    COMMAND ${CMAKE_COMMAND}
        -DGUARD_SCRIPT=${CMAKE_SOURCE_DIR}/Tests/Guards/file_size_ratchet.cmake
        -DWORK_DIR=${CMAKE_BINARY_DIR}/file_size_guard_selftest
        -P ${CMAKE_SOURCE_DIR}/Tests/Guards/file_size_ratchet_selftest.cmake)
set_tests_properties(FileSizeRatchetGuardSelfTest PROPERTIES LABELS "guard;architecture;contract:core" TIMEOUT 120)

# V8-G2 — the required-UI-test list must be identical in all three places it
# lives: AESTRA_REQUIRED_UI_TESTS (fails configure), ci.yml's --target list
# (decides what is BUILT) and ci.yml's -R selector (decides what is RUN).
# Nothing asserted they agreed, and the directions are not symmetric: omitting
# a test from --target fails loudly as "(Not Run)", while omitting it from -R
# fails SILENTLY — it builds, the others run, the lane is green, and the new
# test gates nothing. --no-tests=error cannot catch that, because tests did run.
# Observed on PR #945. cmake -P only: no UI target dependency, so this runs
# under AESTRA_CI=ON like the other guards.
add_test(NAME UIRequiredTestListsGuard
    COMMAND ${CMAKE_COMMAND}
        -DREPO_ROOT=${CMAKE_SOURCE_DIR}
        -P ${CMAKE_SOURCE_DIR}/Tests/Guards/ui_required_test_lists.cmake)
set_tests_properties(UIRequiredTestListsGuard PROPERTIES LABELS "guard;architecture;ui;contract:application" TIMEOUT 120)

# Self-test: an agreeing baseline must pass; each divergence direction must
# fail, including both unreadable-input cases — a guard that cannot read its
# input must not report agreement.
add_test(NAME UIRequiredTestListsGuardSelfTest
    COMMAND ${CMAKE_COMMAND}
        -DGUARD_SCRIPT=${CMAKE_SOURCE_DIR}/Tests/Guards/ui_required_test_lists.cmake
        -DWORK_DIR=${CMAKE_BINARY_DIR}/ui_required_test_lists_selftest
        -P ${CMAKE_SOURCE_DIR}/Tests/Guards/ui_required_test_lists_selftest.cmake)
set_tests_properties(UIRequiredTestListsGuardSelfTest PROPERTIES LABELS "guard;architecture;ui;contract:application" TIMEOUT 120)

# Callback Deadline Telemetry — validates AudioTelemetry::recordCallbackDuration
# (avg/worst/budget/over-budget math) synthetically, plus a live smoke over
# real processBlock timings.
add_executable(CallbackDeadlineTelemetryTest AestraAudio/CallbackDeadlineTelemetryTest.cpp)
target_link_libraries(CallbackDeadlineTelemetryTest PRIVATE AestraAudio)
target_include_directories(CallbackDeadlineTelemetryTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME CallbackDeadlineTelemetryTest COMMAND CallbackDeadlineTelemetryTest)
set_tests_properties(CallbackDeadlineTelemetryTest PROPERTIES LABELS "audio;diagnostics;deadline;integrity;contract:realtime" TIMEOUT 120)

# Sample-Rate & Buffer Truth — 96 kHz impulse exactness, 48k-clip-in-96k-engine
# SRC pitch/time truth, buffer-size independence sweep (64/193/512/1024/2048),
# sentinel overwrite guarantee, exact post-clip silence.
add_executable(SampleRateBufferTruthTest AestraAudio/SampleRateBufferTruthTest.cpp)
target_link_libraries(SampleRateBufferTruthTest PRIVATE AestraAudio)
target_include_directories(SampleRateBufferTruthTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME SampleRateBufferTruthTest COMMAND SampleRateBufferTruthTest)
set_tests_properties(SampleRateBufferTruthTest PROPERTIES LABELS "audio;quality;samplerate;buffers;integrity;s-tier;contract:audio" TIMEOUT 180)

# Audio Quality Audit — noise floor, THD+N, freq response, DC blocker, soft clipper
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/AudioQualityAuditTest.cpp")
    add_executable(AudioQualityAuditTest AestraAudio/AudioQualityAuditTest.cpp)
    target_link_libraries(AudioQualityAuditTest PRIVATE AestraAudio)
    target_include_directories(AudioQualityAuditTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME AudioQualityAuditTest COMMAND AudioQualityAuditTest)
    set_tests_properties(AudioQualityAuditTest PROPERTIES LABELS "audio;quality;audit;s-tier;contract:audio" TIMEOUT 180)
endif()

# Audio Purity Audit — transparent path, summing, buffer invariance, hidden clipping, SRC invariants
add_executable(AudioPurityAuditTest AestraAudio/AudioPurityAuditTest.cpp)
target_link_libraries(AudioPurityAuditTest PRIVATE AestraAudio)
target_include_directories(AudioPurityAuditTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/DSP
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AudioPurityAuditTest COMMAND AudioPurityAuditTest
    --report ${CMAKE_BINARY_DIR}/audio-purity-report.json
    --text-report ${CMAKE_BINARY_DIR}/audio-purity-report.txt)
set_tests_properties(AudioPurityAuditTest PROPERTIES LABELS "audio;quality;audit;purity;s-tier;contract:audio" TIMEOUT 240)

# AudioEngine Torture Test — stress harness: silence, NaN/Inf, extreme gain,
# buffer switching, sample rate switching, transport hammering, multi-track load
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/AudioEngineTortureTest.cpp")
    add_executable(AudioEngineTortureTest AestraAudio/AudioEngineTortureTest.cpp)
    target_link_libraries(AudioEngineTortureTest PRIVATE AestraAudio)
    target_include_directories(AudioEngineTortureTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    # In Debug configs the engine library keeps assert() live and
    # AudioEngine::processBlock hard-asserts on NaN/Inf, so the poisoned-input
    # cases must be skipped there. Tests compile with -UNDEBUG unconditionally
    # (see top of this file), so the test cannot detect the engine's build
    # config itself — pass it in explicitly.
    target_compile_definitions(AudioEngineTortureTest PRIVATE
        $<$<CONFIG:Debug>:AESTRA_ENGINE_ASSERTS_ACTIVE=1>)
    add_test(NAME AudioEngineTortureTest COMMAND AudioEngineTortureTest)
    set_tests_properties(AudioEngineTortureTest PROPERTIES LABELS "audio;stress;torture;s-tier;contract:audio" TIMEOUT 300)
endif()

# Export/Bounce Parity Test — Master bounce must equal sum of isolated
# track bounces to within -80 dB RMS (accounting for master stage processing).
add_executable(ExportBounceParityTest AestraAudio/ExportBounceParityTest.cpp)
target_link_libraries(ExportBounceParityTest PRIVATE AestraAudio)
target_include_directories(ExportBounceParityTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/IO
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME ExportBounceParityTest COMMAND ExportBounceParityTest)
set_tests_properties(ExportBounceParityTest PROPERTIES LABELS "audio;quality;export;s-tier;contract:audio")

# =============================================================================
# Audio Research Bench (Tests/Research)
# =============================================================================
# Scientific audio-quality measurement layer: deterministic signal generators
# (SignalLab.h) + analysis routines (AudioMeasure.h), validated against
# closed-form analytic expectations. Header-only, test-side, no engine deps.
# Doc: Aestra-Internals: aestra-docs/audio-research-bench.md.

# Measurement Core Self-Test — proves the measurement layer itself (peak, RMS,
# DC, tone fit/SINAD-style residual, THD, impulse stats, stereo correlation,
# diff forensics) against analytic math before it is used to measure DSP.
add_executable(MeasurementCoreSelfTest Research/MeasurementCoreSelfTest.cpp)
add_test(NAME MeasurementCoreSelfTest COMMAND MeasurementCoreSelfTest)
set_tests_properties(MeasurementCoreSelfTest PROPERTIES LABELS "audio;research;audio-research;contract:audio" TIMEOUT 120)

# Resampler Quality Audit — measures BOTH resampling engines: the production
# clip-playback path (Interpolators + phase accumulator, as run by
# AudioRenderer/AuditionEngine/SamplerPlugin) and the streaming polyphase
# SampleRateConverter (currently no production call sites), across a 5-pair
# rate matrix (44.1<->48, 48<->96, 44.1->96). Gates cite measured evidence;
# libsamplerate/soxr print optional non-gated diagnostics when present
# (same optional pattern as ResamplerWarTest above).
add_executable(ResamplerQualityAuditTest Research/ResamplerQualityAuditTest.cpp)
target_link_libraries(ResamplerQualityAuditTest PRIVATE AestraAudioCore)
target_include_directories(ResamplerQualityAuditTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
if(SAMPLERATE_FOUND)
    target_link_libraries(ResamplerQualityAuditTest PRIVATE ${SAMPLERATE_LIBRARIES})
    target_include_directories(ResamplerQualityAuditTest PRIVATE ${SAMPLERATE_INCLUDE_DIRS})
    target_compile_options(ResamplerQualityAuditTest PRIVATE ${SAMPLERATE_CFLAGS_OTHER})
    target_compile_definitions(ResamplerQualityAuditTest PRIVATE AESTRA_HAS_LIBSAMPLERATE=1)
endif()
if(SOXR_FOUND)
    target_link_libraries(ResamplerQualityAuditTest PRIVATE ${SOXR_LIBRARIES})
    target_include_directories(ResamplerQualityAuditTest PRIVATE ${SOXR_INCLUDE_DIRS})
    target_compile_options(ResamplerQualityAuditTest PRIVATE ${SOXR_CFLAGS_OTHER})
    target_compile_definitions(ResamplerQualityAuditTest PRIVATE AESTRA_HAS_SOXR=1)
endif()
add_test(NAME ResamplerQualityAuditTest COMMAND ResamplerQualityAuditTest)
set_tests_properties(ResamplerQualityAuditTest PROPERTIES LABELS "audio;research;audio-research;resampler;contract:audio" TIMEOUT 180)

# Anti-Alias Policy Lab (Phase 3) — test-side prototype comparison for finding F1
# (downsampling anti-aliasing): baseline legacy kernel vs an integrated ratio-aware
# cutoff-scaled sinc (Option A) vs a designed delay-compensated Kaiser prefilter
# (Option B), plus optional libsamplerate/soxr references. No production DSP is
# changed; results feed the product decision in Aestra-Internals: aestra-docs/audio-research-bench.md §9.
add_executable(AntiAliasPolicyLab Research/AntiAliasPolicyLab.cpp)
target_link_libraries(AntiAliasPolicyLab PRIVATE AestraAudioCore)
target_include_directories(AntiAliasPolicyLab PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
if(SAMPLERATE_FOUND)
    target_link_libraries(AntiAliasPolicyLab PRIVATE ${SAMPLERATE_LIBRARIES})
    target_include_directories(AntiAliasPolicyLab PRIVATE ${SAMPLERATE_INCLUDE_DIRS})
    target_compile_options(AntiAliasPolicyLab PRIVATE ${SAMPLERATE_CFLAGS_OTHER})
    target_compile_definitions(AntiAliasPolicyLab PRIVATE AESTRA_HAS_LIBSAMPLERATE=1)
endif()
if(SOXR_FOUND)
    target_link_libraries(AntiAliasPolicyLab PRIVATE ${SOXR_LIBRARIES})
    target_include_directories(AntiAliasPolicyLab PRIVATE ${SOXR_INCLUDE_DIRS})
    target_compile_options(AntiAliasPolicyLab PRIVATE ${SOXR_CFLAGS_OTHER})
    target_compile_definitions(AntiAliasPolicyLab PRIVATE AESTRA_HAS_SOXR=1)
endif()
add_test(NAME AntiAliasPolicyLab COMMAND AntiAliasPolicyLab)
set_tests_properties(AntiAliasPolicyLab PROPERTIES LABELS "audio;research;audio-research;resampler;contract:audio" TIMEOUT 300)

# Session Resampling Truth (Phase 2D) — proves the isolated resampler findings
# through the actual shipped paths: realtime playback (TrackManager ->
# AudioGraphBuilder -> AudioEngine::processBlock), offline export
# (bounceRangeToWav -> AudioExporter), PreviewEngine's own Cubic resampler,
# and SamplerPlugin pitch-shift. Needs the full engine, so it links AestraAudio
# (like SampleRateBufferTruthTest / RealtimeExportParityTest), not AestraAudioCore.
add_executable(SessionResamplingTruthTest Research/SessionResamplingTruthTest.cpp)
target_link_libraries(SessionResamplingTruthTest PRIVATE AestraAudio)
target_include_directories(SessionResamplingTruthTest PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME SessionResamplingTruthTest COMMAND SessionResamplingTruthTest)
set_tests_properties(SessionResamplingTruthTest PROPERTIES LABELS "audio;research;audio-research;resampler;contract:audio" TIMEOUT 300)

# =============================================================================
# AestraPlat Tests
# =============================================================================

# Platform DPI Test
add_executable(PlatformDPITest AestraPlat/PlatformDPITest.cpp)
target_link_libraries(PlatformDPITest PRIVATE AestraPlat)

# Platform Window Test  
add_executable(PlatformWindowTest AestraPlat/PlatformWindowTest.cpp)
target_link_libraries(PlatformWindowTest PRIVATE AestraPlat)
if(WIN32) # SDL's clipboard needs a display; the Windows one is our own code
    add_executable(ClipboardTextTest AestraPlat/ClipboardTextTest.cpp)
    target_link_libraries(ClipboardTextTest PRIVATE AestraPlat user32)
    add_test(NAME ClipboardTextTest COMMAND ClipboardTextTest)
    set_tests_properties(ClipboardTextTest PROPERTIES LABELS "platform;regression;contract:application" TIMEOUT 30 RUN_SERIAL TRUE)
endif()

# =============================================================================
# AestraUI Tests
# =============================================================================

# Text Renderer STB Space Glyph Test (Issue #121 regression test)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraUI/TextRendererSTBSpaceTest.cpp")
    add_executable(TextRendererSTBSpaceTest AestraUI/TextRendererSTBSpaceTest.cpp)
    add_test(NAME TextRendererSTBSpaceTest COMMAND TextRendererSTBSpaceTest)
    set_tests_properties(TextRendererSTBSpaceTest PROPERTIES LABELS "ui;regression;contract:application")
    message(STATUS "TextRendererSTBSpaceTest added - Issue #121 regression test")
endif()

# NUICursorService state machine (cursor unification phase 1). Compiles the
# service .cpp directly (dependency-free) so it also runs in headless builds.
add_executable(CursorServiceTest
    AestraUI/CursorServiceTest.cpp
    ${CMAKE_SOURCE_DIR}/AestraUI/Platform/NUICursorService.cpp
)
add_test(NAME CursorServiceTest COMMAND CursorServiceTest)
set_tests_properties(CursorServiceTest PROPERTIES LABELS "ui;cursor;regression;contract:application" TIMEOUT 60)

# NUITheme JSON loading test (Issue #259)
# Compiles NUITheme.cpp directly (its only deps are header-only: NUITypes.h,
# AestraJSON.h, AestraLog.h) so the test also runs in headless builds where
# AestraUI targets are disabled.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraUI/NUIThemeJSONTest.cpp")
    add_executable(NUIThemeJSONTest
        AestraUI/NUIThemeJSONTest.cpp
        ${CMAKE_SOURCE_DIR}/AestraUI/Core/NUITheme.cpp
    )
    target_include_directories(NUIThemeJSONTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME NUIThemeJSONTest COMMAND NUIThemeJSONTest)
    set_tests_properties(NUIThemeJSONTest PROPERTIES LABELS "ui;theme;contract:application")
    message(STATUS "NUIThemeJSONTest added - Issue #259 theme JSON loading test")
endif()

# safeClampFloat boundary semantics (#551). Header-only and widget-free by
# design — TrackManagerUIMath.h exists precisely so this primitive is reachable
# without linking AestraUI, which AESTRA_CI=ON disables.
add_executable(SafeClampFloatTest AestraUI/SafeClampFloatTest.cpp)
target_include_directories(SafeClampFloatTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Components
)
add_test(NAME SafeClampFloatTest COMMAND SafeClampFloatTest)
set_tests_properties(SafeClampFloatTest PROPERTIES LABELS "ui;timeline;regression;contract:application")

# TimelineSummaryCache rebuild generations (#978): the minimap holds lane colours
# back until the summary for the exact rebuild it requested is published.
# Widget-free: the cache has no UI dependencies.
add_executable(TimelineSummaryCacheGenerationTest
    AestraUI/TimelineSummaryCacheGenerationTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/Components/TimelineSummaryCache.cpp
)
target_include_directories(TimelineSummaryCacheGenerationTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Components
)
target_link_libraries(TimelineSummaryCacheGenerationTest PRIVATE Threads::Threads)
add_test(NAME TimelineSummaryCacheGenerationTest COMMAND TimelineSummaryCacheGenerationTest)
set_tests_properties(TimelineSummaryCacheGenerationTest PROPERTIES LABELS "ui;timeline;minimap;regression;contract:application")

# Mixer plugin dropdown catalog contract: metadata-driven mixer-insert
# filtering and grouping (header-only policy, no widget link).
add_executable(MixerPluginListPolicyTest AestraUI/MixerPluginListPolicyTest.cpp)
target_include_directories(MixerPluginListPolicyTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraUI
)
add_test(NAME MixerPluginListPolicyTest COMMAND MixerPluginListPolicyTest)
set_tests_properties(MixerPluginListPolicyTest PROPERTIES LABELS "ui;mixer;regression;contract:application")

# What the mixer's plugin finder lists: formats and variants folded, instruments kept out, a kind for every plugin.
# Header-only, fixtures from a real scan cache.
add_executable(PluginPaletteCatalogTest AestraUI/PluginPaletteCatalogTest.cpp)
target_include_directories(PluginPaletteCatalogTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraUI
)
add_test(NAME PluginPaletteCatalogTest COMMAND PluginPaletteCatalogTest)
set_tests_properties(PluginPaletteCatalogTest PROPERTIES LABELS "ui;mixer;regression;contract:application")

add_executable(TimelineGeometryTest AestraUI/TimelineGeometryTest.cpp)
target_include_directories(TimelineGeometryTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Components
)
add_test(NAME TimelineGeometryTest COMMAND TimelineGeometryTest)
set_tests_properties(TimelineGeometryTest PROPERTIES LABELS "ui;timeline;geometry;regression;contract:application")

# FD-50 clip look: notes drawn where they sound, the pattern-end mark, the header band's size.
add_executable(TimelineClipGeometryTest AestraUI/TimelineClipGeometryTest.cpp)
target_include_directories(TimelineClipGeometryTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Components
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
)
add_test(NAME TimelineClipGeometryTest COMMAND TimelineClipGeometryTest)
set_tests_properties(TimelineClipGeometryTest PROPERTIES LABELS "ui;timeline;geometry;regression;contract:application")

# A double-click on empty grid: where the new pattern fits, its sound, undo.
add_executable(NewPatternClipTest Commands/NewPatternClipTest.cpp)
target_link_libraries(NewPatternClipTest PRIVATE AestraAudioCore AestraCore)
target_include_directories(NewPatternClipTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraAudio/include)
add_test(NAME NewPatternClipTest COMMAND NewPatternClipTest)
set_tests_properties(NewPatternClipTest PROPERTIES LABELS "unit;pattern;undo;contract:core")

# The chain (shared pattern) and the number (clips on top of each other) on a clip's name strip.
add_executable(SplitBySoundTest AestraAudio/SplitBySoundTest.cpp)
target_link_libraries(SplitBySoundTest PRIVATE AestraAudioCore AestraCore)
target_include_directories(SplitBySoundTest PRIVATE ${CMAKE_SOURCE_DIR}/Source/Components ${CMAKE_SOURCE_DIR}/AestraAudio/include ${CMAKE_SOURCE_DIR}/AestraCore/include)
add_test(NAME SplitBySoundTest COMMAND SplitBySoundTest)
set_tests_properties(SplitBySoundTest PROPERTIES LABELS "audio;timeline;regression;contract:application")

add_executable(ClipStackTest AestraUI/ClipStackTest.cpp)
target_link_libraries(ClipStackTest PRIVATE AestraAudioCore AestraCore)
target_include_directories(ClipStackTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Components
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
)
add_test(NAME ClipStackTest COMMAND ClipStackTest)
set_tests_properties(ClipStackTest PROPERTIES LABELS "ui;timeline;regression;contract:application")

# The Patterns list: ideas, versions, copies and the pieces cutting leaves (PatternIdeas.h).
add_executable(PatternIdeasTest AestraUI/PatternIdeasTest.cpp)
target_link_libraries(PatternIdeasTest PRIVATE AestraAudioCore AestraCore)
target_include_directories(PatternIdeasTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Panels
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
)
add_test(NAME PatternIdeasTest COMMAND PatternIdeasTest)
set_tests_properties(PatternIdeasTest PROPERTIES LABELS "ui;patterns;regression;contract:application")

# FD-50 board 8: the track header's second line (what plays the track, where it goes).
add_executable(TrackHeaderTextTest AestraUI/TrackHeaderTextTest.cpp)
target_include_directories(TrackHeaderTextTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Components
)
add_test(NAME TrackHeaderTextTest COMMAND TrackHeaderTextTest)
set_tests_properties(TrackHeaderTextTest PROPERTIES LABELS "ui;timeline;regression;contract:application")

# FD-14 §10 row header geometry: the chevron owns a slot, the counter yields to the name, and the name's two lines
# are centred as one block. Header-only, so AESTRA_CI=ON cannot skip it.
add_executable(TrackHeaderLayoutTest AestraUI/TrackHeaderLayoutTest.cpp)
target_include_directories(TrackHeaderLayoutTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Components
)
add_test(NAME TrackHeaderLayoutTest COMMAND TrackHeaderLayoutTest)
set_tests_properties(TrackHeaderLayoutTest PROPERTIES LABELS "ui;timeline;layout;regression;contract:application")

# V8-X2b phase 4: the timeline's regions and track rows come from the layout
# system (TrackManagerUILayout.h); proven equal to the hand-written arithmetic
# they replaced. Header-only, so AESTRA_CI=ON cannot skip it.
add_executable(TimelineLayoutTest AestraUI/TimelineLayoutTest.cpp)
target_include_directories(TimelineLayoutTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Components
)
add_test(NAME TimelineLayoutTest COMMAND TimelineLayoutTest)
set_tests_properties(TimelineLayoutTest PROPERTIES LABELS "ui;timeline;layout;regression;contract:application")

# V8-A6: automation tension shapes a segment, and the v3->v4 migration resets pre-v4
# tension so an old project's audio does not change on load. Header-only.
add_executable(AutomationTensionTest AestraAudio/AutomationTensionTest.cpp)
target_include_directories(AutomationTensionTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AutomationTensionTest COMMAND AutomationTensionTest)
set_tests_properties(AutomationTensionTest PROPERTIES LABELS "automation;migration;regression;contract:durability")

# V8-A2: a lane edits any of its curves. Each target reads and draws on its own
# range (Pan on -1…+1, as the engine applies it), and a press reaches every
# curve's points, the edited curve's first. Header-only.
add_executable(AutomationLaneEditingTest AestraAudio/AutomationLaneEditingTest.cpp)
target_include_directories(AutomationLaneEditingTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Components
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AutomationLaneEditingTest COMMAND AutomationLaneEditingTest)
set_tests_properties(AutomationLaneEditingTest PROPERTIES LABELS "automation;ui-model;regression;contract:application")

# Button groups: one motion per kind of control (NUIButtonMotion.h).
add_executable(ButtonMotionTest AestraUI/ButtonMotionTest.cpp)
add_test(NAME ButtonMotionTest COMMAND ButtonMotionTest)
set_tests_properties(ButtonMotionTest PROPERTIES LABELS "ui;buttons;regression;contract:application")

# FD-106: the control that was pressed is the progress bar (NUIProgressFill.h).
add_executable(ProgressFillTest AestraUI/ProgressFillTest.cpp)
target_include_directories(ProgressFillTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraUI)
add_test(NAME ProgressFillTest COMMAND ProgressFillTest)
set_tests_properties(ProgressFillTest PROPERTIES LABELS "ui;buttons;progress;regression;contract:application")

# Toasts stack three high, share one wait time, and a fourth pushes the oldest off (ToastStack.h).
add_executable(ToastStackTest AestraUI/ToastStackTest.cpp)
add_test(NAME ToastStackTest COMMAND ToastStackTest)
set_tests_properties(ToastStackTest PROPERTIES LABELS "ui;toast;regression;contract:application")

# V8-X2b phase 5: the file browser's panes and chrome from the layout system
# (FileBrowserLayout.h); the folder rows are drawn and hit-tested by one rect.
add_executable(FileBrowserLayoutTest AestraUI/FileBrowserLayoutTest.cpp)
target_include_directories(FileBrowserLayoutTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Components
)
add_test(NAME FileBrowserLayoutTest COMMAND FileBrowserLayoutTest)
set_tests_properties(FileBrowserLayoutTest PROPERTIES LABELS "ui;browser;layout;regression;contract:application")

# V8-X2b criterion 4: the layout algorithms explain each rect they place
# (NUILayoutExplain.h), proven on the timeline's real layout. Header-only.
add_executable(NUILayoutExplainTest AestraUI/NUILayoutExplainTest.cpp)
target_include_directories(NUILayoutExplainTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Components
)
add_test(NAME NUILayoutExplainTest COMMAND NUILayoutExplainTest)
set_tests_properties(NUILayoutExplainTest PROPERTIES LABELS "ui;layout;regression;contract:application")

# Invisible pointer over clip context menus: a hover cursor claim made from a
# position a popup froze must not hide the real pointer (header-only rule).
add_executable(TimelineCursorClaimTest AestraUI/TimelineCursorClaimTest.cpp)
target_include_directories(TimelineCursorClaimTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Components
)
add_test(NAME TimelineCursorClaimTest COMMAND TimelineCursorClaimTest)
set_tests_properties(TimelineCursorClaimTest PROPERTIES LABELS "ui;timeline;cursor;regression;contract:application")

add_executable(TimelineInteractionPolicyTest AestraUI/TimelineInteractionPolicyTest.cpp)
target_include_directories(TimelineInteractionPolicyTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Components
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
)
add_test(NAME TimelineInteractionPolicyTest COMMAND TimelineInteractionPolicyTest)
set_tests_properties(TimelineInteractionPolicyTest PROPERTIES LABELS "ui;timeline;selection;regression;contract:application")

# Marquee drag contract (#847): ownership until matching-button release,
# pure endpoint updates (no per-move invalidation surface). Header-only and
# widget-free by design — see TimelineMarquee.h.
add_executable(TimelineMarqueeTest AestraUI/TimelineMarqueeTest.cpp)
target_include_directories(TimelineMarqueeTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Components
)
add_test(NAME TimelineMarqueeTest COMMAND TimelineMarqueeTest)
set_tests_properties(TimelineMarqueeTest PROPERTIES LABELS "ui;timeline;selection;regression;contract:application")

# SPEC 3 §3.4: every requestable cursor style has overlay artwork (the pencil drew the arrow).
add_executable(NUICursorRegistryTest AestraUI/NUICursorRegistryTest.cpp)
target_include_directories(NUICursorRegistryTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraUI/Core
    ${CMAKE_SOURCE_DIR}/AestraUI/Platform
)
add_test(NAME NUICursorRegistryTest COMMAND NUICursorRegistryTest)
set_tests_properties(NUICursorRegistryTest PROPERTIES LABELS "ui;cursor;regression;contract:application")

# SPEC 3 §3.4: a hovered widget hands the cursor back once, never on every outside move.
add_executable(NUIHoverCursorClaimTest AestraUI/NUIHoverCursorClaimTest.cpp)
target_include_directories(NUIHoverCursorClaimTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraUI/Core
    ${CMAKE_SOURCE_DIR}/AestraUI/Platform
)
add_test(NAME NUIHoverCursorClaimTest COMMAND NUIHoverCursorClaimTest)
set_tests_properties(NUIHoverCursorClaimTest PROPERTIES LABELS "ui;cursor;regression;contract:application")

# Clip contrast contract: waveform ink must stay brighter than the clip body it
# is drawn on, for every lane identity and both selection states.
add_executable(TimelineClipContrastTest AestraUI/TimelineClipContrastTest.cpp)
target_include_directories(TimelineClipContrastTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraUI
    ${CMAKE_SOURCE_DIR}/AestraUI/Core
)
add_test(NAME TimelineClipContrastTest COMMAND TimelineClipContrastTest)
set_tests_properties(TimelineClipContrastTest PROPERTIES LABELS "ui;timeline;color;regression;contract:application")

# Settings persistence policy (#648). Same shape as SafeClampFloatTest above:
# header-only and widget-free so the decision that was destroying saved device
# ids is reachable without linking AestraUI, which AESTRA_CI=ON disables.
add_executable(SettingsPersistencePolicyTest AestraUI/SettingsPersistencePolicyTest.cpp)
target_include_directories(SettingsPersistencePolicyTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Settings
)
add_test(NAME SettingsPersistencePolicyTest COMMAND SettingsPersistencePolicyTest)
set_tests_properties(SettingsPersistencePolicyTest PROPERTIES LABELS "ui;settings;regression;contract:application")

# V8-G3b: UI tests are gated on the option that owns the AestraUI subtree, not
# on target existence, so a missing UI target fails configure instead of
# silently dropping coverage (FD-19: the absence of failures is not the
# presence of coverage).
function(aestra_require_ui_targets test_name)
    foreach(_target IN LISTS ARGN)
        if(NOT TARGET ${_target})
            message(FATAL_ERROR "${test_name} requires ${_target}, but it is not defined although AESTRA_ENABLE_UI is ON")
        endif()
    endforeach()
endfunction()

# FD-14 §10: a collapsed track's take lanes have no row but still hold clips. The minimap keeps them
# present and paints them as ghost ink (dashed, half height, desaturated) so they never read as a lane
# you can see. Paint contract, not just the flag.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(TimelineMinimapGhostTest AestraUI_Core)
    add_executable(TimelineMinimapGhostTest
        AestraUI/TimelineMinimapGhostTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapRenderer.cpp
    )
    target_link_libraries(TimelineMinimapGhostTest PRIVATE AestraUI_Core)
    target_include_directories(TimelineMinimapGhostTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
    )
    add_test(NAME TimelineMinimapGhostTest COMMAND TimelineMinimapGhostTest)
    set_tests_properties(TimelineMinimapGhostTest PROPERTIES LABELS "ui;timeline;minimap;regression;contract:application")
endif()
if(NOT AESTRA_ENABLE_UI)
    message(STATUS "UI tests not configured: AESTRA_ENABLE_UI is OFF")
endif()

if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(NUIThemeConsistencyTest AestraUI_Core)
    add_executable(NUIThemeConsistencyTest AestraUI/NUIThemeConsistencyTest.cpp)
    target_link_libraries(NUIThemeConsistencyTest PRIVATE AestraUI_Core)
    add_test(NAME NUIThemeConsistencyTest COMMAND NUIThemeConsistencyTest)
    set_tests_properties(NUIThemeConsistencyTest PROPERTIES LABELS "ui;theme;consistency;contract:application")
endif()

if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(NUIKitThemesTest AestraUI_Core)
    add_executable(NUIKitThemesTest AestraUI/NUIKitThemesTest.cpp)
    target_link_libraries(NUIKitThemesTest PRIVATE AestraUI_Core)
    target_include_directories(NUIKitThemesTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraUI/Graphics)
    add_test(NAME NUIKitThemesTest COMMAND NUIKitThemesTest)
    set_tests_properties(NUIKitThemesTest PROPERTIES LABELS "ui;theme;consistency;contract:application")
endif()

if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(NUIContextMenuInteractionTest AestraUI_Core)
    aestra_require_ui_targets(ModalDialogInteractionTest AestraUI_Core)
    add_executable(NUIContextMenuInteractionTest AestraUI/NUIContextMenuInteractionTest.cpp)
    target_link_libraries(NUIContextMenuInteractionTest PRIVATE AestraUI_Core)
    target_include_directories(NUIContextMenuInteractionTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
    )
    add_test(NAME NUIContextMenuInteractionTest COMMAND NUIContextMenuInteractionTest)
    set_tests_properties(NUIContextMenuInteractionTest PROPERTIES LABELS "ui;menu;input;regression;contract:application")

    add_executable(ModalDialogInteractionTest
        AestraUI/ModalDialogInteractionTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Settings/ConfirmationDialog.cpp
        ${CMAKE_SOURCE_DIR}/Source/Settings/RecoveryDialog.cpp
    )
    target_link_libraries(ModalDialogInteractionTest PRIVATE AestraUI_Core AestraCore)
    target_include_directories(ModalDialogInteractionTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Settings
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ModalDialogInteractionTest COMMAND ModalDialogInteractionTest)
    set_tests_properties(ModalDialogInteractionTest PROPERTIES LABELS "ui;modal;input;regression;contract:application")
endif()

# KeyboardNoteInput Test — musical-typing translation logic (header-only, no
# UI targets needed, runs headless on every lane).
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraUI/KeyboardNoteInputTest.cpp")
    add_executable(KeyboardNoteInputTest AestraUI/KeyboardNoteInputTest.cpp)
    target_include_directories(KeyboardNoteInputTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/Source/Core
    )
    add_test(NAME KeyboardNoteInputTest COMMAND KeyboardNoteInputTest)
    set_tests_properties(KeyboardNoteInputTest PROPERTIES LABELS "ui;input;midi;contract:application")
endif()

# PianoRollToolbarDropdownTest - title-bar Pattern/Unit/Snap controls drop down (contract:* labels).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(PianoRollToolbarDropdownTest AestraUI_Core AestraUI_Platform)
    add_executable(PianoRollToolbarDropdownTest AestraUI/PianoRollToolbarDropdownTest.cpp)
    target_link_libraries(PianoRollToolbarDropdownTest PRIVATE AestraUI_Core AestraUI_Platform)
    target_include_directories(PianoRollToolbarDropdownTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Common
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_SOURCE_DIR}/AestraPlat/include
        ${CMAKE_SOURCE_DIR}/Tests
    )
    add_test(NAME PianoRollToolbarDropdownTest COMMAND PianoRollToolbarDropdownTest)
    set_tests_properties(PianoRollToolbarDropdownTest PROPERTIES LABELS "contract:application;interaction;ui" TIMEOUT 60)
endif()

# PianoRollInteraction Test - tests for pure helper functions
# Guarded on AESTRA_ENABLE_UI: headless/CI disables the AestraUI subtree.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(PianoRollInteractionTest AestraUI_Core AestraUI_Platform)
    add_executable(PianoRollInteractionTest AestraUI/PianoRollInteractionTest.cpp)
    target_link_libraries(PianoRollInteractionTest PRIVATE AestraUI_Core AestraUI_Platform)
    target_include_directories(PianoRollInteractionTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Common
    )
    add_test(NAME PianoRollInteractionTest COMMAND PianoRollInteractionTest)
    set_tests_properties(PianoRollInteractionTest PROPERTIES LABELS "ui;interaction;contract:application")
endif()

# Duplicate in the piano roll like FL (V82-PR1, FD-52): whole-bar step, ruler highlight selects and duplicates.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(PianoRollDuplicateTest AestraUI_Core AestraUI_Platform)
    add_executable(PianoRollDuplicateTest AestraUI/PianoRollDuplicateTest.cpp)
    target_link_libraries(PianoRollDuplicateTest PRIVATE AestraUI_Core AestraUI_Platform)
    target_include_directories(PianoRollDuplicateTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Common
    )
    add_test(NAME PianoRollDuplicateTest COMMAND PianoRollDuplicateTest)
    set_tests_properties(PianoRollDuplicateTest PROPERTIES LABELS "ui;interaction;regression;contract:application")
endif()

# The ruler's chord names follow the zoom like the grid; the piano roll shares the timeline's canvas bed (owner, 5 Dec 2026).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(PianoRollChordLabelsTest AestraUI_Core)
    add_executable(PianoRollChordLabelsTest AestraUI/PianoRollChordLabelsTest.cpp)
    target_link_libraries(PianoRollChordLabelsTest PRIVATE AestraUI_Core)
    target_include_directories(PianoRollChordLabelsTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Common
    )
    add_test(NAME PianoRollChordLabelsTest COMMAND PianoRollChordLabelsTest)
    set_tests_properties(PianoRollChordLabelsTest PROPERTIES LABELS "ui;regression;contract:application")
endif()

# Piano Roll harmony edits must traverse the real panel/view callback into
# PatternManager and reload as one complete context.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(PianoRollPanelPersistenceTest AestraUI_Core AestraUI_Platform)
    add_executable(PianoRollPanelPersistenceTest
        AestraUI/PianoRollPanelPersistenceTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/WindowPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/PianoRollPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/PianoRollMuse.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapBar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapRenderer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineSummaryCache.cpp
    )
    target_link_libraries(PianoRollPanelPersistenceTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(PianoRollPanelPersistenceTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Commands
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/Source/Components
    )
    add_test(NAME PianoRollPanelPersistenceTest COMMAND PianoRollPanelPersistenceTest)
    set_tests_properties(PianoRollPanelPersistenceTest PROPERTIES
        LABELS "ui;pianoroll;persistence;regression;contract:application")
endif()

if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(PianoRollStrokeInteractionTest AestraUI_Core AestraUI_Platform)
    add_executable(PianoRollStrokeInteractionTest AestraUI/PianoRollStrokeInteractionTest.cpp)
    target_link_libraries(PianoRollStrokeInteractionTest PRIVATE AestraUI_Core AestraUI_Platform)
    target_include_directories(PianoRollStrokeInteractionTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Platform
        ${CMAKE_SOURCE_DIR}/AestraUI/Common
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
    )
    add_test(NAME PianoRollStrokeInteractionTest COMMAND PianoRollStrokeInteractionTest)
    set_tests_properties(PianoRollStrokeInteractionTest
        PROPERTIES LABELS "ui;interaction;pianoroll;regression;contract:application")
endif()

# Regression for #829: external lane edits (velocity/pan) must commit through
# onNotesChanged_ so PatternManager and the refresh chain see them immediately.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(PianoRollExternalEditCommitTest AestraUI_Core AestraUI_Platform)
    add_executable(PianoRollExternalEditCommitTest AestraUI/PianoRollExternalEditCommitTest.cpp)
    target_link_libraries(PianoRollExternalEditCommitTest PRIVATE AestraUI_Core AestraUI_Platform)
    target_include_directories(PianoRollExternalEditCommitTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Common
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
    )
    add_test(NAME PianoRollExternalEditCommitTest COMMAND PianoRollExternalEditCommitTest)
    set_tests_properties(PianoRollExternalEditCommitTest
        PROPERTIES LABELS "ui;interaction;pianoroll;regression;contract:application")
endif()

# Editor-close deferred-destruction regression (#475): removeChild() during
# event dispatch must defer and free safely (no iterator invalidation / UAF).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(EditorCloseDeferredTest AestraUI_Core)
    add_executable(EditorCloseDeferredTest AestraUI/EditorCloseDeferredTest.cpp)
    target_link_libraries(EditorCloseDeferredTest PRIVATE AestraUI_Core)
    target_include_directories(EditorCloseDeferredTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
    )
    add_test(NAME EditorCloseDeferredTest COMMAND EditorCloseDeferredTest)
    set_tests_properties(EditorCloseDeferredTest PROPERTIES LABELS "ui;lifecycle;regression;contract:application")
endif()

# Panel-window click-swallow regression: a floating plugin editor must consume
# clicks over its own empty area so they don't fall through to widgets behind it
# (click-through + spurious dismiss).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(PanelWindowClickSwallowTest AestraUI_Core AestraUI_Platform)
    add_executable(PanelWindowClickSwallowTest AestraUI/PanelWindowClickSwallowTest.cpp)
    target_link_libraries(PanelWindowClickSwallowTest PRIVATE AestraUI_Core AestraUI_Platform)
    target_include_directories(PanelWindowClickSwallowTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
    )
    add_test(NAME PanelWindowClickSwallowTest COMMAND PanelWindowClickSwallowTest)
    set_tests_properties(PanelWindowClickSwallowTest PROPERTIES LABELS "ui;input;regression;contract:application")
endif()

# AestraPanelWindow::handleKnobDrag(): the knob interaction the Sat, OTT, Filter
# and LFO editors share. Press grabs, motion steps (clamped, Shift is fine),
# release lets go, and a press away from every knob grabs nothing.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(PanelWindowKnobDragTest AestraUI_Core AestraUI_Platform)
    add_executable(PanelWindowKnobDragTest AestraUI/PanelWindowKnobDragTest.cpp)
    target_link_libraries(PanelWindowKnobDragTest PRIVATE AestraUI_Core AestraUI_Platform)
    target_include_directories(PanelWindowKnobDragTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
    )
    add_test(NAME PanelWindowKnobDragTest COMMAND PanelWindowKnobDragTest)
    set_tests_properties(PanelWindowKnobDragTest PROPERTIES LABELS "ui;input;regression;contract:application")
endif()

# FD-16 seam test: persisted lane curves must reach ChannelViewModel through
# MixerViewModel::syncFromEngine — the path the routing-map badge reads.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(MixerViewModelAutomationPresenceTest AestraUI_Core AestraUI_Platform)
    add_executable(MixerViewModelAutomationPresenceTest
        AestraAudio/MixerViewModelAutomationPresenceTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/MixerViewModel.cpp
    )
    target_link_libraries(MixerViewModelAutomationPresenceTest PRIVATE
        AestraUI_Core AestraUI_Platform AestraAudio
    )
    target_include_directories(MixerViewModelAutomationPresenceTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME MixerViewModelAutomationPresenceTest
             COMMAND MixerViewModelAutomationPresenceTest)
    set_tests_properties(MixerViewModelAutomationPresenceTest PROPERTIES
        LABELS "audio;automation;mixer;contract:audio")

    # QA-013: the mixer inspector re-selects the current route in its Output menu on refresh;
    # that must not record a "Reroute Track" step, which cleared the redo history.
    aestra_require_ui_targets(QaInspectorRerouteUndoRegressionTest AestraUI_Core AestraUI_Platform)
    add_executable(QaInspectorRerouteUndoRegressionTest
        AestraAudio/QaInspectorRerouteUndoRegressionTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/MixerViewModel.cpp
    )
    target_link_libraries(QaInspectorRerouteUndoRegressionTest PRIVATE
        AestraUI_Core AestraUI_Platform AestraAudio
    )
    target_include_directories(QaInspectorRerouteUndoRegressionTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME QaInspectorRerouteUndoRegressionTest COMMAND QaInspectorRerouteUndoRegressionTest)
    set_tests_properties(QaInspectorRerouteUndoRegressionTest PROPERTIES
        LABELS "mixer;undo;regression;contract:application")

    # V8-S3: the insert list follows the chain's real slot count (ten until it grows).
    aestra_require_ui_targets(MixerViewModelDynamicInsertsTest AestraUI_Core AestraUI_Platform)
    add_executable(MixerViewModelDynamicInsertsTest
        AestraAudio/MixerViewModelDynamicInsertsTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/MixerViewModel.cpp
    )
    target_link_libraries(MixerViewModelDynamicInsertsTest PRIVATE
        AestraUI_Core AestraUI_Platform AestraAudio
    )
    target_include_directories(MixerViewModelDynamicInsertsTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME MixerViewModelDynamicInsertsTest COMMAND MixerViewModelDynamicInsertsTest)
    set_tests_properties(MixerViewModelDynamicInsertsTest PROPERTIES
        LABELS "audio;mixer;contract:audio")
    # V81-M2: the master channel carries short-term loudness and true peak through the view model.
    aestra_require_ui_targets(MixerViewModelMasterLoudnessTest AestraUI_Core AestraUI_Platform)
    add_executable(MixerViewModelMasterLoudnessTest
        AestraAudio/MixerViewModelMasterLoudnessTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/MixerViewModel.cpp
    )
    target_link_libraries(MixerViewModelMasterLoudnessTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(MixerViewModelMasterLoudnessTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME MixerViewModelMasterLoudnessTest COMMAND MixerViewModelMasterLoudnessTest)
    set_tests_properties(MixerViewModelMasterLoudnessTest PROPERTIES LABELS "audio;mixer;metering;contract:audio")
    # V8-S4: the master chain behaves like a channel chain through the view model.
    aestra_require_ui_targets(MasterInsertParityTest AestraUI_Core AestraUI_Platform)
    add_executable(MasterInsertParityTest
        AestraAudio/MasterInsertParityTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/MixerViewModel.cpp
    )
    target_link_libraries(MasterInsertParityTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(MasterInsertParityTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME MasterInsertParityTest COMMAND MasterInsertParityTest)
    set_tests_properties(MasterInsertParityTest PROPERTIES LABELS "audio;mixer;contract:audio")
endif()

# Panel resize/layout regression (triage 2026-08-14): audio clip editor
# waveform/card overlap + slider widths, Arsenal row label bounds.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(PanelResizeLayoutTest AestraUI_Core AestraUI_Platform)
    add_executable(PanelResizeLayoutTest
        AestraUI/PanelResizeLayoutTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/WindowPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/AudioClipEditorPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/AudioClipEditorPanelPieces.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/AudioClipEditorPanelLayout.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ClipPiecesView.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ClipKnob.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/SampleEditorPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/UISurfaceStore.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalPanelScenes.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalPanelSelection.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalPanelKit.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalPanelScroll.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalSceneMenu.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/PatternBrowserPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/PatternBrowserPanelList.cpp
    )
    target_link_libraries(PanelResizeLayoutTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(PanelResizeLayoutTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Tests/AestraAudio
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME PanelResizeLayoutTest COMMAND PanelResizeLayoutTest)
    set_tests_properties(PanelResizeLayoutTest PROPERTIES LABELS "ui;layout;regression;contract:application")
endif()

# The clip editor's pure arithmetic: zoom window, hero click -> source frame, the song's playhead, trim limits.
if(AESTRA_ENABLE_UI)
    add_executable(ClipEditorMathTest AestraUI/ClipEditorMathTest.cpp)
    target_include_directories(ClipEditorMathTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ClipEditorMathTest COMMAND ClipEditorMathTest)
    set_tests_properties(ClipEditorMathTest PROPERTIES LABELS "ui;clip-editor;regression;contract:application")
endif()

# The clip editor's hierarchy, headless: Space plays, the song's playhead, trim, zoom, slicing on the hero, text fit.
if(AESTRA_ENABLE_UI)
    # A notice about a state that lasts (no sound) stays until it is answered or over.
    aestra_require_ui_targets(RendererNeverStartedTest AestraUI_Core AestraUI_OpenGL)
    add_executable(RendererNeverStartedTest AestraUI/RendererNeverStartedTest.cpp)
    target_link_libraries(RendererNeverStartedTest PRIVATE AestraUI_OpenGL AestraUI_Core AestraCore)
    target_include_directories(RendererNeverStartedTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraUI ${CMAKE_SOURCE_DIR}/AestraUI/Core ${CMAKE_SOURCE_DIR}/AestraUI/Graphics/OpenGL)
    add_test(NAME RendererNeverStartedTest COMMAND RendererNeverStartedTest)
    set_tests_properties(RendererNeverStartedTest PROPERTIES LABELS "regression;ui;contract:application" TIMEOUT 30)

    aestra_require_ui_targets(NotificationToastTest AestraUI_Core AestraUI_Platform)
    add_executable(NotificationToastTest AestraUI/NotificationToastTest.cpp)
    target_link_libraries(NotificationToastTest PRIVATE AestraUI_Core AestraUI_Platform)
    target_include_directories(NotificationToastTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraUI ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets)
    add_test(NAME NotificationToastTest COMMAND NotificationToastTest)
    set_tests_properties(NotificationToastTest PROPERTIES LABELS "unit;ui;contract:application")

    aestra_require_ui_targets(ClipEditorPanelTest AestraUI_Core AestraUI_Platform)
    add_executable(ClipEditorPanelTest
        AestraUI/ClipEditorPanelTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/WindowPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/AudioClipEditorPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/AudioClipEditorPanelPieces.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/AudioClipEditorPanelLayout.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ClipPiecesView.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ClipKnob.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/SampleEditorPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/UISurfaceStore.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalPanelScenes.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalPanelSelection.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalPanelKit.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalPanelScroll.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalSceneMenu.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/PatternBrowserPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/PatternBrowserPanelList.cpp
    )
    target_link_libraries(ClipEditorPanelTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(ClipEditorPanelTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Tests
        ${CMAKE_SOURCE_DIR}/Tests/AestraAudio
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ClipEditorPanelTest COMMAND ClipEditorPanelTest)
    set_tests_properties(ClipEditorPanelTest PROPERTIES LABELS "ui;clip-editor;regression;contract:application")
endif()

# A drop goes to the target on top on screen, not the last one registered (#1328)
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(DropTargetZOrderTest AestraUI_Core)
    add_executable(DropTargetZOrderTest AestraUI/DropTargetZOrderTest.cpp)
    target_link_libraries(DropTargetZOrderTest PRIVATE AestraUI_Core)
    target_include_directories(DropTargetZOrderTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
    )
    add_test(NAME DropTargetZOrderTest COMMAND DropTargetZOrderTest)
    set_tests_properties(DropTargetZOrderTest PROPERTIES LABELS "ui;dragdrop;regression;contract:application")
endif()

# A sample dragged onto an open Arsenal lands there, not on the timeline under it (4 Nov 2026)
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(ArsenalDropOrderTest AestraUI_Core AestraUI_Platform)
    add_executable(ArsenalDropOrderTest
        AestraUI/ArsenalDropOrderTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/WindowPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/AudioClipEditorPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/AudioClipEditorPanelPieces.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/AudioClipEditorPanelLayout.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ClipPiecesView.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ClipKnob.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/SampleEditorPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/UISurfaceStore.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalPanelScenes.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalPanelSelection.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalPanelKit.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalPanelScroll.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalSceneMenu.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/PatternBrowserPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/PatternBrowserPanelList.cpp
    )
    target_link_libraries(ArsenalDropOrderTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(ArsenalDropOrderTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Tests/AestraAudio
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ArsenalDropOrderTest COMMAND ArsenalDropOrderTest)
    set_tests_properties(ArsenalDropOrderTest PROPERTIES LABELS "ui;dragdrop;regression;contract:application")
endif()

# "Start with a kit" follows the units' samples at draw time, so undoing a load brings it back without a layout.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(ArsenalKitOfferRefreshTest AestraUI_Core AestraUI_Platform)
    add_executable(ArsenalKitOfferRefreshTest
        AestraUI/ArsenalKitOfferRefreshTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/WindowPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/AudioClipEditorPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/AudioClipEditorPanelPieces.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/AudioClipEditorPanelLayout.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ClipPiecesView.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ClipKnob.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/SampleEditorPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/UISurfaceStore.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalPanelScenes.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalPanelSelection.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalPanelKit.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalPanelScroll.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalSceneMenu.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/PatternBrowserPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/PatternBrowserPanelList.cpp
    )
    target_link_libraries(ArsenalKitOfferRefreshTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(ArsenalKitOfferRefreshTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Tests
        ${CMAKE_SOURCE_DIR}/Tests/AestraAudio
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ArsenalKitOfferRefreshTest COMMAND ArsenalKitOfferRefreshTest)
    set_tests_properties(ArsenalKitOfferRefreshTest PROPERTIES LABELS "ui;regression;contract:application")
endif()

# The Arsenal tells the editors when no unit is left selected, so no note is written under a unit that is gone.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(ArsenalSelectionClearTest AestraUI_Core AestraUI_Platform)
    add_executable(ArsenalSelectionClearTest
        AestraUI/ArsenalSelectionClearTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/WindowPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/AudioClipEditorPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/AudioClipEditorPanelPieces.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/AudioClipEditorPanelLayout.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ClipPiecesView.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ClipKnob.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/SampleEditorPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/UISurfaceStore.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalPanelScenes.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalPanelSelection.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalPanelKit.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalPanelScroll.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/ArsenalSceneMenu.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/PatternBrowserPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/PatternBrowserPanelList.cpp
    )
    target_link_libraries(ArsenalSelectionClearTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(ArsenalSelectionClearTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Tests
        ${CMAKE_SOURCE_DIR}/Tests/AestraAudio
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ArsenalSelectionClearTest COMMAND ArsenalSelectionClearTest)
    set_tests_properties(ArsenalSelectionClearTest PROPERTIES LABELS "ui;regression;contract:application")
endif()

# V8-S1: the export dialog is NUI widgets: fits, per-state visibility, stems toggle, failure path.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(ExportDialogWidgetsTest AestraUI_Core AestraUI_Platform)
    add_executable(ExportDialogWidgetsTest
        AestraUI/ExportDialogWidgetsTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Settings/ExportDialog.cpp
        ${CMAKE_SOURCE_DIR}/Source/Settings/ExportDialogBoard.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/UISurfaceStore.cpp
    )
    target_link_libraries(ExportDialogWidgetsTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio AestraPlat)
    target_include_directories(ExportDialogWidgetsTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Settings
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/IO
        ${CMAKE_SOURCE_DIR}/AestraPlat/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ExportDialogWidgetsTest COMMAND ExportDialogWidgetsTest)
    set_tests_properties(ExportDialogWidgetsTest PROPERTIES LABELS "ui;layout;export;regression;contract:application")
endif()

# Open Project browser: pure listing/filtering/recent logic (#19, slice 1)
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(ProjectBrowserModelTest AestraUI_Core AestraUI_Platform)
    add_executable(ProjectBrowserModelTest
        AestraUI/ProjectBrowserModelTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Settings/ProjectBrowserModel.cpp
    )
    target_link_libraries(ProjectBrowserModelTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio AestraPlat)
    target_include_directories(ProjectBrowserModelTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Settings
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/IO
        ${CMAKE_SOURCE_DIR}/AestraPlat/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ProjectBrowserModelTest COMMAND ProjectBrowserModelTest)
    set_tests_properties(ProjectBrowserModelTest PROPERTIES LABELS "ui;project-browser;regression;contract:application")

    aestra_require_ui_targets(ProjectBrowserDialogTextFitTest AestraUI_Core AestraUI_Platform)
    add_executable(ProjectBrowserDialogTextFitTest
        AestraUI/ProjectBrowserDialogTextFitTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Settings/ProjectBrowserDialog.cpp
        ${CMAKE_SOURCE_DIR}/Source/Settings/ProjectBrowserModel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/Preferences.cpp
    )
    target_link_libraries(ProjectBrowserDialogTextFitTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio AestraPlat)
    target_include_directories(ProjectBrowserDialogTextFitTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Settings
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/IO
        ${CMAKE_SOURCE_DIR}/AestraPlat/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ProjectBrowserDialogTextFitTest COMMAND ProjectBrowserDialogTextFitTest)
    set_tests_properties(ProjectBrowserDialogTextFitTest PROPERTIES LABELS "ui;project-browser;regression;contract:application")

    # After a crash: may Aestra send a report?
    aestra_require_ui_targets(CrashReportCardTest AestraUI_Core AestraUI_Platform)
    add_executable(CrashReportCardTest
        AestraUI/CrashReportCardTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Settings/CrashReportCard.cpp
    )
    target_link_libraries(CrashReportCardTest PRIVATE AestraUI_Core AestraUI_Platform)
    target_include_directories(CrashReportCardTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Settings
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME CrashReportCardTest COMMAND CrashReportCardTest)
    set_tests_properties(CrashReportCardTest PROPERTIES LABELS "ui;regression;contract:application")

    # Muse's greeting, shown once (SPEC-021 v1).
    aestra_require_ui_targets(FirstRunCardTest AestraUI_Core AestraUI_Platform)
    add_executable(FirstRunCardTest
        AestraUI/FirstRunCardTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Settings/FirstRunCard.cpp
    )
    target_link_libraries(FirstRunCardTest PRIVATE AestraUI_Core AestraUI_Platform)
    target_include_directories(FirstRunCardTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Settings
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME FirstRunCardTest COMMAND FirstRunCardTest)
    set_tests_properties(FirstRunCardTest PROPERTIES LABELS "ui;first-run;contract:application")

    # Aestra's own file picker (owner, 16 Dec 2026): opening and auditioning files stays inside Aestra.
    aestra_require_ui_targets(FilePickerDialogTest AestraUI_Core AestraUI_Platform)
    add_executable(FilePickerDialogTest
        AestraUI/FilePickerDialogTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Settings/FilePickerDialog.cpp
        ${CMAKE_SOURCE_DIR}/Source/Settings/ProjectBrowserModel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/Preferences.cpp
    )
    target_link_libraries(FilePickerDialogTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio AestraPlat)
    target_include_directories(FilePickerDialogTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Settings
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/IO
        ${CMAKE_SOURCE_DIR}/AestraPlat/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME FilePickerDialogTest COMMAND FilePickerDialogTest)
    set_tests_properties(FilePickerDialogTest PROPERTIES LABELS "ui;file-picker;regression;contract:application")
endif()

# On Windows the system draws Aestra's own cursors (beta report, 28 Dec 2026)
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(CursorHandoverTest AestraUI_Core)
    add_executable(CursorHandoverTest AestraUI/CursorHandoverTest.cpp)
    target_link_libraries(CursorHandoverTest PRIVATE AestraUI_Core)
    target_include_directories(CursorHandoverTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraUI ${CMAKE_SOURCE_DIR}/AestraUI/Core)
    add_test(NAME CursorHandoverTest COMMAND CursorHandoverTest)
    set_tests_properties(CursorHandoverTest PROPERTIES LABELS "ui;cursor;regression;contract:application")
endif()

# A never-shown dialog is hidden at the base level, so it cannot cover drop targets (founder QA, 22 Nov 2026)
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(DialogsStartHiddenTest AestraUI_Core AestraUI_Platform)
    add_executable(DialogsStartHiddenTest
        AestraUI/DialogsStartHiddenTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Settings/SettingsDialog.cpp
        ${CMAKE_SOURCE_DIR}/Source/Settings/ConfirmationDialog.cpp
        ${CMAKE_SOURCE_DIR}/Source/Settings/RecoveryDialog.cpp
        ${CMAKE_SOURCE_DIR}/Source/Settings/MissingAssetsDialog.cpp
        ${CMAKE_SOURCE_DIR}/Source/Settings/ProjectBrowserDialog.cpp
        ${CMAKE_SOURCE_DIR}/Source/Settings/ProjectBrowserModel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/Preferences.cpp
        ${CMAKE_SOURCE_DIR}/Source/Settings/ExportDialog.cpp
        ${CMAKE_SOURCE_DIR}/Source/Settings/ExportDialogBoard.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/UISurfaceStore.cpp
    )
    target_link_libraries(DialogsStartHiddenTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio AestraPlat)
    target_include_directories(DialogsStartHiddenTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Settings
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/IO
        ${CMAKE_SOURCE_DIR}/AestraPlat/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME DialogsStartHiddenTest COMMAND DialogsStartHiddenTest)
    set_tests_properties(DialogsStartHiddenTest PROPERTIES LABELS "ui;dragdrop;modal;regression;contract:application")
endif()

# #264: the missing-files window lists samples changed since the save, and a relink to a file that does not match
# what was saved waits for "Use anyway".
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(MissingAssetsChangedTest AestraUI_Core AestraUI_Platform)
    add_executable(MissingAssetsChangedTest
        AestraUI/MissingAssetsChangedTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Settings/MissingAssetsDialog.cpp
    )
    target_link_libraries(MissingAssetsChangedTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio AestraPlat)
    target_include_directories(MissingAssetsChangedTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Settings
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/IO
        ${CMAKE_SOURCE_DIR}/AestraPlat/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME MissingAssetsChangedTest COMMAND MissingAssetsChangedTest)
    set_tests_properties(MissingAssetsChangedTest PROPERTIES LABELS "ui;modal;regression;contract:application")
endif()

# V8-A7: automation clip gestures (move, Ctrl-copy, refused drop, one undo step each).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(AutomationClipLayerTest AestraUI_Core AestraUI_Platform)
    add_executable(AutomationClipLayerTest
        AestraUI/AutomationClipLayerTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/AutomationClipLayer.cpp
    )
    target_link_libraries(AutomationClipLayerTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(AutomationClipLayerTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME AutomationClipLayerTest COMMAND AutomationClipLayerTest)
    set_tests_properties(AutomationClipLayerTest PROPERTIES LABELS "ui;automation;undo;regression;contract:application")
endif()

# SPEC 3 section 1.1: what Docked and Contextual do to a real panel.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(PanelModeBehaviourTest AestraUI_Core AestraUI_Platform)
    add_executable(PanelModeBehaviourTest
        AestraUI/PanelModeBehaviourTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/WindowPanel.cpp
    )
    target_link_libraries(PanelModeBehaviourTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(PanelModeBehaviourTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME PanelModeBehaviourTest COMMAND PanelModeBehaviourTest)
    set_tests_properties(PanelModeBehaviourTest PROPERTIES LABELS "ui;panels;regression;contract:application")
endif()

# Spec 1 item 4b: mixer insert dropdown keyboard selection (arrows skip
# category headers, Enter loads) without leaving the search field.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(MixerDropdownKeyboardTest AestraUI_Core AestraUI_Platform)
    add_executable(MixerDropdownKeyboardTest
        AestraUI/MixerDropdownKeyboardTest.cpp
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets/UIMixerPluginDropdown.cpp
    )
    target_link_libraries(MixerDropdownKeyboardTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(MixerDropdownKeyboardTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME MixerDropdownKeyboardTest COMMAND MixerDropdownKeyboardTest)
    set_tests_properties(MixerDropdownKeyboardTest PROPERTIES LABELS "ui;input;regression;contract:application")
endif()

# The Palette finder's full list: chips, variant choice, insert into the finder's target, favourites, Esc.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(PluginPalettePanelTest AestraUI_Core AestraUI_Platform)
    add_executable(PluginPalettePanelTest
        AestraUI/PluginPalettePanelTest.cpp
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets/UIPluginPalettePanel.cpp
    )
    target_link_libraries(PluginPalettePanelTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(PluginPalettePanelTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME PluginPalettePanelTest COMMAND PluginPalettePanelTest)
    set_tests_properties(PluginPalettePanelTest PROPERTIES LABELS "ui;input;mixer;regression;contract:application")
endif()

# Spec 1 item 2: transport clock time/musical dual-mode formatting + toggle.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(TransportClockFormatTest AestraUI_Core AestraUI_Platform)
    add_executable(TransportClockFormatTest
        AestraUI/TransportClockFormatTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TransportInfoContainer.cpp
    )
    target_link_libraries(TransportClockFormatTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(TransportClockFormatTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME TransportClockFormatTest COMMAND TransportClockFormatTest)
    set_tests_properties(TransportClockFormatTest PROPERTIES LABELS "ui;transport;regression;contract:application")
endif()

# BPM editor paint contract: the double-click inline editor must emit visible
# glyph paint (contrasting ink inside its bounds), not just exist in the tree.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(BPMEditorPaintTest AestraUI_Core AestraUI_Platform)
    add_executable(BPMEditorPaintTest
        AestraUI/BPMEditorPaintTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TransportInfoContainer.cpp
    )
    target_link_libraries(BPMEditorPaintTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(BPMEditorPaintTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME BPMEditorPaintTest COMMAND BPMEditorPaintTest)
    set_tests_properties(BPMEditorPaintTest PROPERTIES LABELS "ui;transport;regression;contract:application")
endif()

# Selection-based step editing regression: click-to-select grammar, Ctrl+D
# span duplication, Delete/Backspace removal (2026-08-17).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(UnitRowStepSelectionTest AestraUI_Core)
    add_executable(UnitRowStepSelectionTest AestraUI/UnitRowStepSelectionTest.cpp)
    target_link_libraries(UnitRowStepSelectionTest PRIVATE AestraUI_Core AestraAudio)
    target_include_directories(UnitRowStepSelectionTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME UnitRowStepSelectionTest COMMAND UnitRowStepSelectionTest)
    set_tests_properties(UnitRowStepSelectionTest PROPERTIES LABELS "ui;interaction;regression;contract:application")
endif()

# Arsenal: a loaded one-shot (Sampler / 808 unit) must offer "Open in Piano Roll" on right-click; the
# grid stays the erase gesture (owner report, 2026-10-11).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(UnitRowContextMenuTest AestraUI_Core)
    add_executable(UnitRowContextMenuTest AestraUI/UnitRowContextMenuTest.cpp)
    target_link_libraries(UnitRowContextMenuTest PRIVATE AestraUI_Core AestraAudio)
    target_include_directories(UnitRowContextMenuTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME UnitRowContextMenuTest COMMAND UnitRowContextMenuTest)
    set_tests_properties(UnitRowContextMenuTest PROPERTIES LABELS "ui;interaction;regression;contract:application")
endif()

# Mixer knobs (trim, pan, width) keep showing their live value while dragged (owner report, 2026-10-11).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(UIMixerKnobDragReadoutTest AestraUI_Core AestraUI_Platform)
    add_executable(UIMixerKnobDragReadoutTest AestraUI/UIMixerKnobDragReadoutTest.cpp)
    target_link_libraries(UIMixerKnobDragReadoutTest PRIVATE AestraUI_Core AestraUI_Platform)
    target_include_directories(UIMixerKnobDragReadoutTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME UIMixerKnobDragReadoutTest COMMAND UIMixerKnobDragReadoutTest)
    set_tests_properties(UIMixerKnobDragReadoutTest PROPERTIES LABELS "ui;interaction;regression;contract:application")
endif()

# The mixer strip names its inserts and its output (V81-M1, FD-28 point 3).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(UIMixerStripContentTest AestraUI_Core AestraUI_Platform)
    add_executable(UIMixerStripContentTest
        AestraUI/UIMixerStripContentTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/MixerViewModel.cpp
    )
    target_link_libraries(UIMixerStripContentTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(UIMixerStripContentTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME UIMixerStripContentTest COMMAND UIMixerStripContentTest)
    set_tests_properties(UIMixerStripContentTest PROPERTIES LABELS "ui;interaction;regression;contract:application")
endif()

# The mixer groups strips by where they go (V81-M1, FD-28 point 1).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(MixerGroupingTest AestraUI_Core)
    add_executable(MixerGroupingTest AestraUI/MixerGroupingTest.cpp)
    target_link_libraries(MixerGroupingTest PRIVATE AestraUI_Core)
    target_include_directories(MixerGroupingTest PRIVATE ${CMAKE_SOURCE_DIR}/Source/Components)
    add_test(NAME MixerGroupingTest COMMAND MixerGroupingTest)
    set_tests_properties(MixerGroupingTest PROPERTIES LABELS "ui;mixer;regression;contract:application")
endif()

# The real mixer panel lays strips out grouped by output, under headers (V81-M1, FD-28 point 1).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(UIMixerPanelGroupingTest AestraUI_Core AestraUI_Platform)
    add_executable(UIMixerPanelGroupingTest
        AestraUI/UIMixerPanelGroupingTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/MixerViewModel.cpp
    )
    target_link_libraries(UIMixerPanelGroupingTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(UIMixerPanelGroupingTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME UIMixerPanelGroupingTest COMMAND UIMixerPanelGroupingTest)
    set_tests_properties(UIMixerPanelGroupingTest PROPERTIES LABELS "ui;interaction;regression;contract:application")
endif()

# The kit behind the new mixer strip: shared dB scale, parameter bar, footer, send list, overlay fader (V81-K1).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(UIMixerKitTest AestraUI_Core AestraUI_Platform)
    add_executable(UIMixerKitTest AestraUI/UIMixerKitTest.cpp)
    target_link_libraries(UIMixerKitTest PRIVATE AestraUI_Core AestraUI_Platform)
    target_include_directories(UIMixerKitTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME UIMixerKitTest COMMAND UIMixerKitTest)
    set_tests_properties(UIMixerKitTest PROPERTIES LABELS "ui;interaction;regression;contract:application")
endif()

if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(UIMixerInsertHitAreaTest AestraUI_Core AestraUI_Platform)
    add_executable(UIMixerInsertHitAreaTest AestraUI/UIMixerInsertHitAreaTest.cpp)
    target_link_libraries(UIMixerInsertHitAreaTest PRIVATE AestraUI_Core AestraUI_Platform)
    target_include_directories(UIMixerInsertHitAreaTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME UIMixerInsertHitAreaTest COMMAND UIMixerInsertHitAreaTest)
    set_tests_properties(UIMixerInsertHitAreaTest PROPERTIES LABELS "ui;interaction;regression;contract:application")
endif()

# SPEC-028 R1: the invalidation region (pure) and how widgets feed it.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(NUIDirtyRegionTest AestraUI_Core AestraUI_Platform)
    add_executable(NUIDirtyRegionTest AestraUI/NUIDirtyRegionTest.cpp)
    target_link_libraries(NUIDirtyRegionTest PRIVATE AestraUI_Core AestraUI_Platform)
    target_include_directories(NUIDirtyRegionTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME NUIDirtyRegionTest COMMAND NUIDirtyRegionTest)
    set_tests_properties(NUIDirtyRegionTest PROPERTIES LABELS "ui;regression;performance;contract:application")

    aestra_require_ui_targets(NUIComponentInvalidationTest AestraUI_Core AestraUI_Platform)
    add_executable(NUIComponentInvalidationTest AestraUI/NUIComponentInvalidationTest.cpp)
    target_link_libraries(NUIComponentInvalidationTest PRIVATE AestraUI_Core AestraUI_Platform)
    target_include_directories(NUIComponentInvalidationTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME NUIComponentInvalidationTest COMMAND NUIComponentInvalidationTest)
    set_tests_properties(NUIComponentInvalidationTest PROPERTIES LABELS "ui;regression;performance;contract:application")
endif()

# The mixer navigator for overflowing sessions: ticks, bracket, group labels (V81-M1, FD-28 point 7).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(UIMixerNavigatorTest AestraUI_Core AestraUI_Platform)
    add_executable(UIMixerNavigatorTest AestraUI/UIMixerNavigatorTest.cpp)
    target_link_libraries(UIMixerNavigatorTest PRIVATE AestraUI_Core AestraUI_Platform)
    target_include_directories(UIMixerNavigatorTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME UIMixerNavigatorTest COMMAND UIMixerNavigatorTest)
    set_tests_properties(UIMixerNavigatorTest PROPERTIES LABELS "ui;interaction;regression;contract:application")
endif()

# The mixer inspector is one column: output, inserts, sends, input; "Fed by"; the routing graph link (V81-R2).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(UIMixerInspectorColumnTest AestraUI_Core AestraUI_Platform)
    add_executable(UIMixerInspectorColumnTest
        AestraUI/UIMixerInspectorColumnTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/MixerViewModel.cpp
    )
    target_link_libraries(UIMixerInspectorColumnTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(UIMixerInspectorColumnTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME UIMixerInspectorColumnTest COMMAND UIMixerInspectorColumnTest)
    set_tests_properties(UIMixerInspectorColumnTest PROPERTIES LABELS "ui;interaction;regression;contract:application")
    # Selection System Spec slice 3: a mixer channel is one selection with its timeline track.
    aestra_require_ui_targets(MixerSelectionModelTest AestraUI_Core AestraUI_Platform)
    add_executable(MixerSelectionModelTest
        AestraUI/MixerSelectionModelTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/MixerViewModel.cpp
    )
    target_link_libraries(MixerSelectionModelTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(MixerSelectionModelTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_SOURCE_DIR}/Source/Core
    )
    add_test(NAME MixerSelectionModelTest COMMAND MixerSelectionModelTest)
    set_tests_properties(MixerSelectionModelTest PROPERTIES LABELS "ui;selection;mixer;regression;contract:application")
endif()

# QA Dec 2026: the inspector's per-frame Output sync must not record an edit (unchanged project showed "1 unsaved").
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(UIMixerInspectorSyncNoEditTest AestraUI_Core AestraUI_Platform)
    add_executable(UIMixerInspectorSyncNoEditTest
        AestraUI/UIMixerInspectorSyncNoEditTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/MixerViewModel.cpp
    )
    target_link_libraries(UIMixerInspectorSyncNoEditTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(UIMixerInspectorSyncNoEditTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME UIMixerInspectorSyncNoEditTest COMMAND UIMixerInspectorSyncNoEditTest)
    # #1617: the inspector's Output sync no longer records an edit (MixerViewModel::setMainOutputDestination
    # ignores a reroute to the route already set), so this now passes outright.
    set_tests_properties(UIMixerInspectorSyncNoEditTest PROPERTIES
        LABELS "ui;interaction;regression;qa-regression;contract:application")
endif()

# The routing graph is the full panel only; the minimap mode is gone (FD-28 point 8).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(UIRoutingMapGraphTest AestraUI_Core AestraUI_Platform)
    add_executable(UIRoutingMapGraphTest
        AestraUI/UIRoutingMapGraphTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/MixerViewModel.cpp
    )
    target_link_libraries(UIRoutingMapGraphTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(UIRoutingMapGraphTest PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME UIRoutingMapGraphTest COMMAND UIRoutingMapGraphTest)
    set_tests_properties(UIRoutingMapGraphTest PROPERTIES LABELS "ui;interaction;regression;contract:application")
endif()

# The sound strip: step to the neighbouring sound in the folder, gap-free (V81-AR1, FD-27 point 5).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(ArsenalSoundStripTest AestraUI_Core)
    add_executable(ArsenalSoundStripTest AestraUI/ArsenalSoundStripTest.cpp)
    target_link_libraries(ArsenalSoundStripTest PRIVATE AestraUI_Core)
    target_include_directories(ArsenalSoundStripTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ArsenalSoundStripTest COMMAND ArsenalSoundStripTest)
    set_tests_properties(ArsenalSoundStripTest PROPERTIES LABELS "ui;interaction;regression;contract:application")
endif()

# The sound drawer: search, audition by arrows, Enter keeps, Esc reverts (V81-AR1, FD-27 point 4).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(ArsenalSoundDrawerTest AestraUI_Core)
    add_executable(ArsenalSoundDrawerTest AestraUI/ArsenalSoundDrawerTest.cpp)
    target_link_libraries(ArsenalSoundDrawerTest PRIVATE AestraUI_Core)
    target_include_directories(ArsenalSoundDrawerTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ArsenalSoundDrawerTest COMMAND ArsenalSoundDrawerTest)
    set_tests_properties(ArsenalSoundDrawerTest PROPERTIES LABELS "ui;interaction;regression;contract:application")
endif()

# Sound sets: a library collection a row can walk (V81-AR2, FD-46).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(ArsenalSoundSetTest AestraUI_Core)
    add_executable(ArsenalSoundSetTest AestraUI/ArsenalSoundSetTest.cpp)
    target_link_libraries(ArsenalSoundSetTest PRIVATE AestraUI_Core)
    target_include_directories(ArsenalSoundSetTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ArsenalSoundSetTest COMMAND ArsenalSoundSetTest)
    set_tests_properties(ArsenalSoundSetTest PROPERTIES LABELS "ui;interaction;regression;contract:application")
endif()

# The History timeline layout (V81-V1, SPEC-017).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(VersionsTimelineTest AestraUI_Core)
    add_executable(VersionsTimelineTest AestraUI/VersionsTimelineTest.cpp)
    target_link_libraries(VersionsTimelineTest PRIVATE AestraUI_Core)
    target_include_directories(VersionsTimelineTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME VersionsTimelineTest COMMAND VersionsTimelineTest)
    set_tests_properties(VersionsTimelineTest PROPERTIES LABELS "ui;interaction;regression;contract:application")
endif()

if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(AuditionHubLayoutTest AestraUI_Core)
    add_executable(AuditionHubLayoutTest AestraUI/AuditionHubLayoutTest.cpp)
    target_link_libraries(AuditionHubLayoutTest PRIVATE AestraUI_Core)
    target_include_directories(AuditionHubLayoutTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME AuditionHubLayoutTest COMMAND AuditionHubLayoutTest)
    set_tests_properties(AuditionHubLayoutTest PROPERTIES LABELS "ui;interaction;regression;contract:application")
endif()

# The Audition hub's bounce tile: "Bouncing..." on screen before the render, then what happened (owner, 2026-11-08).
add_executable(AuditionBounceTileTest AestraUI/AuditionBounceTileTest.cpp)
add_test(NAME AuditionBounceTileTest COMMAND AuditionBounceTileTest)
set_tests_properties(AuditionBounceTileTest PROPERTIES LABELS "ui;interaction;regression;contract:application")

# Kits and the empty state: a folder of sounds becomes a row of units (V81-AR1, FD-27 point 6).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(ArsenalKitTest AestraUI_Core)
    add_executable(ArsenalKitTest AestraUI/ArsenalKitTest.cpp)
    target_link_libraries(ArsenalKitTest PRIVATE AestraUI_Core)
    target_include_directories(ArsenalKitTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ArsenalKitTest COMMAND ArsenalKitTest)
    set_tests_properties(ArsenalKitTest PROPERTIES LABELS "ui;interaction;regression;contract:application")
endif()

# The key-owner tick needs 3:1 against the Arsenal title bar and the piano roll header (the real theme tokens).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(ArsenalKeyTickContrastTest AestraUI_Core)
    add_executable(ArsenalKeyTickContrastTest AestraUI/ArsenalKeyTickContrastTest.cpp)
    target_link_libraries(ArsenalKeyTickContrastTest PRIVATE AestraUI_Core)
    target_include_directories(ArsenalKeyTickContrastTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ArsenalKeyTickContrastTest COMMAND ArsenalKeyTickContrastTest)
    set_tests_properties(ArsenalKeyTickContrastTest PROPERTIES LABELS "ui;theme;contrast;contract:application")
endif()

# Ink theme, variant B: the Arsenal's colour table (UnitRowLook.h) clears the contrast floors in every theme and row state.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(UnitRowLookTest AestraUI_Core)
    add_executable(UnitRowLookTest AestraUI/UnitRowLookTest.cpp)
    target_link_libraries(UnitRowLookTest PRIVATE AestraUI_Core)
    target_include_directories(UnitRowLookTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME UnitRowLookTest COMMAND UnitRowLookTest)
    set_tests_properties(UnitRowLookTest PROPERTIES LABELS "ui;theme;contrast;arsenal;contract:application")
endif()

# Selection System Spec 2.2: SelectionLook.h in every kit theme and every state.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(SelectionLookTest AestraUI_Core)
    add_executable(SelectionLookTest AestraUI/SelectionLookTest.cpp)
    target_link_libraries(SelectionLookTest PRIVATE AestraUI_Core)
    target_include_directories(SelectionLookTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME SelectionLookTest COMMAND SelectionLookTest)
    set_tests_properties(SelectionLookTest PROPERTIES LABELS "ui;theme;contrast;selection;contract:application")
endif()

# Every title-bar control is a control to the system too, so Windows hands it the click (beta report, 26 Dec 2026).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(TitleBarClickAreaTest AestraUI_Core)
    add_executable(TitleBarClickAreaTest AestraUI/TitleBarClickAreaTest.cpp)
    target_link_libraries(TitleBarClickAreaTest PRIVATE AestraUI_Core AestraCore)
    target_include_directories(TitleBarClickAreaTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_SOURCE_DIR}/AestraPlat/include
    )
    add_test(NAME TitleBarClickAreaTest COMMAND TitleBarClickAreaTest)
    set_tests_properties(TitleBarClickAreaTest PROPERTIES LABELS "ui;input;contract:application")
endif()

# Ink theme: the bed, card and control greys keep their order, and the big areas the 21 Nov sweep corrected stay on the bed or card.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(InkSurfaceStepTest AestraUI_Core)
    add_executable(InkSurfaceStepTest AestraUI/InkSurfaceStepTest.cpp)
    target_link_libraries(InkSurfaceStepTest PRIVATE AestraUI_Core)
    target_compile_definitions(InkSurfaceStepTest PRIVATE AESTRA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    target_include_directories(InkSurfaceStepTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME InkSurfaceStepTest COMMAND InkSurfaceStepTest)
    set_tests_properties(InkSurfaceStepTest PROPERTIES LABELS "ui;theme;contrast;contract:application")
endif()

# A theme change reaches every cache: the generation, the render-cache stale rule, the component dispatch, and a source
# check that a panel copying theme colours into members has an onThemeChanged.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(ThemeChangeCacheTest AestraUI_Core)
    add_executable(ThemeChangeCacheTest AestraUI/ThemeChangeCacheTest.cpp)
    target_link_libraries(ThemeChangeCacheTest PRIVATE AestraUI_Core)
    target_compile_definitions(ThemeChangeCacheTest PRIVATE AESTRA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    target_include_directories(ThemeChangeCacheTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics/OpenGL
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ThemeChangeCacheTest COMMAND ThemeChangeCacheTest)
    set_tests_properties(ThemeChangeCacheTest PROPERTIES LABELS "ui;theme;cache;regression;contract:application")
endif()

# Transport pills: one height, one inset, glyphs centred in their cells (TransportPillLook.h, headless).
if(AESTRA_ENABLE_UI)
    add_executable(TransportPillGeometryTest AestraUI/TransportPillGeometryTest.cpp)
    target_include_directories(TransportPillGeometryTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
    )
    add_test(NAME TransportPillGeometryTest COMMAND TransportPillGeometryTest)
    set_tests_properties(TransportPillGeometryTest PROPERTIES LABELS "ui;layout;geometry;regression;contract:application")
endif()

# The transport's record aids: Count-in, Loop record, Metronome — and no Wait chip, whose toggle
# had no listener (hidden until recording can wait for the first MIDI note, owner decision).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(TransportWaitChipTest AestraUI_Core AestraUI_Platform)
    add_executable(TransportWaitChipTest
        AestraUI/TransportWaitChipTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/TransportBar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TransportInfoContainer.cpp
    )
    target_link_libraries(TransportWaitChipTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(TransportWaitChipTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME TransportWaitChipTest COMMAND TransportWaitChipTest)
    set_tests_properties(TransportWaitChipTest PROPERTIES LABELS "ui;layout;regression;contract:application")
endif()

# The playhead head is a whole marker at the ruler's edges (PlayheadMarker.h headRect / headClip, headless).
if(AESTRA_ENABLE_UI)
    add_executable(PlayheadHeadClipTest AestraUI/PlayheadHeadClipTest.cpp)
    target_include_directories(PlayheadHeadClipTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
        ${CMAKE_SOURCE_DIR}/AestraUI
    )
    add_test(NAME PlayheadHeadClipTest COMMAND PlayheadHeadClipTest)
    set_tests_properties(PlayheadHeadClipTest PROPERTIES LABELS "ui;layout;geometry;regression;contract:application")
endif()

# A panel frame is one closed rectangle with no orphan segments (Source/Panels/PanelFrame.h, rasterised headless).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(PanelFrameTest AestraUI_Core)
    add_executable(PanelFrameTest AestraUI/PanelFrameTest.cpp)
    target_link_libraries(PanelFrameTest PRIVATE AestraUI_Core)
    target_include_directories(PanelFrameTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME PanelFrameTest COMMAND PanelFrameTest)
    set_tests_properties(PanelFrameTest PROPERTIES LABELS "ui;layout;geometry;regression;contract:application")
endif()

# Hover fills follow the shape of what is hovered: the guard reads the source for a fillRect on a hover/pressed state, and the
# shape test rasterises Depth::hoverFill / segment thumbs at their corners.
if(AESTRA_ENABLE_UI)
    add_executable(HoverShapeGuardTest AestraUI/HoverShapeGuardTest.cpp)
    target_compile_definitions(HoverShapeGuardTest PRIVATE AESTRA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    add_test(NAME HoverShapeGuardTest COMMAND HoverShapeGuardTest)
    set_tests_properties(HoverShapeGuardTest PROPERTIES LABELS "ui;theme;guard;contract:application" TIMEOUT 120)

    aestra_require_ui_targets(HoverFillShapeTest AestraUI_Core)
    add_executable(HoverFillShapeTest AestraUI/HoverFillShapeTest.cpp)
    target_link_libraries(HoverFillShapeTest PRIVATE AestraUI_Core)
    target_include_directories(HoverFillShapeTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME HoverFillShapeTest COMMAND HoverFillShapeTest)
    set_tests_properties(HoverFillShapeTest PROPERTIES LABELS "ui;layout;geometry;regression;contract:application")
endif()

# Selection tokens guard: the accent / selection colours come from the theme's named tokens. Fails on a primary tinted
# with an alpha, a lerp toward it, a violet literal, or a local given an alpha after being assigned from the accent.
if(AESTRA_ENABLE_UI)
    add_executable(SelectionTokenGuardTest AestraUI/SelectionTokenGuardTest.cpp)
    target_compile_definitions(SelectionTokenGuardTest PRIVATE AESTRA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    add_test(NAME SelectionTokenGuardTest COMMAND SelectionTokenGuardTest)
    set_tests_properties(SelectionTokenGuardTest PROPERTIES LABELS "ui;theme;guard;contract:application" TIMEOUT 120)
endif()

# Ink theme: no assignable unit/track colour is in the violet family; saved violet colours still decode.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(TrackPaletteVioletTest AestraUI_Core)
    add_executable(TrackPaletteVioletTest AestraUI/TrackPaletteVioletTest.cpp)
    target_link_libraries(TrackPaletteVioletTest PRIVATE AestraUI_Core)
    target_include_directories(TrackPaletteVioletTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME TrackPaletteVioletTest COMMAND TrackPaletteVioletTest)
    set_tests_properties(TrackPaletteVioletTest PROPERTIES LABELS "ui;theme;palette;contract:application")
endif()

# Open rows show step lanes fitted to the unit (V81-AR1, FD-27 point 4).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(ArsenalStepLanesTest AestraUI_Core)
    add_executable(ArsenalStepLanesTest AestraUI/ArsenalStepLanesTest.cpp)
    target_link_libraries(ArsenalStepLanesTest PRIVATE AestraAudio AestraUI_Core)
    target_include_directories(ArsenalStepLanesTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ArsenalStepLanesTest COMMAND ArsenalStepLanesTest)
    set_tests_properties(ArsenalStepLanesTest PROPERTIES LABELS "ui;interaction;regression;contract:application")
endif()

# Patterns are one-click scenes in a strip under the Arsenal header (V81-AR1, FD-27 point 1).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(ArsenalSceneStripTest AestraUI_Core)
    add_executable(ArsenalSceneStripTest AestraUI/ArsenalSceneStripTest.cpp)
    target_link_libraries(ArsenalSceneStripTest PRIVATE AestraAudio AestraUI_Core)
    target_include_directories(ArsenalSceneStripTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ArsenalSceneStripTest COMMAND ArsenalSceneStripTest)
    set_tests_properties(ArsenalSceneStripTest PROPERTIES LABELS "ui;interaction;regression;contract:application")
endif()

# The Arsenal rack is grouped under headers; one layout answers layout, scroll and drop (V81-AR1, FD-27 point 2).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(ArsenalRackLayoutTest AestraUI_Core)
    add_executable(ArsenalRackLayoutTest AestraUI/ArsenalRackLayoutTest.cpp)
    target_link_libraries(ArsenalRackLayoutTest PRIVATE AestraAudio)
    target_include_directories(ArsenalRackLayoutTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ArsenalRackLayoutTest COMMAND ArsenalRackLayoutTest)
    set_tests_properties(ArsenalRackLayoutTest PROPERTIES LABELS "ui;interaction;regression;contract:application")

    # How a clip arrives on the timeline, and who draws what the pointer holds (owner, 22 Dec 2026).
    add_executable(TimelineLandingTest AestraUI/TimelineLandingTest.cpp)
    target_link_libraries(TimelineLandingTest PRIVATE AestraUI_Core)
    add_test(NAME TimelineLandingTest COMMAND TimelineLandingTest)
    set_tests_properties(TimelineLandingTest PROPERTIES LABELS "ui;interaction;regression;contract:application")
    # The preview draws the seconds that play, and a clip's bar and body share an edge (owner, 22 Dec 2026).
    add_executable(PreviewWindowTest AestraUI/PreviewWindowTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineClipPaint.cpp)
    target_link_libraries(PreviewWindowTest PRIVATE AestraUI_Core AestraAudioCore)
    add_test(NAME PreviewWindowTest COMMAND PreviewWindowTest)
    set_tests_properties(PreviewWindowTest PROPERTIES LABELS "ui;regression;contract:application")
    # Letters keep their gaps wherever a line starts (owner, 22 Dec 2026: "not well spaced out and clashes").
    add_executable(TextSpacingTest AestraUI/TextSpacingTest.cpp)
    add_test(NAME TextSpacingTest COMMAND TextSpacingTest)
    set_tests_properties(TextSpacingTest PROPERTIES LABELS "ui;regression;contract:application")
    add_executable(PianoRollLookTest AestraUI/PianoRollLookTest.cpp)
    target_link_libraries(PianoRollLookTest PRIVATE AestraUI_Core)
    add_test(NAME PianoRollLookTest COMMAND PianoRollLookTest)
    set_tests_properties(PianoRollLookTest PROPERTIES LABELS "ui;interaction;regression;contract:application")
endif()

# The inspector rack must follow the LAST-bound chain: bindEffectRack() used
# to append bindings and refreshRackDisplay() read the first match, so a
# selection switch left the rack bound to a chain that died with its channel
# (three SEGVs in one day — getPlugin() from refreshRackDisplay on a frame).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(PluginRackBindingLifecycleTest AestraUI_Core AestraUI_Platform)
    add_executable(PluginRackBindingLifecycleTest
        AestraUI/PluginRackBindingLifecycleTest.cpp
    )
    target_link_libraries(PluginRackBindingLifecycleTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(PluginRackBindingLifecycleTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME PluginRackBindingLifecycleTest COMMAND PluginRackBindingLifecycleTest)
    set_tests_properties(PluginRackBindingLifecycleTest PROPERTIES LABELS "ui;plugin;regression;contract:application")
endif()

# A sandboxed plugin's editor is its OWN window (HelperEditorHost.h), not the generic
# parameter grid. openPluginEditor() used to build a widget editor for every plugin, so
# VST3/CLAP GUI support that already existed in the host was unreachable.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(PluginEditorDispatchTest AestraUI_Core AestraUI_Platform)
    add_executable(PluginEditorDispatchTest
        AestraUI/PluginEditorDispatchTest.cpp
    )
    target_link_libraries(PluginEditorDispatchTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(PluginEditorDispatchTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME PluginEditorDispatchTest COMMAND PluginEditorDispatchTest)
    set_tests_properties(PluginEditorDispatchTest PROPERTIES LABELS "ui;plugin;regression;contract:plugins")
endif()

# The preset bar in every plugin window (V83-S2, FD-72): step, browse by ear (Esc puts back, Enter keeps as one
# undo), Save with the name filled in, A|B, and keys only while a popover is open.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(PluginPresetBarTest AestraUI_Core AestraUI_Platform)
    add_executable(PluginPresetBarTest AestraUI/PluginPresetBarTest.cpp)
    target_link_libraries(PluginPresetBarTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(PluginPresetBarTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME PluginPresetBarTest COMMAND PluginPresetBarTest)
    set_tests_properties(PluginPresetBarTest PROPERTIES LABELS "ui;plugin;presets;contract:application")
endif()

# Undo in a plugin window (owner, 22 Dec 2026): one step per gesture, never for automation or a preset.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(PluginEditUndoTest AestraUI_Core AestraUI_Platform)
    add_executable(PluginEditUndoTest AestraUI/PluginEditUndoTest.cpp)
    target_link_libraries(PluginEditUndoTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(PluginEditUndoTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME PluginEditUndoTest COMMAND PluginEditUndoTest)
    set_tests_properties(PluginEditUndoTest PROPERTIES LABELS "ui;plugin;undo;regression;contract:application")
endif()

# Floating panels must only raise themselves on presses inside their bounds:
# the overlay forwards every press to every visible panel, so a transport-bar
# click must not pop panels to the front (the Arsenal-mode double-stop bug).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(WindowPanelRaiseTest AestraUI_Core AestraUI_Platform)
    add_executable(WindowPanelRaiseTest
        AestraUI/WindowPanelRaiseTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/WindowPanel.cpp
    )
    target_link_libraries(WindowPanelRaiseTest PRIVATE AestraUI_Core AestraUI_Platform)
    target_include_directories(WindowPanelRaiseTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Panels
    )
    add_test(NAME WindowPanelRaiseTest COMMAND WindowPanelRaiseTest)
    set_tests_properties(WindowPanelRaiseTest PROPERTIES LABELS "ui;input;regression;contract:application")
endif()

# A panel's frame is drawn over its content, so all four sides show (QA 6 Dec: only the top line did).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(WindowPanelFrameOnTopTest AestraUI_Core AestraUI_Platform)
    add_executable(WindowPanelFrameOnTopTest
        AestraUI/WindowPanelFrameOnTopTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/WindowPanel.cpp
    )
    target_link_libraries(WindowPanelFrameOnTopTest PRIVATE AestraUI_Core AestraUI_Platform)
    target_include_directories(WindowPanelFrameOnTopTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/Tests
    )
    add_test(NAME WindowPanelFrameOnTopTest COMMAND WindowPanelFrameOnTopTest)
    set_tests_properties(WindowPanelFrameOnTopTest PROPERTIES LABELS "ui;layout;regression;contract:application")
endif()

# Versions panel (class TakesPanel): takes manifest listing, actions, inline rename, non-destructive branching.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(TakesHistoryPanelTest AestraUI_Core)
    add_executable(TakesHistoryPanelTest
        AestraUI/TakesHistoryPanelTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/WindowPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/TakesPanel.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/TakeManager.cpp
    )
    target_link_libraries(TakesHistoryPanelTest PRIVATE AestraUI_Core AestraAudio)
    target_include_directories(TakesHistoryPanelTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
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
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/Source/Panels
    )
    add_test(NAME TakesHistoryPanelTest COMMAND TakesHistoryPanelTest)
    set_tests_properties(TakesHistoryPanelTest PROPERTIES LABELS "ui;takes;versions;regression;contract:application")
endif()

# Plugin-browser filtering must preserve selection by stable plugin ID rather
# than silently selecting whichever row inherits the old numeric index.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(PluginBrowserSelectionTest AestraUI_Core AestraUI_Platform)
    add_executable(PluginBrowserSelectionTest AestraUI/PluginBrowserSelectionTest.cpp)
    target_link_libraries(PluginBrowserSelectionTest PRIVATE AestraUI_Core AestraUI_Platform)
    target_include_directories(PluginBrowserSelectionTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
    )
    add_test(NAME PluginBrowserSelectionTest COMMAND PluginBrowserSelectionTest)
    set_tests_properties(PluginBrowserSelectionTest PROPERTIES LABELS "ui;plugin-browser;regression;contract:application")
endif()

# The inspector's insert rack: replacing a plugin in place from its right-click menu, and the dry/wet
# knob returning to fully wet on a double-click.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(InsertRackReplaceAndResetTest AestraUI_Core AestraUI_Platform)
    add_executable(InsertRackReplaceAndResetTest AestraUI/InsertRackReplaceAndResetTest.cpp)
    target_link_libraries(InsertRackReplaceAndResetTest PRIVATE AestraUI_Core AestraUI_Platform)
    target_include_directories(InsertRackReplaceAndResetTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
    )
    add_test(NAME InsertRackReplaceAndResetTest COMMAND InsertRackReplaceAndResetTest)
    set_tests_properties(InsertRackReplaceAndResetTest PROPERTIES LABELS "ui;mixer;inserts;regression;contract:application")
endif()

if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(PluginPictureTest AestraUI_Core AestraUI_Platform)
    add_executable(PluginPictureTest AestraUI/PluginPictureTest.cpp)
    target_link_libraries(PluginPictureTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(PluginPictureTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    )
    add_test(NAME PluginPictureTest COMMAND PluginPictureTest)
    set_tests_properties(PluginPictureTest PROPERTIES LABELS "ui;plugins;contract:application")
endif()

if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(InsertRackClipTest AestraUI_Core AestraUI_Platform)
    add_executable(InsertRackClipTest AestraUI/InsertRackClipTest.cpp)
    target_link_libraries(InsertRackClipTest PRIVATE AestraUI_Core AestraUI_Platform)
    target_include_directories(InsertRackClipTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
    )
    add_test(NAME InsertRackClipTest COMMAND InsertRackClipTest)
    set_tests_properties(InsertRackClipTest PROPERTIES LABELS "ui;mixer;inserts;regression;contract:application")
endif()

if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(DividerLayeringTest AestraUI_Core)
    add_executable(DividerLayeringTest AestraUI/DividerLayeringTest.cpp)
    target_link_libraries(DividerLayeringTest PRIVATE AestraUI_Core)
    target_include_directories(DividerLayeringTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME DividerLayeringTest COMMAND DividerLayeringTest)
    set_tests_properties(DividerLayeringTest PROPERTIES LABELS "ui;input;regression;contract:application")
endif()

if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(UIInsertRoutePickerTest AestraUI_Core)
    add_executable(UIInsertRoutePickerTest AestraUI/UIInsertRoutePickerTest.cpp)
    target_link_libraries(UIInsertRoutePickerTest PRIVATE AestraUI_Core AestraPlat)
    target_include_directories(UIInsertRoutePickerTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
    )
    add_test(NAME UIInsertRoutePickerTest COMMAND UIInsertRoutePickerTest)
    set_tests_properties(UIInsertRoutePickerTest PROPERTIES LABELS "ui;routing;regression;contract:application")
endif()

# NUITextInput Layout / Caret / Selection regression tests
# Guarded on AESTRA_ENABLE_UI: headless/CI disables the AestraUI subtree.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(NUITextInputLayoutTest AestraUI_Core)
    add_executable(NUITextInputLayoutTest AestraUI/NUITextInputLayoutTest.cpp)
    target_link_libraries(NUITextInputLayoutTest PRIVATE AestraUI_Core AestraPlat)
    target_include_directories(NUITextInputLayoutTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraPlat/include
    )
    add_test(NAME NUITextInputLayoutTest COMMAND NUITextInputLayoutTest)
    set_tests_properties(NUITextInputLayoutTest PROPERTIES LABELS "ui;textinput;regression;contract:application")
    message(STATUS "NUITextInputLayoutTest added - multiline layout/caret regression tests")
endif()

# NUITextInput editing semantics — typing over a selection must replace it,
# matching the paste path. Kept separate from the layout tests so the
# behavioural regression stays legible.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(NUITextInputEditingTest AestraUI_Core)
    add_executable(NUITextInputEditingTest AestraUI/NUITextInputEditingTest.cpp)
    target_link_libraries(NUITextInputEditingTest PRIVATE AestraUI_Core AestraPlat)
    target_include_directories(NUITextInputEditingTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraPlat/include
    )
    add_test(NAME NUITextInputEditingTest COMMAND NUITextInputEditingTest)
    set_tests_properties(NUITextInputEditingTest PROPERTIES LABELS "ui;textinput;regression;contract:application")
    message(STATUS "NUITextInputEditingTest added - selection-replace editing regression tests")
endif()

# Mixer inspector collapse — explicit preference vs. width-derived constraint.
# Header-only state machine, so this needs no UI or renderer to run.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraUI/InspectorCollapseStateTest.cpp")
    add_executable(InspectorCollapseStateTest AestraUI/InspectorCollapseStateTest.cpp)
    target_include_directories(InspectorCollapseStateTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
    )
    add_test(NAME InspectorCollapseStateTest COMMAND InspectorCollapseStateTest)
    set_tests_properties(InspectorCollapseStateTest PROPERTIES LABELS "ui;mixer;regression;contract:application")
    message(STATUS "InspectorCollapseStateTest added - inspector collapse preference/constraint tests")
endif()

if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(NUIDropdownInteractionTest AestraUI_Core)
    aestra_require_ui_targets(NUIComponentTooltipTest AestraUI_Core)
    aestra_require_ui_targets(NUIHiddenChildDispatchTest AestraUI_Core)
    aestra_require_ui_targets(NUIWidgetHiddenInputTest AestraUI_Core AestraUI_Platform)
    add_executable(NUIDropdownInteractionTest AestraUI/NUIDropdownInteractionTest.cpp)
    target_link_libraries(NUIDropdownInteractionTest PRIVATE AestraUI_Core)
    target_include_directories(NUIDropdownInteractionTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
    )
    add_test(NAME NUIDropdownInteractionTest COMMAND NUIDropdownInteractionTest)
    set_tests_properties(NUIDropdownInteractionTest PROPERTIES LABELS "ui;dropdown;regression;contract:application")

    # Open popup lists draw in the root overlay pass, above every panel and
    # outside ancestor clips, and take input inside their bounds first.
    aestra_require_ui_targets(DropdownOverlayTest AestraUI_Core)
    add_executable(DropdownOverlayTest AestraUI/DropdownOverlayTest.cpp)
    target_link_libraries(DropdownOverlayTest PRIVATE AestraUI_Core AestraPlat)
    target_include_directories(DropdownOverlayTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
    )
    add_test(NAME DropdownOverlayTest COMMAND DropdownOverlayTest)
    set_tests_properties(DropdownOverlayTest PROPERTIES LABELS "ui;dropdown;overlay;regression;contract:application")

    add_executable(NUIComponentTooltipTest AestraUI/NUIComponentTooltipTest.cpp)
    target_link_libraries(NUIComponentTooltipTest PRIVATE AestraUI_Core)
    target_include_directories(NUIComponentTooltipTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
    )
    add_test(NAME NUIComponentTooltipTest COMMAND NUIComponentTooltipTest)
    set_tests_properties(NUIComponentTooltipTest PROPERTIES LABELS "ui;tooltip;regression;contract:application")

    # #672: an inactive workspace must never intercept the active one's input.
    add_executable(NUIHiddenChildDispatchTest AestraUI/NUIHiddenChildDispatchTest.cpp)
    target_link_libraries(NUIHiddenChildDispatchTest PRIVATE AestraUI_Core)
    target_include_directories(NUIHiddenChildDispatchTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
    )
    add_test(NAME NUIHiddenChildDispatchTest COMMAND NUIHiddenChildDispatchTest)
    set_tests_properties(NUIHiddenChildDispatchTest PROPERTIES LABELS "ui;dispatch;regression;contract:application")

    # #672 leaf side: a widget handed an event directly (bypassing the parent-side
    # filter added in #674) must still refuse it while hidden.
    add_executable(NUIWidgetHiddenInputTest AestraUI/NUIWidgetHiddenInputTest.cpp)
    target_link_libraries(NUIWidgetHiddenInputTest PRIVATE AestraUI_Core AestraUI_Platform)
    target_include_directories(NUIWidgetHiddenInputTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
    )
    add_test(NAME NUIWidgetHiddenInputTest COMMAND NUIWidgetHiddenInputTest)
    set_tests_properties(NUIWidgetHiddenInputTest PROPERTIES LABELS "ui;dispatch;regression;contract:application")

    # V82-P12: the one layout every Settings page uses (canvas-2 board 2).
    aestra_require_ui_targets(SettingsFormTest AestraUI_Core)
    add_executable(SettingsFormTest AestraUI/SettingsFormTest.cpp ${CMAKE_SOURCE_DIR}/Source/Settings/SettingsForm.cpp)
    target_link_libraries(SettingsFormTest PRIVATE AestraUI_Core)
    target_include_directories(SettingsFormTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
    )
    add_test(NAME SettingsFormTest COMMAND SettingsFormTest)
    set_tests_properties(SettingsFormTest PROPERTIES LABELS "ui;settings;regression;contract:application")
endif()

# V8-W2: the clip context menu shipped with no test at all, so the checklist read
# "not started" and the canonical plan still calls it absent. This gates the
# acceptance criterion — clip operations reachable from the clip, not only from a
# panel or shortcut. TrackUIComponent publishes clip hit-boxes only while
# painting, so the test drives a paint pass through Tests/Support/NullRenderer.h.
# TrackManagerUI's class is split across seven translation units and
# TrackUIComponent dynamic_casts to it, so the whole set is needed for its vtable.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(ClipContextMenuReachabilityTest AestraUI_Core AestraUI_Platform AestraUI_OpenGL)
    add_executable(ClipContextMenuReachabilityTest
        AestraUI/ClipContextMenuReachabilityTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponent.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentAutomationClips.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentHeader.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentMute.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentPieces.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentStack.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentSplit.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentComp.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentAutomationRow.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineClipPaint.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/AutomationClipLayer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUI.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUISelection.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipOps.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipJobs.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipJobs.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIDragDrop.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIEvents.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIMarkers.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIRender.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIToolbar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIAutomation.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIView.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIFold.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipTools.cpp
        # Referenced by the TrackManagerUI set; same files PianoRollPanelPersistenceTest
        # compiles in.
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapBar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapRenderer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineSummaryCache.cpp
    )
    # TrackManagerUIRender references the FBO render cache. The test never reaches
    # that path — NullRenderer::getRenderCache() returns nullptr, so the documented
    # no-cache branch runs — but the symbols are needed at link time. The cache
    # lives in AestraUI_OpenGL, which also carries the glad and FreeType include
    # paths its header needs. Note AestraUI_OpenGL deliberately does not link
    # OpenGL::GL: glad resolves GL entry points dynamically, and this test never
    # initialises them.
    target_link_libraries(ClipContextMenuReachabilityTest PRIVATE
        AestraUI_Core AestraUI_Platform AestraUI_OpenGL AestraAudio AestraCore)
    target_include_directories(ClipContextMenuReachabilityTest PRIVATE
        ${CMAKE_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
        # TrackManagerUI.h pulls MixerPanel.h and PianoRollPanel.h transitively
        # without using either, so these are needed to compile, not to link.
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/Source/Settings
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
        ${CMAKE_SOURCE_DIR}/AestraUI/Helpers
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ClipContextMenuReachabilityTest COMMAND ClipContextMenuReachabilityTest)
    set_tests_properties(ClipContextMenuReachabilityTest PROPERTIES
        LABELS "ui;menu;interaction;timeline;regression;contract:application")
    # Selection System Spec slice 2: timeline tracks and clips in the one SelectionModel.
    add_executable(TimelineSelectionModelTest
        AestraUI/TimelineSelectionModelTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponent.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentAutomationClips.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentHeader.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentMute.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentPieces.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentStack.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentSplit.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentComp.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentAutomationRow.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineClipPaint.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/AutomationClipLayer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUI.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUISelection.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipOps.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipJobs.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipJobs.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIDragDrop.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIEvents.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIMarkers.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIRender.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIToolbar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIAutomation.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIView.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIFold.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipTools.cpp
        # Referenced by the TrackManagerUI set; same files PianoRollPanelPersistenceTest
        # compiles in.
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapBar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapRenderer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineSummaryCache.cpp
    )
    # TrackManagerUIRender references the FBO render cache. The test never reaches
    # that path — NullRenderer::getRenderCache() returns nullptr, so the documented
    # no-cache branch runs — but the symbols are needed at link time. The cache
    # lives in AestraUI_OpenGL, which also carries the glad and FreeType include
    # paths its header needs. Note AestraUI_OpenGL deliberately does not link
    # OpenGL::GL: glad resolves GL entry points dynamically, and this test never
    # initialises them.
    target_link_libraries(TimelineSelectionModelTest PRIVATE
        AestraUI_Core AestraUI_Platform AestraUI_OpenGL AestraAudio AestraCore)
    target_include_directories(TimelineSelectionModelTest PRIVATE
        ${CMAKE_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
        # TrackManagerUI.h pulls MixerPanel.h and PianoRollPanel.h transitively
        # without using either, so these are needed to compile, not to link.
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/Source/Settings
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
        ${CMAKE_SOURCE_DIR}/AestraUI/Helpers
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME TimelineSelectionModelTest COMMAND TimelineSelectionModelTest)
    set_tests_properties(TimelineSelectionModelTest PROPERTIES
        LABELS "ui;selection;timeline;regression;contract:application")
endif()

# #994/#673: a storm of row rebuilds (undo/redo, lane edits, menus, hover, paint) under ASan.
# Same translation-unit set as ClipContextMenuReachabilityTest; the paint pass goes through NullRenderer.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(TrackRefreshStormTest AestraUI_Core AestraUI_Platform AestraUI_OpenGL)
    add_executable(TrackRefreshStormTest
        AestraUI/TrackRefreshStormTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponent.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentAutomationClips.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentHeader.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentMute.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentPieces.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentStack.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentSplit.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentComp.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentAutomationRow.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineClipPaint.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/AutomationClipLayer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUI.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUISelection.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipOps.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipJobs.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipJobs.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIDragDrop.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIEvents.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIMarkers.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIRender.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIToolbar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIAutomation.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIView.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIFold.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipTools.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapBar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapRenderer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineSummaryCache.cpp
    )
    target_link_libraries(TrackRefreshStormTest PRIVATE
        AestraUI_Core AestraUI_Platform AestraUI_OpenGL AestraAudio AestraCore)
    target_include_directories(TrackRefreshStormTest PRIVATE
        ${CMAKE_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/Source/Settings
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
        ${CMAKE_SOURCE_DIR}/AestraUI/Helpers
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME TrackRefreshStormTest COMMAND TrackRefreshStormTest)
    set_tests_properties(TrackRefreshStormTest PROPERTIES
        LABELS "ui;timeline;regression;contract:application")
endif()

# The pointer vanished over the transport bar: the minimap's hover claim outlived the hover (owner, 6 Nov 2026).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(TimelineMinimapCursorClaimTest AestraUI_Core AestraUI_Platform AestraUI_OpenGL)
    add_executable(TimelineMinimapCursorClaimTest
        AestraUI/TimelineMinimapCursorClaimTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponent.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentAutomationClips.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentHeader.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentMute.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentPieces.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentStack.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentSplit.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentComp.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentAutomationRow.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineClipPaint.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/AutomationClipLayer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUI.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUISelection.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipOps.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipJobs.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipJobs.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIDragDrop.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIEvents.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIMarkers.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIRender.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIToolbar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIAutomation.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIView.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIFold.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipTools.cpp
        # Referenced by the TrackManagerUI set; same files PianoRollPanelPersistenceTest
        # compiles in.
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapBar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapRenderer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineSummaryCache.cpp
    )
    # TrackManagerUIRender references the FBO render cache. The test never reaches
    # that path — NullRenderer::getRenderCache() returns nullptr, so the documented
    # no-cache branch runs — but the symbols are needed at link time. The cache
    # lives in AestraUI_OpenGL, which also carries the glad and FreeType include
    # paths its header needs. Note AestraUI_OpenGL deliberately does not link
    # OpenGL::GL: glad resolves GL entry points dynamically, and this test never
    # initialises them.
    target_link_libraries(TimelineMinimapCursorClaimTest PRIVATE
        AestraUI_Core AestraUI_Platform AestraUI_OpenGL AestraAudio AestraCore)
    target_include_directories(TimelineMinimapCursorClaimTest PRIVATE
        ${CMAKE_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
        # TrackManagerUI.h pulls MixerPanel.h and PianoRollPanel.h transitively
        # without using either, so these are needed to compile, not to link.
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/Source/Settings
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
        ${CMAKE_SOURCE_DIR}/AestraUI/Helpers
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME TimelineMinimapCursorClaimTest COMMAND TimelineMinimapCursorClaimTest)
    set_tests_properties(TimelineMinimapCursorClaimTest PROPERTIES
        LABELS "ui;cursor;interaction;timeline;regression;contract:application")
endif()

# A selection of several clips copies, pastes, drags and nudges as one block (owner report, 2026-10-11).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(ClipGroupOpsTest AestraUI_Core AestraUI_Platform AestraUI_OpenGL)
    add_executable(ClipGroupOpsTest
        AestraUI/ClipGroupOpsTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponent.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentAutomationClips.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentHeader.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentMute.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentPieces.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentStack.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentSplit.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentComp.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentAutomationRow.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineClipPaint.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/AutomationClipLayer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUI.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUISelection.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipOps.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipJobs.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipJobs.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIDragDrop.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIEvents.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIMarkers.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIRender.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIToolbar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIAutomation.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIView.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIFold.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipTools.cpp
        # Referenced by the TrackManagerUI set; same files PianoRollPanelPersistenceTest
        # compiles in.
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapBar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapRenderer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineSummaryCache.cpp
    )
    # TrackManagerUIRender references the FBO render cache. The test never reaches
    # that path — NullRenderer::getRenderCache() returns nullptr, so the documented
    # no-cache branch runs — but the symbols are needed at link time. The cache
    # lives in AestraUI_OpenGL, which also carries the glad and FreeType include
    # paths its header needs. Note AestraUI_OpenGL deliberately does not link
    # OpenGL::GL: glad resolves GL entry points dynamically, and this test never
    # initialises them.
    target_link_libraries(ClipGroupOpsTest PRIVATE
        AestraUI_Core AestraUI_Platform AestraUI_OpenGL AestraAudio AestraCore)
    target_include_directories(ClipGroupOpsTest PRIVATE
        ${CMAKE_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
        # TrackManagerUI.h pulls MixerPanel.h and PianoRollPanel.h transitively
        # without using either, so these are needed to compile, not to link.
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/Source/Settings
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
        ${CMAKE_SOURCE_DIR}/AestraUI/Helpers
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ClipGroupOpsTest COMMAND ClipGroupOpsTest)
    set_tests_properties(ClipGroupOpsTest PROPERTIES
        LABELS "ui;menu;interaction;timeline;regression;contract:application")
endif()

# A clip-drag release that changed nothing must do nothing: no row rebuild, no
# MIDI reschedule (which cut sounding notes), no undo step. Same TrackManagerUI
# translation-unit set as ClipContextMenuReachabilityTest.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(ClipDragReleaseTest AestraUI_Core AestraUI_Platform AestraUI_OpenGL)
    add_executable(ClipDragReleaseTest
        AestraUI/ClipDragReleaseTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponent.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentAutomationClips.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentHeader.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentMute.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentPieces.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentStack.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentSplit.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentComp.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentAutomationRow.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineClipPaint.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/AutomationClipLayer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUI.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUISelection.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipOps.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipJobs.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipJobs.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIDragDrop.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIEvents.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIMarkers.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIRender.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIToolbar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIAutomation.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIView.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIFold.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipTools.cpp
        # Referenced by the TrackManagerUI set; same files PianoRollPanelPersistenceTest
        # compiles in.
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapBar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapRenderer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineSummaryCache.cpp
    )
    # TrackManagerUIRender references the FBO render cache. The test never reaches
    # that path — NullRenderer::getRenderCache() returns nullptr, so the documented
    # no-cache branch runs — but the symbols are needed at link time. The cache
    # lives in AestraUI_OpenGL, which also carries the glad and FreeType include
    # paths its header needs. Note AestraUI_OpenGL deliberately does not link
    # OpenGL::GL: glad resolves GL entry points dynamically, and this test never
    # initialises them.
    target_link_libraries(ClipDragReleaseTest PRIVATE
        AestraUI_Core AestraUI_Platform AestraUI_OpenGL AestraAudio AestraCore)
    target_include_directories(ClipDragReleaseTest PRIVATE
        ${CMAKE_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
        # TrackManagerUI.h pulls MixerPanel.h and PianoRollPanel.h transitively
        # without using either, so these are needed to compile, not to link.
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/Source/Settings
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
        ${CMAKE_SOURCE_DIR}/AestraUI/Helpers
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ClipDragReleaseTest COMMAND ClipDragReleaseTest)
    set_tests_properties(ClipDragReleaseTest PROPERTIES
        LABELS "ui;interaction;timeline;playback;regression;contract:application")
endif()

# Owner 2026-11-08: a drop into a project with no used tracks lands on Track 1, the next on Track 2; the number by a
# track name is its place, never a digit from a sample name.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(TimelineDropTargetTest AestraUI_Core AestraUI_Platform AestraUI_OpenGL)
    add_executable(TimelineDropTargetTest
        AestraUI/TimelineDropTargetTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponent.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentAutomationClips.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentHeader.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentMute.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentPieces.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentStack.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentSplit.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentComp.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentAutomationRow.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineClipPaint.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/AutomationClipLayer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUI.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUISelection.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipOps.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipJobs.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipJobs.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIDragDrop.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIEvents.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIMarkers.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIRender.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIToolbar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIAutomation.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIView.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIFold.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipTools.cpp
        # Referenced by the TrackManagerUI set; same files PianoRollPanelPersistenceTest
        # compiles in.
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapBar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapRenderer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineSummaryCache.cpp
    )
    # TrackManagerUIRender references the FBO render cache. The test never reaches
    # that path — NullRenderer::getRenderCache() returns nullptr, so the documented
    # no-cache branch runs — but the symbols are needed at link time. The cache
    # lives in AestraUI_OpenGL, which also carries the glad and FreeType include
    # paths its header needs. Note AestraUI_OpenGL deliberately does not link
    # OpenGL::GL: glad resolves GL entry points dynamically, and this test never
    # initialises them.
    target_link_libraries(TimelineDropTargetTest PRIVATE
        AestraUI_Core AestraUI_Platform AestraUI_OpenGL AestraAudio AestraCore)
    target_include_directories(TimelineDropTargetTest PRIVATE
        ${CMAKE_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
        # TrackManagerUI.h pulls MixerPanel.h and PianoRollPanel.h transitively
        # without using either, so these are needed to compile, not to link.
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/Source/Settings
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
        ${CMAKE_SOURCE_DIR}/AestraUI/Helpers
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME TimelineDropTargetTest COMMAND TimelineDropTargetTest)
    set_tests_properties(TimelineDropTargetTest PROPERTIES
        LABELS "ui;interaction;timeline;playback;regression;contract:application")
endif()

# Where a press on a clip lands (resize / fade / split / move): owner reports 2026-11-07.
# Same TrackManagerUI translation-unit set as ClipDragReleaseTest.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(ClipEdgeZonesTest AestraUI_Core AestraUI_Platform AestraUI_OpenGL)
    add_executable(ClipEdgeZonesTest
        AestraUI/ClipEdgeZonesTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponent.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentAutomationClips.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentHeader.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentMute.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentPieces.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentStack.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentSplit.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentComp.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentAutomationRow.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineClipPaint.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/AutomationClipLayer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUI.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUISelection.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipOps.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipJobs.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipJobs.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIDragDrop.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIEvents.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIMarkers.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIRender.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIToolbar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIAutomation.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIView.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIFold.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipTools.cpp
        # Referenced by the TrackManagerUI set; same files PianoRollPanelPersistenceTest
        # compiles in.
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapBar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapRenderer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineSummaryCache.cpp
    )
    # TrackManagerUIRender references the FBO render cache. The test never reaches
    # that path — NullRenderer::getRenderCache() returns nullptr, so the documented
    # no-cache branch runs — but the symbols are needed at link time. The cache
    # lives in AestraUI_OpenGL, which also carries the glad and FreeType include
    # paths its header needs. Note AestraUI_OpenGL deliberately does not link
    # OpenGL::GL: glad resolves GL entry points dynamically, and this test never
    # initialises them.
    target_link_libraries(ClipEdgeZonesTest PRIVATE
        AestraUI_Core AestraUI_Platform AestraUI_OpenGL AestraAudio AestraCore)
    target_include_directories(ClipEdgeZonesTest PRIVATE
        ${CMAKE_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
        # TrackManagerUI.h pulls MixerPanel.h and PianoRollPanel.h transitively
        # without using either, so these are needed to compile, not to link.
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/Source/Settings
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
        ${CMAKE_SOURCE_DIR}/AestraUI/Helpers
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ClipEdgeZonesTest COMMAND ClipEdgeZonesTest)
    set_tests_properties(ClipEdgeZonesTest PROPERTIES
        LABELS "ui;interaction;timeline;regression;contract:application")
endif()

# V8-G1: UI headless scenarios, modelled on Tests/headless_scenarios.json. Each
# scenario in Tests/ui_scenarios.json drives a real TrackManagerUI with real mouse
# events and checks clip placement, undo depth and layout problems. Same
# TrackManagerUI translation-unit set as ClipDragReleaseTest.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(UIScenarioTest AestraUI_Core AestraUI_Platform AestraUI_OpenGL)
    add_executable(UIScenarioTest
        AestraUI/UIScenarioTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponent.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentAutomationClips.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentHeader.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentMute.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentPieces.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentStack.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentSplit.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentComp.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentAutomationRow.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineClipPaint.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/AutomationClipLayer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUI.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUISelection.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipOps.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipJobs.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipJobs.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIDragDrop.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIEvents.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIMarkers.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIRender.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIToolbar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIAutomation.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIView.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIFold.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipTools.cpp
        # Referenced by the TrackManagerUI set; same files PianoRollPanelPersistenceTest
        # compiles in.
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapBar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapRenderer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineSummaryCache.cpp
    )
    # TrackManagerUIRender references the FBO render cache. The test never reaches
    # that path — NullRenderer::getRenderCache() returns nullptr, so the documented
    # no-cache branch runs — but the symbols are needed at link time. The cache
    # lives in AestraUI_OpenGL, which also carries the glad and FreeType include
    # paths its header needs. Note AestraUI_OpenGL deliberately does not link
    # OpenGL::GL: glad resolves GL entry points dynamically, and this test never
    # initialises them.
    target_link_libraries(UIScenarioTest PRIVATE
        AestraUI_Core AestraUI_Platform AestraUI_OpenGL AestraAudio AestraCore)
    target_include_directories(UIScenarioTest PRIVATE
        ${CMAKE_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
        # TrackManagerUI.h pulls MixerPanel.h and PianoRollPanel.h transitively
        # without using either, so these are needed to compile, not to link.
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/Source/Settings
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
        ${CMAKE_SOURCE_DIR}/AestraUI/Helpers
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    target_compile_definitions(UIScenarioTest PRIVATE
        AESTRA_UI_SCENARIO_FILE="${CMAKE_SOURCE_DIR}/Tests/ui_scenarios.json")
    add_test(NAME UIScenarioTest COMMAND UIScenarioTest)
    set_tests_properties(UIScenarioTest PROPERTIES
        LABELS "ui;scenario;interaction;timeline;layout;regression;contract:application")
endif()

# SPEC 3 §3.1: follow-playhead is the user's choice; focus only suspends it.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(TimelineFollowPreferenceTest AestraUI_Core AestraUI_Platform AestraUI_OpenGL)
    add_executable(TimelineFollowPreferenceTest
        AestraUI/TimelineFollowPreferenceTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponent.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentAutomationClips.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentHeader.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentMute.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentPieces.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentStack.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentSplit.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentComp.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentAutomationRow.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineClipPaint.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/AutomationClipLayer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUI.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUISelection.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipOps.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipJobs.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipJobs.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIDragDrop.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIEvents.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIMarkers.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIRender.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIToolbar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIAutomation.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIView.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIFold.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipTools.cpp
        # Referenced by the TrackManagerUI set; same files PianoRollPanelPersistenceTest
        # compiles in.
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapBar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapRenderer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineSummaryCache.cpp
    )
    # TrackManagerUIRender references the FBO render cache. The test never reaches
    # that path — NullRenderer::getRenderCache() returns nullptr, so the documented
    # no-cache branch runs — but the symbols are needed at link time. The cache
    # lives in AestraUI_OpenGL, which also carries the glad and FreeType include
    # paths its header needs. Note AestraUI_OpenGL deliberately does not link
    # OpenGL::GL: glad resolves GL entry points dynamically, and this test never
    # initialises them.
    target_link_libraries(TimelineFollowPreferenceTest PRIVATE
        AestraUI_Core AestraUI_Platform AestraUI_OpenGL AestraAudio AestraCore)
    target_include_directories(TimelineFollowPreferenceTest PRIVATE
        ${CMAKE_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
        # TrackManagerUI.h pulls MixerPanel.h and PianoRollPanel.h transitively
        # without using either, so these are needed to compile, not to link.
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/Source/Settings
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
        ${CMAKE_SOURCE_DIR}/AestraUI/Helpers
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME TimelineFollowPreferenceTest COMMAND TimelineFollowPreferenceTest)
    set_tests_properties(TimelineFollowPreferenceTest PROPERTIES
        LABELS "ui;timeline;preferences;regression;contract:application")
endif()

# SPEC 3 §1.2: a left click on empty grid (or Esc) clears the ruler zone; the grid marquees by default.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(TimelineGridSelectionTest AestraUI_Core AestraUI_Platform AestraUI_OpenGL)
    add_executable(TimelineGridSelectionTest
        AestraUI/TimelineGridSelectionTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponent.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentAutomationClips.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentHeader.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentMute.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentPieces.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentStack.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentSplit.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentComp.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentAutomationRow.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineClipPaint.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/AutomationClipLayer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUI.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUISelection.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipOps.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipJobs.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipJobs.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIDragDrop.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIEvents.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIMarkers.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIRender.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIToolbar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIAutomation.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIView.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIFold.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipTools.cpp
        # Referenced by the TrackManagerUI set; same files PianoRollPanelPersistenceTest
        # compiles in.
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapBar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapRenderer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineSummaryCache.cpp
    )
    # TrackManagerUIRender references the FBO render cache. The test never reaches
    # that path — NullRenderer::getRenderCache() returns nullptr, so the documented
    # no-cache branch runs — but the symbols are needed at link time. The cache
    # lives in AestraUI_OpenGL, which also carries the glad and FreeType include
    # paths its header needs. Note AestraUI_OpenGL deliberately does not link
    # OpenGL::GL: glad resolves GL entry points dynamically, and this test never
    # initialises them.
    target_link_libraries(TimelineGridSelectionTest PRIVATE
        AestraUI_Core AestraUI_Platform AestraUI_OpenGL AestraAudio AestraCore)
    target_include_directories(TimelineGridSelectionTest PRIVATE
        ${CMAKE_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
        # TrackManagerUI.h pulls MixerPanel.h and PianoRollPanel.h transitively
        # without using either, so these are needed to compile, not to link.
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/Source/Settings
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
        ${CMAKE_SOURCE_DIR}/AestraUI/Helpers
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME TimelineGridSelectionTest COMMAND TimelineGridSelectionTest)
    set_tests_properties(TimelineGridSelectionTest PROPERTIES
        LABELS "ui;timeline;selection;regression;contract:application")
endif()

# Song markers on the ruler (v0.8.3 essentials, slice 2): the chip layer, its
# hit-tests, the drag as one undo step, the inline rename and the keyboard.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(MarkerRulerTest AestraUI_Core AestraUI_Platform AestraUI_OpenGL)
    add_executable(MarkerRulerTest
        AestraUI/MarkerRulerTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponent.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentAutomationClips.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentHeader.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentMute.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentPieces.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentStack.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentSplit.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentComp.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentAutomationRow.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineClipPaint.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/AutomationClipLayer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUI.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUISelection.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipOps.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipJobs.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipJobs.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIDragDrop.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIEvents.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIMarkers.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIRender.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIMarkers.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIToolbar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIAutomation.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIView.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIFold.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipTools.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapBar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapRenderer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineSummaryCache.cpp
    )
    target_link_libraries(MarkerRulerTest PRIVATE
        AestraUI_Core AestraUI_Platform AestraUI_OpenGL AestraAudio AestraCore)
    target_include_directories(MarkerRulerTest PRIVATE
        ${CMAKE_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/Source/Settings
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
        ${CMAKE_SOURCE_DIR}/AestraUI/Helpers
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME MarkerRulerTest COMMAND MarkerRulerTest)
    set_tests_properties(MarkerRulerTest PROPERTIES
        LABELS "ui;timeline;markers;regression;contract:application")
endif()

# Shortcuts tell the truth (owner request 21 Dec 2026): the keys the app names in tooltips and menus (R Record, S Solo,
# O Arm, Enter Open) are driven through the real key entry points, on a real timeline and a real transport bar.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(ShortcutTruthTest AestraUI_Core AestraUI_Platform AestraUI_OpenGL)
    add_executable(ShortcutTruthTest
        AestraUI/ShortcutTruthTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Panels/TransportBar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TransportInfoContainer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponent.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentAutomationClips.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentHeader.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentMute.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentPieces.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentStack.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentSplit.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentComp.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackUIComponentAutomationRow.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineClipPaint.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/AutomationClipLayer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUI.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUISelection.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipOps.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipJobs.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipJobs.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIDragDrop.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIEvents.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIMarkers.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIRender.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIMarkers.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIToolbar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIAutomation.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIView.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIFold.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TrackManagerUIClipTools.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapBar.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineMinimapRenderer.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/TimelineSummaryCache.cpp
    )
    target_link_libraries(ShortcutTruthTest PRIVATE
        AestraUI_Core AestraUI_Platform AestraUI_OpenGL AestraAudio AestraCore)
    target_include_directories(ShortcutTruthTest PRIVATE
        ${CMAKE_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/Source/Panels
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/Source/Settings
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
        ${CMAKE_SOURCE_DIR}/AestraUI/Helpers
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ShortcutTruthTest COMMAND ShortcutTruthTest)
    set_tests_properties(ShortcutTruthTest PROPERTIES
        LABELS "ui;timeline;transport;shortcuts;regression;contract:application")
endif()

# Ownership contract tests (contract:ownership). Registration and the
# WILL_FAIL/guards rules live in one file so rebases touch one place. Included
# before the required-UI-test check below, which verifies its UI targets exist.
include(${CMAKE_CURRENT_SOURCE_DIR}/Contract/ContractOwnershipTests.cmake)

# V8-G3b (FD-19): the absence of failures is not the presence of coverage.
# This list names every UI test that must be configured whenever
# AESTRA_ENABLE_UI is ON. Renaming or removing a UI test must update it.
# The file browser's library: browsing outside the library root, system places,
# Favorites and Collections as cross-folder listings, category folders without a
# hidden tag filter, and the library state file (round trip + legacy import).
# FileBrowser references the FBO render cache, hence AestraUI_OpenGL (see
# ClipContextMenuReachabilityTest); the paint pass goes through NullRenderer.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(FileBrowserLibraryTest AestraUI_Core AestraUI_Platform AestraUI_OpenGL)
    add_executable(FileBrowserLibraryTest
        AestraUI/FileBrowserLibraryTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/FileBrowser.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/FileBrowserInteraction.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/FileBrowserNavigation.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/FileBrowserChrome.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/FileBrowserTheme.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/FileBrowserLibrary.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/FileBrowserScan.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/FileBrowserTheme.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/BrowserLibrary.cpp
        ${CMAKE_SOURCE_DIR}/Source/Components/BrowserLibraryIndex.cpp
    )
    aestra_utf8_file_names(FileBrowserLibraryTest) # as the app
    target_link_libraries(FileBrowserLibraryTest PRIVATE
        AestraUI_Core AestraUI_Platform AestraUI_OpenGL AestraAudio AestraCore AestraPlat)
    target_include_directories(FileBrowserLibraryTest PRIVATE
        ${CMAKE_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Core
        ${CMAKE_SOURCE_DIR}/AestraUI/Base
        ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/IO
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_SOURCE_DIR}/AestraPlat/include
    )
    add_test(NAME FileBrowserLibraryTest COMMAND FileBrowserLibraryTest)
    set_tests_properties(FileBrowserLibraryTest PROPERTIES
        LABELS "ui;filebrowser;persistence;regression;contract:application")
endif()

# SPEC 3 §3.2: the renderer's text-centring contract (drawText takes the line box's top;
# calculateOpticalTextY centres the cap band on the requested centre).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(TextCentringTest AestraUI_Core)
    add_executable(TextCentringTest AestraUI/TextCentringTest.cpp)
    target_link_libraries(TextCentringTest PRIVATE AestraUI_Core)
    target_include_directories(TextCentringTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Common
    )
    add_test(NAME TextCentringTest COMMAND TextCentringTest)
    set_tests_properties(TextCentringTest PROPERTIES LABELS "ui;text;contract:application")
endif()

# SPEC 3 §4: the adaptive-FPS governor falls idle after input instead of latching active.
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(AdaptiveFPSIdleTest AestraUI_Core)
    add_executable(AdaptiveFPSIdleTest AestraUI/AdaptiveFPSIdleTest.cpp)
    target_link_libraries(AdaptiveFPSIdleTest PRIVATE AestraUI_Core)
    target_include_directories(AdaptiveFPSIdleTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraUI)
    add_test(NAME AdaptiveFPSIdleTest COMMAND AdaptiveFPSIdleTest)
    set_tests_properties(AdaptiveFPSIdleTest PROPERTIES LABELS "ui;perf;contract:application")
endif()

# Panel reachability (header-only, links nothing: builds in every configuration). Declared ABOVE the
# required-UI list below because that list's TARGET check runs inside the UI block — a target
# declared after it reads as "not configured" there (CodeRabbit, #1570).
add_executable(PanelReachTest AestraUI/PanelReachTest.cpp)
add_test(NAME PanelReachTest COMMAND PanelReachTest)
set_tests_properties(PanelReachTest PROPERTIES LABELS "ui;input;regression;contract:application")

if(AESTRA_ENABLE_UI)

# A segmented control's selection callback is the user's click; syncSelectedIndex() mirrors state without it, so
# a programmatic workspace switch no longer runs the tab's open-the-rack side effect.
aestra_require_ui_targets(SegmentedControlSyncTest AestraUI_Core)
add_executable(SegmentedControlSyncTest AestraUI/SegmentedControlSyncTest.cpp)
target_link_libraries(SegmentedControlSyncTest PRIVATE AestraUI_Core)
target_include_directories(SegmentedControlSyncTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraUI
    ${CMAKE_SOURCE_DIR}/AestraUI/Base
    ${CMAKE_SOURCE_DIR}/AestraUI/Core
)
add_test(NAME SegmentedControlSyncTest COMMAND SegmentedControlSyncTest)
set_tests_properties(SegmentedControlSyncTest PROPERTIES LABELS "ui;input;regression;contract:application")

    set(AESTRA_REQUIRED_UI_TESTS
        NUIDirtyRegionTest
        MixerSelectionModelTest
        TimelineSelectionModelTest
        UIMixerInspectorSyncNoEditTest
        NUIComponentInvalidationTest
        NUIThemeConsistencyTest
        NUIKitThemesTest
        NUIContextMenuInteractionTest
        ClipContextMenuReachabilityTest
        TrackRefreshStormTest
        TimelineMinimapCursorClaimTest
        ClipDragReleaseTest
        TimelineDropTargetTest
        ClipEdgeZonesTest
        TimelineFollowPreferenceTest
        TimelineGridSelectionTest
        MarkerRulerTest
        ShortcutTruthTest
        ModalDialogInteractionTest
        PianoRollInteractionTest
        PianoRollChordLabelsTest
        PianoRollToolbarDropdownTest
        PianoRollDuplicateTest
        PianoRollPanelPersistenceTest
        PianoRollStrokeInteractionTest
        PianoRollExternalEditCommitTest
        EditorCloseDeferredTest
        PanelWindowClickSwallowTest
        MixerViewModelAutomationPresenceTest
        QaInspectorRerouteUndoRegressionTest
        MixerViewModelMasterLoudnessTest
        MixerViewModelDynamicInsertsTest
        MasterInsertParityTest
        MixerDropdownKeyboardTest
        PluginPalettePanelTest
        BPMEditorPaintTest
        TransportClockFormatTest
        PanelResizeLayoutTest
        DropTargetZOrderTest
        DialogsStartHiddenTest
        MissingAssetsChangedTest
        ProjectBrowserModelTest
        ProjectBrowserDialogTextFitTest
        FilePickerDialogTest
        CursorHandoverTest
        FirstRunCardTest
        CrashReportCardTest
        ArsenalDropOrderTest
        ExportDialogWidgetsTest
        AutomationClipLayerTest
        PanelModeBehaviourTest
        UnitRowStepSelectionTest
        ClipGroupOpsTest
        UnitRowContextMenuTest
        UIMixerKnobDragReadoutTest
        UIMixerStripContentTest
        MixerGroupingTest
        UIMixerKitTest
        UIMixerNavigatorTest
        UIMixerInspectorColumnTest
        UIRoutingMapGraphTest
        ArsenalRackLayoutTest
        TimelineLandingTest
        PreviewWindowTest
        TextSpacingTest
        PianoRollLookTest
        ArsenalSceneStripTest
        ArsenalKeyTickContrastTest
        ArsenalStepLanesTest
        ArsenalSoundStripTest
        ArsenalSoundDrawerTest
        ArsenalSoundSetTest
        VersionsTimelineTest
        AuditionHubLayoutTest
        ArsenalKitTest
        UIMixerPanelGroupingTest
        PluginRackBindingLifecycleTest
        PluginEditorDispatchTest
        PluginPresetBarTest
        PluginEditUndoTest
        WindowPanelRaiseTest
        TakesHistoryPanelTest
        PluginBrowserSelectionTest
        InsertRackReplaceAndResetTest
        PluginPictureTest
        UIMixerInsertHitAreaTest
        InsertRackClipTest
        DividerLayeringTest
        UIInsertRoutePickerTest
        NUITextInputLayoutTest
        NUITextInputEditingTest
        NUIDropdownInteractionTest
        DropdownOverlayTest
        NUIComponentTooltipTest
        NUIHiddenChildDispatchTest
        NUIWidgetHiddenInputTest
        SettingsFormTest
        ContractPianoRollOneEntryPerGestureTest
        ContractPianoRollUndoStaysInPatternTest
        ContractPianoRollReachesGlobalUndoTest
        ContractPianoRollPasteTargetsEditingUnitTest
        FileBrowserLibraryTest
        PanelWindowKnobDragTest
        UIScenarioTest
        TextCentringTest
        AdaptiveFPSIdleTest
        UnitRowLookTest
        SelectionLookTest
        TrackPaletteVioletTest
        TitleBarClickAreaTest
        InkSurfaceStepTest
        ThemeChangeCacheTest
        SelectionTokenGuardTest
        TransportPillGeometryTest
        TransportWaitChipTest
        TimelineMinimapGhostTest
        SegmentedControlSyncTest
        PlayheadHeadClipTest
        PanelFrameTest
        WindowPanelFrameOnTopTest
        ArsenalKitOfferRefreshTest
        ArsenalSelectionClearTest
        HoverShapeGuardTest
        HoverFillShapeTest
        ClipEditorMathTest
        ClipEditorPanelTest
        PanelReachTest
        NotificationToastTest
        RendererNeverStartedTest
    )
    foreach(_t IN LISTS AESTRA_REQUIRED_UI_TESTS)
        if(NOT TARGET ${_t})
            message(FATAL_ERROR "Required UI test '${_t}' is not configured (V8-G3b)")
        endif()
    endforeach()
endif()

# No EXISTS guard: a missing committed test source must fail configure, not
# silently drop coverage (repo policy since #454/#463).
add_executable(MusicalTypingControllerTest
    AestraUI/MusicalTypingControllerTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/MusicalTypingController.cpp
)
target_include_directories(MusicalTypingControllerTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Core
    ${CMAKE_SOURCE_DIR}/AestraUI/Core
)
add_test(NAME MusicalTypingControllerTest COMMAND MusicalTypingControllerTest)
set_tests_properties(MusicalTypingControllerTest PROPERTIES LABELS "ui;midi;regression;contract:application")

# =============================================================================
# Per-domain test fragments
# =============================================================================
# Each of these had grown a single insertion point that every new test target in
# that area collided on. #614 split Commands for this reason; #635 generalised it
# to the other domains that were actively accumulating parallel work.
#
# Adding a test? Append it at the END of the fragment for its domain — they are
# append-only, so branches working in different areas never touch the same lines.
# Do NOT add a fragment per section for its own sake: a section that is not
# accumulating parallel work is better left where it is.
include(${CMAKE_CURRENT_LIST_DIR}/cmake/CommandsTests.cmake)  # undo/redo, Muse, host verbs
include(${CMAKE_CURRENT_LIST_DIR}/cmake/ProjectTests.cmake)   # clips, lanes, drag/drop, dirty state
include(${CMAKE_CURRENT_LIST_DIR}/cmake/PluginTests.cmake)    # EQ, dynamics, modulation, filters
include(${CMAKE_CURRENT_LIST_DIR}/cmake/ReverbTests.cmake)    # AestraVerb regressions, probes, labs
include(${CMAKE_CURRENT_LIST_DIR}/cmake/AdversarialTests.cmake) # QA campaign fuzzers and stress harnesses

# =============================================================================
# Headless Tests (Deterministic, no audio hardware required)
# =============================================================================
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Headless/CMakeLists.txt")
    add_subdirectory(Headless)
endif()

# Security regression tests
if(AESTRA_ENABLE_TESTS AND EXISTS ${CMAKE_SOURCE_DIR}/tests/security/CMakeLists.txt)
    add_subdirectory(${CMAKE_SOURCE_DIR}/tests/security security_tests)
endif()

message(STATUS "Tests configured - see Tests/ directory")

# =============================================================================
# Missing Test Registration (GitHub #250)
# =============================================================================

# Memory Benchmark (integration) — build-only, not registered with CTest.
# Intentionally excluded from CI test runs; run manually for profiling.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/MemoryBenchmark.cpp")
    add_executable(MemoryBenchmark Integration/MemoryBenchmark.cpp)
    target_link_libraries(MemoryBenchmark PRIVATE AestraAudioCore)
    target_include_directories(MemoryBenchmark PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
endif()

# Delay Line Test (Audio/)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Audio/DelayLineTest.cpp")
    add_executable(DelayLineTest Audio/DelayLineTest.cpp)
    target_link_libraries(DelayLineTest PRIVATE AestraAudioCore)
    target_include_directories(DelayLineTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME DelayLineTest COMMAND DelayLineTest)
    set_tests_properties(DelayLineTest PROPERTIES LABELS "audio;dsp;delay;contract:audio")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/DCBlockerTest.cpp")
    add_executable(DCBlockerTest AestraAudio/DCBlockerTest.cpp)
    target_include_directories(DCBlockerTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME DCBlockerTest COMMAND DCBlockerTest)
    set_tests_properties(DCBlockerTest PROPERTIES LABELS "audio;dsp;dc-removal;contract:audio")
endif()

# Shared CLAP note-conversion rules (#244) — SDK-free, header-only
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/ClapNoteConversionTest.cpp")
    add_executable(ClapNoteConversionTest AestraAudio/ClapNoteConversionTest.cpp)
    target_include_directories(ClapNoteConversionTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ClapNoteConversionTest COMMAND ClapNoteConversionTest)
    set_tests_properties(ClapNoteConversionTest PROPERTIES LABELS "audio;plugin;clap;contract:plugins")
endif()

# Transport pause preserves the authoritative playhead (#590)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/TransportPausePreservesPositionTest.cpp")
    add_executable(TransportPausePreservesPositionTest AestraAudio/TransportPausePreservesPositionTest.cpp)
    target_link_libraries(TransportPausePreservesPositionTest PRIVATE AestraAudio)
    target_include_directories(TransportPausePreservesPositionTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME TransportPausePreservesPositionTest COMMAND TransportPausePreservesPositionTest)
    set_tests_properties(TransportPausePreservesPositionTest PROPERTIES LABELS "audio;engine;transport;rt-safety;contract:audio")
endif()

# Transport stop resets to 0 authoritatively (T-8 single-stop playhead)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/TransportStopResetTest.cpp")
    add_executable(TransportStopResetTest AestraAudio/TransportStopResetTest.cpp)
    target_link_libraries(TransportStopResetTest PRIVATE AestraAudio)
    target_include_directories(TransportStopResetTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME TransportStopResetTest COMMAND TransportStopResetTest)
    set_tests_properties(TransportStopResetTest PROPERTIES LABELS "audio;engine;transport;rt-safety;contract:audio")
endif()

# Command-queue delivery contract (#913): state is best-effort drop-newest,
# edges (transport/count-in) deliver via bounded reliable push in FIFO order.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/AudioCommandQueueReliabilityTest.cpp")
    add_executable(AudioCommandQueueReliabilityTest AestraAudio/AudioCommandQueueReliabilityTest.cpp)
    target_link_libraries(AudioCommandQueueReliabilityTest PRIVATE AestraAudio)
    target_include_directories(AudioCommandQueueReliabilityTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME AudioCommandQueueReliabilityTest COMMAND AudioCommandQueueReliabilityTest)
    set_tests_properties(AudioCommandQueueReliabilityTest PROPERTIES LABELS "audio;engine;transport;rt-safety;contract:audio" TIMEOUT 120)
endif()

# Mixer-state resync contract (#913, state half): rejected state pushes mark
# channels dirty and the UI pump re-pushes latest values until accepted.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/MixerStateResyncTest.cpp")
    add_executable(MixerStateResyncTest AestraAudio/MixerStateResyncTest.cpp)
    target_link_libraries(MixerStateResyncTest PRIVATE AestraAudio)
    target_include_directories(MixerStateResyncTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME MixerStateResyncTest COMMAND MixerStateResyncTest)
    set_tests_properties(MixerStateResyncTest PROPERTIES LABELS "audio;engine;mixer;rt-safety;contract:audio" TIMEOUT 120)
endif()

# Arsenal pause/resume test (pattern-mode pause preserves the playhead)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/ArsenalPauseResumeTest.cpp")
    add_executable(ArsenalPauseResumeTest AestraAudio/ArsenalPauseResumeTest.cpp)
    target_link_libraries(ArsenalPauseResumeTest PRIVATE AestraAudio)
    target_include_directories(ArsenalPauseResumeTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Playback
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ArsenalPauseResumeTest COMMAND ArsenalPauseResumeTest)
    set_tests_properties(ArsenalPauseResumeTest PROPERTIES LABELS "audio;pattern;transport;regression;contract:audio")
endif()

# Pattern Transport Position Test (piano-roll playhead cue preservation)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/PatternTransportPositionTest.cpp")
    add_executable(PatternTransportPositionTest AestraAudio/PatternTransportPositionTest.cpp)
    target_link_libraries(PatternTransportPositionTest PRIVATE AestraAudio)
    target_include_directories(PatternTransportPositionTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME PatternTransportPositionTest COMMAND PatternTransportPositionTest)
    set_tests_properties(PatternTransportPositionTest PROPERTIES LABELS "audio;engine;transport;pattern;contract:audio")
endif()

# SPEC 3 §5.2: a piano-roll ruler zone loops only its range of the pattern.
add_executable(PianoRollLoopZoneTest AestraAudio/PianoRollLoopZoneTest.cpp)
target_link_libraries(PianoRollLoopZoneTest PRIVATE AestraAudio)
target_include_directories(PianoRollLoopZoneTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME PianoRollLoopZoneTest COMMAND PianoRollLoopZoneTest)
set_tests_properties(PianoRollLoopZoneTest PROPERTIES LABELS "audio;pattern;playback;regression;contract:audio")

# AudioEngine Diagnostics Test
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/AudioEngineDiagnosticsTest.cpp")
    add_executable(AudioEngineDiagnosticsTest AestraAudio/AudioEngineDiagnosticsTest.cpp)
    target_link_libraries(AudioEngineDiagnosticsTest PRIVATE AestraAudio)
    target_include_directories(AudioEngineDiagnosticsTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME AudioEngineDiagnosticsTest COMMAND AudioEngineDiagnosticsTest)
    set_tests_properties(AudioEngineDiagnosticsTest PROPERTIES LABELS "audio;engine;diagnostics;contract:realtime")
endif()

# True Peak Meter Test
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/TruePeakMeterTest.cpp")
    add_executable(TruePeakMeterTest AestraAudio/TruePeakMeterTest.cpp)
    target_link_libraries(TruePeakMeterTest PRIVATE AestraAudio)
    target_include_directories(TruePeakMeterTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME TruePeakMeterTest COMMAND TruePeakMeterTest)
    set_tests_properties(TruePeakMeterTest PROPERTIES LABELS "audio;dsp;metering;contract:audio")
endif()

# Live momentary and short-term loudness for the master meter (V81-M2)
add_executable(LoudnessWindowTest AestraAudio/LoudnessWindowTest.cpp)
target_link_libraries(LoudnessWindowTest PRIVATE AestraAudio)
target_include_directories(LoudnessWindowTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME LoudnessWindowTest COMMAND LoudnessWindowTest)
set_tests_properties(LoudnessWindowTest PROPERTIES LABELS "audio;dsp;metering;contract:audio")

add_executable(MasterLoudnessSnapshotTest AestraAudio/MasterLoudnessSnapshotTest.cpp)
target_link_libraries(MasterLoudnessSnapshotTest PRIVATE AestraAudio)
target_include_directories(MasterLoudnessSnapshotTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Tests/AestraAudio
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME MasterLoudnessSnapshotTest COMMAND MasterLoudnessSnapshotTest)
set_tests_properties(MasterLoudnessSnapshotTest PROPERTIES LABELS "audio;metering;contract:audio" TIMEOUT 120)

# Piano Roll Edge Case Stress Test
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/PianoRollEdgeCaseStressTest.cpp")
    add_executable(PianoRollEdgeCaseStressTest AestraAudio/PianoRollEdgeCaseStressTest.cpp)
    target_link_libraries(PianoRollEdgeCaseStressTest PRIVATE AestraAudioCore)
    target_include_directories(PianoRollEdgeCaseStressTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME PianoRollEdgeCaseStressTest COMMAND PianoRollEdgeCaseStressTest)
    set_tests_properties(PianoRollEdgeCaseStressTest PROPERTIES LABELS "audio;pianoroll;stress;contract:application")
endif()

# Plugin Host Stress Test
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/PluginHostStressTest.cpp")
    add_executable(PluginHostStressTest AestraAudio/PluginHostStressTest.cpp)
    target_link_libraries(PluginHostStressTest PRIVATE AestraAudio)
    target_include_directories(PluginHostStressTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME PluginHostStressTest COMMAND PluginHostStressTest)
    set_tests_properties(PluginHostStressTest PROPERTIES LABELS "audio;plugin;stress;contract:plugins")
endif()

# Transport Stress Test
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/TransportStressTest.cpp")
    add_executable(TransportStressTest AestraAudio/TransportStressTest.cpp)
    target_link_libraries(TransportStressTest PRIVATE AestraAudio)
    target_include_directories(TransportStressTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME TransportStressTest COMMAND TransportStressTest)
    set_tests_properties(TransportStressTest PROPERTIES LABELS "audio;transport;stress;contract:application")
endif()

# Pathological Chaos Stress Test
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/PathologicalChaosStressTest.cpp")
    add_executable(PathologicalChaosStressTest AestraAudio/PathologicalChaosStressTest.cpp)
    target_link_libraries(PathologicalChaosStressTest PRIVATE AestraAudio)
    target_include_directories(PathologicalChaosStressTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME PathologicalChaosStressTest COMMAND PathologicalChaosStressTest)
    set_tests_properties(PathologicalChaosStressTest PROPERTIES LABELS "audio;stress;chaos")
endif()

# Mixer Channel Stress Test
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/MixerChannelStressTest.cpp")
    add_executable(MixerChannelStressTest AestraAudio/MixerChannelStressTest.cpp)
    target_link_libraries(MixerChannelStressTest PRIVATE AestraAudio)
    target_include_directories(MixerChannelStressTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME MixerChannelStressTest COMMAND MixerChannelStressTest)
    set_tests_properties(MixerChannelStressTest PROPERTIES LABELS "audio;mixer;stress;contract:audio")
endif()

# Track Manager Stress Test
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/TrackManagerStressTest.cpp")
    add_executable(TrackManagerStressTest AestraAudio/TrackManagerStressTest.cpp)
    target_link_libraries(TrackManagerStressTest PRIVATE AestraAudio)
    target_include_directories(TrackManagerStressTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME TrackManagerStressTest COMMAND TrackManagerStressTest)
    set_tests_properties(TrackManagerStressTest PROPERTIES LABELS "audio;trackmanager;stress;contract:application")
endif()

# File Browser Stress Test
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/FileBrowserStressTest.cpp")
    add_executable(FileBrowserStressTest AestraAudio/FileBrowserStressTest.cpp)
    target_link_libraries(FileBrowserStressTest PRIVATE AestraAudioCore)
    target_include_directories(FileBrowserStressTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME FileBrowserStressTest COMMAND FileBrowserStressTest)
    set_tests_properties(FileBrowserStressTest PROPERTIES LABELS "audio;filebrowser;stress;contract:application")
endif()

# Realtime Scheduling Test (Linux-only: uses sched_getscheduler, RLIMIT_RTPRIO, /proc/self/status)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/RealtimeSchedulingTest.cpp")
    add_executable(RealtimeSchedulingTest AestraAudio/RealtimeSchedulingTest.cpp)
    target_link_libraries(RealtimeSchedulingTest PRIVATE AestraAudioCore)
    target_include_directories(RealtimeSchedulingTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_test(NAME RealtimeSchedulingTest COMMAND RealtimeSchedulingTest)
        set_tests_properties(RealtimeSchedulingTest PROPERTIES LABELS "audio;realtime;scheduling;contract:realtime")
    endif()
endif()

# Latency Compensation Test
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/LatencyCompensationTest.cpp")
    add_executable(LatencyCompensationTest AestraAudio/LatencyCompensationTest.cpp)
    target_link_libraries(LatencyCompensationTest PRIVATE AestraAudio)
    target_include_directories(LatencyCompensationTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME LatencyCompensationTest COMMAND LatencyCompensationTest)
    set_tests_properties(LatencyCompensationTest PROPERTIES LABELS "audio;latency;pdc;contract:plugins")
endif()

# One parser for audio_settings.conf (#649). parse/serialize are stream-based
# and platform-free by design, so the decision that was leaving the user's
# buffer size unapplied is reachable without linking the app or a UI.
add_executable(AudioSettingsStoreTest AestraUI/AudioSettingsStoreTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/AudioSettingsStore.cpp)
target_link_libraries(AudioSettingsStoreTest PRIVATE AestraPlat AestraCore)
target_include_directories(AudioSettingsStoreTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/Core
    ${CMAKE_SOURCE_DIR}/AestraPlat/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
# #1618: the startup rate check below reads AestraAudioController.cpp, which has no harness of its own.
target_compile_definitions(AudioSettingsStoreTest PRIVATE AESTRA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_test(NAME AudioSettingsStoreTest COMMAND AudioSettingsStoreTest)
set_tests_properties(AudioSettingsStoreTest PROPERTIES LABELS "audio;settings;regression;contract:core")

# Sliding-indicator first-sync semantics (segmented control, #653 follow-up).
# Header-only and widget-free by design so the animation contract is reachable
# without linking AestraUI, which AESTRA_CI=ON disables.
add_executable(SlidingIndicatorTest AestraUI/SlidingIndicatorTest.cpp)
target_include_directories(SlidingIndicatorTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraUI/Base
)
add_test(NAME SlidingIndicatorTest COMMAND SlidingIndicatorTest)
set_tests_properties(SlidingIndicatorTest PROPERTIES LABELS "ui;regression;contract:application")

# AestraJSON must round-trip doubles independently of LC_NUMERIC. AestraJSON.h
# is header-only, so this needs no library — but it backs ProjectSerializer,
# so a regression here corrupts .aes files rather than merely a UI setting.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraCore/JSONLocaleIndependenceTest.cpp")
    add_executable(JSONLocaleIndependenceTest AestraCore/JSONLocaleIndependenceTest.cpp)
    target_include_directories(JSONLocaleIndependenceTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME JSONLocaleIndependenceTest COMMAND JSONLocaleIndependenceTest)
    set_tests_properties(JSONLocaleIndependenceTest PROPERTIES LABELS "core;json;locale;regression;contract:core")
    message(STATUS "JSONLocaleIndependenceTest added - JSON decimal separator locale independence")
endif()

# A malformed array ends the parse instead of appending empty values until memory runs out (2026-10-30: one quote in
# a Muse verb description took MuseVerifyRenderTest to 12 GB). The TIMEOUT is part of the test: the old code hangs.
add_executable(JSONMalformedArrayTest AestraCore/JSONMalformedArrayTest.cpp)
target_include_directories(JSONMalformedArrayTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraCore/include)
add_test(NAME JSONMalformedArrayTest COMMAND JSONMalformedArrayTest)
set_tests_properties(JSONMalformedArrayTest PROPERTIES TIMEOUT 20 LABELS "core;json;regression;contract:core")

add_executable(JSONStrictParsingTest AestraCore/JSONStrictParsingTest.cpp)
target_include_directories(JSONStrictParsingTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraCore/include)
add_test(NAME JSONStrictParsingTest COMMAND JSONStrictParsingTest)
set_tests_properties(JSONStrictParsingTest PROPERTIES LABELS "core;json;regression;contract:core")

# #889: one log file per run in the per-user state folder, falling back to the working directory only when it
# cannot be created; old runs pruned (header-only rule in Source/App/RunLog.h).
add_executable(RunLogLocationTest AestraCore/RunLogLocationTest.cpp)
target_include_directories(RunLogLocationTest PRIVATE ${CMAKE_SOURCE_DIR}/Source)
add_test(NAME RunLogLocationTest COMMAND RunLogLocationTest)
set_tests_properties(RunLogLocationTest PROPERTIES LABELS "core;logging;regression;contract:application")
# #1268: AsyncLogger takes log() from every thread; 8 producers x 800 lines must all arrive once and intact.
add_executable(AsyncLoggerMultiProducerTest AestraCore/AsyncLoggerMultiProducerTest.cpp)
target_include_directories(AsyncLoggerMultiProducerTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraCore/include)
target_link_libraries(AsyncLoggerMultiProducerTest PRIVATE Threads::Threads)
add_test(NAME AsyncLoggerMultiProducerTest COMMAND AsyncLoggerMultiProducerTest)
set_tests_properties(AsyncLoggerMultiProducerTest PROPERTIES TIMEOUT 120 LABELS "core;logging;threading;regression;contract:core")

# JSON::asArray() const / asObject() const return real data (they returned an
# always-empty static from #179 on, silently hiding every const read).
add_executable(JSONConstAccessTest AestraCore/JSONConstAccessTest.cpp)
target_include_directories(JSONConstAccessTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraCore/include)
add_test(NAME JSONConstAccessTest COMMAND JSONConstAccessTest)
set_tests_properties(JSONConstAccessTest PROPERTIES LABELS "core;json;regression;contract:core")

# An instanceId identifies a scheduler SLOT, not an occurrence. Re-arming a slot used to
# append another live copy, and nothing ever erased entries (flush() only rewinds), so the
# Arsenal preview slot accumulated dozens of overlapping instances and survived into
# timeline playback. Guards replacement-on-reuse, the flush/clear distinction, and clearing.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/PatternInstanceSlotReuseTest.cpp")
    add_executable(PatternInstanceSlotReuseTest AestraAudio/PatternInstanceSlotReuseTest.cpp)
    target_link_libraries(PatternInstanceSlotReuseTest PRIVATE AestraAudio)
    target_include_directories(PatternInstanceSlotReuseTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Playback
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME PatternInstanceSlotReuseTest COMMAND PatternInstanceSlotReuseTest)
    set_tests_properties(PatternInstanceSlotReuseTest PROPERTIES LABELS "audio;pattern;scheduler;regression;contract:audio")
    message(STATUS "PatternInstanceSlotReuseTest added - pattern scheduler slot reuse + clearing")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/PatternSplitRegionPruneTest.cpp")
    add_executable(PatternSplitRegionPruneTest AestraAudio/PatternSplitRegionPruneTest.cpp)
    target_link_libraries(PatternSplitRegionPruneTest PRIVATE AestraAudio)
    target_include_directories(PatternSplitRegionPruneTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Playback
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME PatternSplitRegionPruneTest COMMAND PatternSplitRegionPruneTest)
    set_tests_properties(PatternSplitRegionPruneTest PROPERTIES LABELS "audio;pattern;regression;contract:audio")
endif()

# T-4/T-5 (v0.7.1 trust sprint): the pattern scheduler set is a play-time
# snapshot — rescheduling must pick up splits, deletes, and lane mute/solo.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/TimelinePatternRescheduleTest.cpp")
    add_executable(TimelinePatternRescheduleTest AestraAudio/TimelinePatternRescheduleTest.cpp)
    target_link_libraries(TimelinePatternRescheduleTest PRIVATE AestraAudio)
    target_include_directories(TimelinePatternRescheduleTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Playback
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME TimelinePatternRescheduleTest COMMAND TimelinePatternRescheduleTest)
    set_tests_properties(TimelinePatternRescheduleTest PROPERTIES LABELS "audio;pattern;regression;contract:audio")
endif()

# Moving/deleting a timeline clip while playing must not cut or re-fire any other
# clip's sounding notes, and must release the moved/deleted clip's own voice.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/TimelineClipMoveKeepsNotesTest.cpp")
    add_executable(TimelineClipMoveKeepsNotesTest AestraAudio/TimelineClipMoveKeepsNotesTest.cpp)
    target_link_libraries(TimelineClipMoveKeepsNotesTest PRIVATE AestraAudio)
    target_include_directories(TimelineClipMoveKeepsNotesTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Playback
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME TimelineClipMoveKeepsNotesTest COMMAND TimelineClipMoveKeepsNotesTest)
    set_tests_properties(TimelineClipMoveKeepsNotesTest PROPERTIES LABELS "audio;pattern;playback;regression;contract:audio")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/PitchedSamplerNoteLengthTest.cpp")
    add_executable(PitchedSamplerNoteLengthTest AestraAudio/PitchedSamplerNoteLengthTest.cpp)
    target_link_libraries(PitchedSamplerNoteLengthTest PRIVATE AestraAudio)
    target_include_directories(PitchedSamplerNoteLengthTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Playback
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME PitchedSamplerNoteLengthTest COMMAND PitchedSamplerNoteLengthTest)
    set_tests_properties(PitchedSamplerNoteLengthTest PROPERTIES LABELS "audio;pattern;playback;regression;contract:audio")
endif()

# T-6 (v0.7.1 trust sprint): record-path latency compensation + engine-frame
# capture placement.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/RecordingLatencyCompensationTest.cpp")
    add_executable(RecordingLatencyCompensationTest AestraAudio/RecordingLatencyCompensationTest.cpp)
    target_link_libraries(RecordingLatencyCompensationTest PRIVATE AestraAudio)
    target_include_directories(RecordingLatencyCompensationTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Playback
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME RecordingLatencyCompensationTest COMMAND RecordingLatencyCompensationTest)
    set_tests_properties(RecordingLatencyCompensationTest PROPERTIES LABELS "audio;recording;regression;contract:audio")
endif()

# V8-X2b Step 0: the renderer transform stack composes as one affine map, and
# geometry and clipping consume that same map.
#
# Deliberately links nothing. NUITransformStack.h is dependency-free, so this
# test builds in every configuration — including AESTRA_CI=ON, where
# AESTRA_ENABLE_UI=OFF means AestraUI_Core does not exist and every test guarded
# on that target is skipped with a status message (FD-19's silent-skip pattern).
# A transform test written against the renderer could not fail this build.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraUI/NUITransformCompositionTest.cpp")
    add_executable(NUITransformCompositionTest AestraUI/NUITransformCompositionTest.cpp)
    add_test(NAME NUITransformCompositionTest COMMAND NUITransformCompositionTest)
    set_tests_properties(NUITransformCompositionTest PROPERTIES LABELS "ui;rendering;regression;contract:application")
endif()

# V8-X2b Core: coordinate-space typing and the layout trace X2b·4 requires.
#
# Deliberately links nothing. NUILayoutSpace.h and NUILayoutNode.h are
# header-only, so this test builds in every configuration, including
# AESTRA_CI=ON — see the NUITransformCompositionTest comment above for why
# that matters (FD-19's silent-skip pattern).
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraUI/NUILayoutCoreTest.cpp")
    add_executable(NUILayoutCoreTest AestraUI/NUILayoutCoreTest.cpp)
    add_test(NAME NUILayoutCoreTest COMMAND NUILayoutCoreTest)
    set_tests_properties(NUILayoutCoreTest PROPERTIES LABELS "ui;layout;regression;contract:application")
endif()

# V8-X2b, first panel migration: WindowPanel::layoutContent()'s title-bar
# arithmetic, extracted as reusable algorithms and proven byte-identical to
# what they replace.
#
# Deliberately links nothing. NUILayoutAlgorithms.h is header-only, so this
# test builds in every configuration — see the NUILayoutCoreTest comment
# above for why that matters (FD-19's silent-skip pattern).
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraUI/NUILayoutAlgorithmsTest.cpp")
    add_executable(NUILayoutAlgorithmsTest AestraUI/NUILayoutAlgorithmsTest.cpp)
    add_test(NAME NUILayoutAlgorithmsTest COMMAND NUILayoutAlgorithmsTest)
    set_tests_properties(NUILayoutAlgorithmsTest PROPERTIES LABELS "ui;layout;regression;contract:application")
endif()

# V8-C14 step 1 (FD-23): the UISurfaceStore schema's own file-format contract
# in isolation -- round-trip fidelity, corruption/absence safety,
# forward-compat with an unrecognized future schemaVersion, editor.*-only
# pruning, and that the store never mutates the maximize preference on its
# own. Since step 3 it also pins the store's single owner, UISurfaceStoreFile
# (never writes on construction, saves changes, skips unchanged values).
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/UISurfaceStoreTest.cpp")
    add_executable(UISurfaceStoreTest
        Integration/UISurfaceStoreTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/UISurfaceStore.cpp
    )
    target_link_libraries(UISurfaceStoreTest PRIVATE AestraPlat)
    target_include_directories(UISurfaceStoreTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_SOURCE_DIR}/AestraPlat/include
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/Tests
    )
    add_test(NAME UISurfaceStoreTest COMMAND UISurfaceStoreTest)
    set_tests_properties(UISurfaceStoreTest PROPERTIES LABELS "serialization;preferences;regression;contract:durability")
endif()

# V8-C14 step 2 (FD-23): the layout half of the resolution contract — resolve and
# capture never feed each other, so region churn cannot rewrite a preference.
#
# Deliberately links nothing. NUIAnchoredPlacement.h is header-only, so this test
# builds in every configuration, including AESTRA_CI=ON (FD-19's silent-skip
# pattern — see the NUITransformCompositionTest comment above).
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraUI/NUIAnchoredPlacementTest.cpp")
    add_executable(NUIAnchoredPlacementTest AestraUI/NUIAnchoredPlacementTest.cpp)
    add_test(NAME NUIAnchoredPlacementTest COMMAND NUIAnchoredPlacementTest)
    set_tests_properties(NUIAnchoredPlacementTest PROPERTIES LABELS "ui;layout;regression;contract:application")
endif()

# V8-C14 step 5b (FD-23): plugin editors store their anchor only — intrinsic
# size selection, stored-anchor-or-centred preference assembly, the resolve
# round-trip, and the placement-preserving localToWindow conversion.
#
# Deliberately links nothing. EditorSurfacePlacement.h is header-only, so this
# test builds in every configuration, including AESTRA_CI=ON.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraUI/EditorSurfacePlacementTest.cpp")
    add_executable(EditorSurfacePlacementTest AestraUI/EditorSurfacePlacementTest.cpp)
    add_test(NAME EditorSurfacePlacementTest COMMAND EditorSurfacePlacementTest)
    set_tests_properties(EditorSurfacePlacementTest PROPERTIES LABELS "ui;layout;regression;contract:application")
endif()

# Mixer plugin finder scroll math: clamp, wheel convention, ensure-visible for
# keyboard selection, hit-testing that honours the offset. Links nothing:
# DropdownScroll.h is header-only, so this builds in every configuration.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraUI/DropdownScrollTest.cpp")
    add_executable(DropdownScrollTest AestraUI/DropdownScrollTest.cpp)
    add_test(NAME DropdownScrollTest COMMAND DropdownScrollTest)
    set_tests_properties(DropdownScrollTest PROPERTIES LABELS "ui;input;regression;contract:application")
endif()

# Where a popup hangs from the control that opened it (the mixer's plugin finder). Header-only, links nothing.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraUI/PopupPlacementTest.cpp")
    add_executable(PopupPlacementTest AestraUI/PopupPlacementTest.cpp)
    add_test(NAME PopupPlacementTest COMMAND PopupPlacementTest)
    set_tests_properties(PopupPlacementTest PROPERTIES LABELS "ui;input;regression;contract:application")
endif()

add_executable(PanelMotionTest AestraUI/PanelMotionTest.cpp)
add_test(NAME PanelMotionTest COMMAND PanelMotionTest)
set_tests_properties(PanelMotionTest PROPERTIES LABELS "ui;motion;regression;contract:application")

# Shortening a label to a width with "...": fits, keeps the most it can, never splits a UTF-8 character.
# Header-only, links nothing.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraUI/TextFitTest.cpp")
    add_executable(TextFitTest AestraUI/TextFitTest.cpp)
    add_test(NAME TextFitTest COMMAND TextFitTest)
    set_tests_properties(TextFitTest PROPERTIES LABELS "ui;regression;contract:application")
endif()

# X input focus: when a left press on Aestra's own window takes focus back from an embedded plugin editor.
# Header-only policy, links nothing.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraUI/InputFocusPolicyTest.cpp")
    add_executable(InputFocusPolicyTest AestraUI/InputFocusPolicyTest.cpp)
    add_test(NAME InputFocusPolicyTest COMMAND InputFocusPolicyTest)
    set_tests_properties(InputFocusPolicyTest PROPERTIES LABELS "ui;regression;contract:application")
endif()

# Which SDL video driver Aestra picks on Linux (X11 on a Wayland session so plugin editors embed). The decision is
# a header-only pure function, so this links nothing and builds in every configuration.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraPlat/LinuxVideoDriverTest.cpp")
    add_executable(LinuxVideoDriverTest AestraPlat/LinuxVideoDriverTest.cpp)
    add_test(NAME LinuxVideoDriverTest COMMAND LinuxVideoDriverTest)
    set_tests_properties(LinuxVideoDriverTest PROPERTIES LABELS "platform;regression;contract:application")
endif()

# When Aestra asks the window system to maximise (each request costs ~1 s on X11). Header-only pure decisions.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraPlat/WindowMaximizePolicyTest.cpp")
    add_executable(WindowMaximizePolicyTest AestraPlat/WindowMaximizePolicyTest.cpp)
    add_test(NAME WindowMaximizePolicyTest COMMAND WindowMaximizePolicyTest)
    set_tests_properties(WindowMaximizePolicyTest PROPERTIES LABELS "platform;regression;contract:application")
endif()

# The window opens where all of it can be seen. Header-only, links nothing.
add_executable(WindowPlacementTest AestraPlat/WindowPlacementTest.cpp)
add_test(NAME WindowPlacementTest COMMAND WindowPlacementTest)
set_tests_properties(WindowPlacementTest PROPERTIES LABELS "platform;regression;contract:application")

# `EDITOR OPEN <titleHex> [parentXid]`: the optional transient-parent argument's parse and format. Header-only,
# links nothing.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/AestraAudio/HelperEditorProtocolTest.cpp")
    add_executable(HelperEditorProtocolTest AestraAudio/HelperEditorProtocolTest.cpp)
    add_test(NAME HelperEditorProtocolTest COMMAND HelperEditorProtocolTest)
    set_tests_properties(HelperEditorProtocolTest PROPERTIES LABELS "audio;plugin;regression;contract:application")
endif()

# V8-C14 step 2 (FD-23): the store half of the resolution contract, driven through
# UISurfaceGeometry — maximize restores the pre-maximize rect, dragging a maximized
# surface restores it, absent entries resolve from defaults without writing.
#
# Links nothing: UISurfaceResolution.h, UISurfaceStore.h's types and AestraJSON.h
# are all header-only, so this also builds under AESTRA_CI=ON.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/UISurfaceResolutionTest.cpp")
    add_executable(UISurfaceResolutionTest Integration/UISurfaceResolutionTest.cpp)
    target_include_directories(UISurfaceResolutionTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_SOURCE_DIR}/Source/Core
    )
    add_test(NAME UISurfaceResolutionTest COMMAND UISurfaceResolutionTest)
    set_tests_properties(UISurfaceResolutionTest PROPERTIES LABELS "preferences;layout;regression;contract:durability")
endif()

# V8-C14 step 3 (FD-23): the one-time, one-way import of the mixer inspector
# preference from the pre-store mixer_settings.json. FD-23 forbids two long-lived
# paths to one preference, so this pins: imported once, never read again once the
# store holds a value, the legacy file never written, nothing invented.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/LegacyMixerSettingsImportTest.cpp")
    add_executable(LegacyMixerSettingsImportTest
        Integration/LegacyMixerSettingsImportTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/UISurfaceStore.cpp
    )
    target_link_libraries(LegacyMixerSettingsImportTest PRIVATE AestraPlat)
    target_include_directories(LegacyMixerSettingsImportTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_SOURCE_DIR}/AestraPlat/include
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/Tests
    )
    add_test(NAME LegacyMixerSettingsImportTest COMMAND LegacyMixerSettingsImportTest)
    set_tests_properties(LegacyMixerSettingsImportTest PROPERTIES LABELS "serialization;preferences;regression;contract:durability")
endif()

# V8-C14 step 5c (FD-23): docked rail widths in the surface store — stored
# width applies wholesale, absent entries defer to the computed default, and
# the legacy ui_state.json width imports exactly once.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/DockedRailWidthsTest.cpp")
    add_executable(DockedRailWidthsTest
        Integration/DockedRailWidthsTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/UISurfaceStore.cpp
    )
    target_link_libraries(DockedRailWidthsTest PRIVATE AestraPlat)
    target_include_directories(DockedRailWidthsTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_SOURCE_DIR}/AestraPlat/include
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/Tests
    )
    add_test(NAME DockedRailWidthsTest COMMAND DockedRailWidthsTest)
    set_tests_properties(DockedRailWidthsTest PROPERTIES
        LABELS "serialization;preferences;regression;contract:durability")
endif()

# V8-C14 step 5d: the export dialog's `dialog.export` record — stored-wins per
# field, out-of-range index refusal, directory-only capture, restart roundtrip.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/ExportDialogPreferencesTest.cpp")
    add_executable(ExportDialogPreferencesTest
        Integration/ExportDialogPreferencesTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/UISurfaceStore.cpp
    )
    target_link_libraries(ExportDialogPreferencesTest PRIVATE AestraPlat)
    target_include_directories(ExportDialogPreferencesTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_SOURCE_DIR}/AestraPlat/include
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/Tests
    )
    add_test(NAME ExportDialogPreferencesTest COMMAND ExportDialogPreferencesTest)
    set_tests_properties(ExportDialogPreferencesTest PROPERTIES
        LABELS "serialization;preferences;regression;contract:durability")
endif()

# Corrupt preference JSON is rejected as a whole, and integer fields are checked
# for representability before conversion (issues #1488 and #1489).
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Integration/PreferencesLoadTest.cpp")
    add_executable(PreferencesLoadTest
        Integration/PreferencesLoadTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/Preferences.cpp
    )
    target_link_libraries(PreferencesLoadTest PRIVATE AestraPlat)
    target_include_directories(PreferencesLoadTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Core
        ${CMAKE_SOURCE_DIR}/AestraPlat/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_SOURCE_DIR}/Tests
    )
    add_test(NAME PreferencesLoadTest COMMAND PreferencesLoadTest)
    set_tests_properties(PreferencesLoadTest PROPERTIES LABELS "serialization;preferences;regression;contract:durability")
endif()

# P5: the floating-panel registry guard. Deliberately NOT behind
# aestra_require_ui_targets — it includes only FloatingPanelDescriptors.h,
# which has no UI dependency, because AESTRA_HEADLESS_ONLY builds skip the UI
# targets and a registry guard that only runs in a lane most of CI skips would
# be a guard that mostly does not run. Adding a ViewType with no registry row
# must fail here, in the headless lane.
add_executable(PanelDescriptorRegistryTest
    AestraUI/PanelDescriptorRegistryTest.cpp
)
target_include_directories(PanelDescriptorRegistryTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraCore/include
    ${CMAKE_SOURCE_DIR}/Source
    ${CMAKE_SOURCE_DIR}/Source/Core
)
add_test(NAME PanelDescriptorRegistryTest COMMAND PanelDescriptorRegistryTest)
set_tests_properties(PanelDescriptorRegistryTest PROPERTIES
    LABELS "ui;panels;contract:application;regression"
    TIMEOUT 120)
# P4: the editor dispatch registry. NOT behind aestra_require_ui_targets — this
# test checks the registry's ids and factories, which needs no window, no
# platform bridge and no live plugin instance. Gating it behind the UI target set
# would mean a dispatch table is only guarded in the one lane CI runs least.
# The registry's ids and lookups are header-inline, so this links no .cpp at all.
# Linking PluginEditorRegistry.cpp would pull in all eleven editor constructors
# and the NUI widget stack, for a test that only inspects a list of strings.
add_executable(PluginEditorRegistryTest
    AestraUI/PluginEditorRegistryTest.cpp
)
# AestraUI_Core's own public include directories, reproduced rather than linked:
# linking it would drag thorvg and the whole widget stack into a test that only
# needs to resolve headers. Reproducing the list is the lesser evil and is
# checked against AestraUI_Core's own list in this comment rather than trusted.
target_include_directories(PluginEditorRegistryTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraCore/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraUI
    ${CMAKE_SOURCE_DIR}/AestraUI/Core
    ${CMAKE_SOURCE_DIR}/AestraUI/Base
    ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
    ${CMAKE_SOURCE_DIR}/AestraUI/Graphics
    ${CMAKE_SOURCE_DIR}/AestraUI/Common
    ${CMAKE_SOURCE_DIR}/Source
)
add_test(NAME PluginEditorRegistryTest COMMAND PluginEditorRegistryTest)
set_tests_properties(PluginEditorRegistryTest PROPERTIES
    LABELS "ui;plugins;contract:application;regression"
    TIMEOUT 120)


# XDG portal file chooser: filter translation and file:// URI decoding. The
# D-Bus round trip needs a desktop session, so only the pure halves run here.
# Compiled standalone (not via AestraPlat) so it runs even where SDL2, and so
# the Linux platform layer, is absent.
if(UNIX AND NOT APPLE)
    add_executable(XdgPortalFileChooserTest
        AestraPlat/XdgPortalFileChooserTest.cpp
        ${CMAKE_SOURCE_DIR}/AestraPlat/src/Linux/XdgPortalFileChooser.cpp
    )
    target_link_libraries(XdgPortalFileChooserTest PRIVATE ${CMAKE_DL_LIBS})
    add_test(NAME XdgPortalFileChooserTest COMMAND XdgPortalFileChooserTest)
    set_tests_properties(XdgPortalFileChooserTest PROPERTIES LABELS "platform;dialog;regression;contract:application")
endif()

# AestraFileDialog.h: pickers run off the UI thread and nothing ever waits for
# them — not start(), not polling, not destroying the owner — and the worker
# survives Platform::shutdown(). SDL runs with the dummy video driver.
add_executable(AsyncFileDialogTest AestraPlat/AsyncFileDialogTest.cpp)
target_link_libraries(AsyncFileDialogTest PRIVATE AestraPlat)
target_include_directories(AsyncFileDialogTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraPlat/include)
add_test(NAME AsyncFileDialogTest COMMAND AsyncFileDialogTest)
set_tests_properties(AsyncFileDialogTest PROPERTIES LABELS "platform;dialog;threading;regression;contract:application" TIMEOUT 30
    SKIP_RETURN_CODE 77)

# Standard MIDI File reader/writer: pure data, compiled straight from source (no engine link).
add_executable(StandardMidiFileTest AestraAudio/StandardMidiFileTest.cpp
    ${CMAKE_SOURCE_DIR}/AestraAudio/src/Midi/StandardMidiFile.cpp)
target_include_directories(StandardMidiFileTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraAudio/include)
add_test(NAME StandardMidiFileTest COMMAND StandardMidiFileTest)
set_tests_properties(StandardMidiFileTest PROPERTIES LABELS "unit;midi;io;contract:audio")

# MIDI file <-> pattern bridge and the one-step import command (header-only plus the SMF reader).
add_executable(MidiPatternBridgeTest AestraAudio/MidiPatternBridgeTest.cpp
    ${CMAKE_SOURCE_DIR}/AestraAudio/src/Midi/StandardMidiFile.cpp
    ${CMAKE_SOURCE_DIR}/AestraAudio/src/Commands/CommandHistory.cpp
    ${CMAKE_SOURCE_DIR}/AestraAudio/src/Commands/CommandTransaction.cpp)
target_include_directories(MidiPatternBridgeTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraAudio/include ${CMAKE_SOURCE_DIR}/AestraCore/include)
add_test(NAME MidiPatternBridgeTest COMMAND MidiPatternBridgeTest)
set_tests_properties(MidiPatternBridgeTest PROPERTIES LABELS "unit;midi;pattern;command;contract:audio")

# Who may own the cursor: panel edges yield to an open modal AND an open popup (File menu over a panel's edge).
# Pure header, no UI libraries.
add_executable(CursorOwnershipTest AestraUI/CursorOwnershipTest.cpp)
target_include_directories(CursorOwnershipTest PRIVATE ${CMAKE_SOURCE_DIR}/Source/Core)
add_test(NAME CursorOwnershipTest COMMAND CursorOwnershipTest)
set_tests_properties(CursorOwnershipTest PROPERTIES LABELS "unit;cursor;contract:core")

# One preview owner at a time: browser preview, clip editor, Audition and the Sample Editor share one engine
# voice between them; claiming stops only the previous owner's UI state. Pure header, no UI libraries.
add_executable(PreviewOwnershipTest AestraUI/PreviewOwnershipTest.cpp)
target_include_directories(PreviewOwnershipTest PRIVATE ${CMAKE_SOURCE_DIR}/Source/Core)
add_test(NAME PreviewOwnershipTest COMMAND PreviewOwnershipTest)
set_tests_properties(PreviewOwnershipTest PROPERTIES LABELS "unit;preview;contract:core")

include(${CMAKE_CURRENT_LIST_DIR}/cmake/ThrowawayHome.cmake) # keep last: covers every test registered above

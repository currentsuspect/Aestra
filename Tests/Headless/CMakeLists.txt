# © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
# Headless Tests — Deterministic, no audio hardware required

cmake_minimum_required(VERSION 3.22)

# Headless Offline Renderer
add_executable(HeadlessOfflineRenderer
    HeadlessOfflineRenderer.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
)
target_link_libraries(HeadlessOfflineRenderer PRIVATE AestraAudio)
target_include_directories(HeadlessOfflineRenderer PRIVATE
    ${CMAKE_SOURCE_DIR}/Source
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME HeadlessOfflineRenderer
    COMMAND HeadlessOfflineRenderer
            "${CMAKE_CURRENT_SOURCE_DIR}/dummy.aes"
            "${CMAKE_CURRENT_BINARY_DIR}/dummy_out.wav"
)
set_tests_properties(HeadlessOfflineRenderer PROPERTIES
    LABELS "headless;offline;rendering;contract:audio"
    ENVIRONMENT "AESTRA_HEADLESS=1"
)

# Offline Render Regression Test
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/OfflineRenderRegressionTest.cpp")
    add_executable(OfflineRenderRegressionTest
        OfflineRenderRegressionTest.cpp
    )
    target_link_libraries(OfflineRenderRegressionTest PRIVATE AestraAudio)
    target_include_directories(OfflineRenderRegressionTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME OfflineRenderRegressionTest
        COMMAND OfflineRenderRegressionTest
    )
    set_tests_properties(OfflineRenderRegressionTest PROPERTIES
        LABELS "headless;regression;offline;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# Engine Output Stage Characterization (pins processBlock behavior pre-refactor)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/EngineOutputStageCharacterizationTest.cpp")
    add_executable(EngineOutputStageCharacterizationTest
        EngineOutputStageCharacterizationTest.cpp
    )
    target_link_libraries(EngineOutputStageCharacterizationTest PRIVATE AestraAudio)
    target_include_directories(EngineOutputStageCharacterizationTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME EngineOutputStageCharacterizationTest
        COMMAND EngineOutputStageCharacterizationTest
    )
    set_tests_properties(EngineOutputStageCharacterizationTest PROPERTIES
        LABELS "headless;characterization;engine;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# Headless export session invariance (exportTo must not mutate live transport)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/HeadlessExportSessionInvarianceTest.cpp")
    add_executable(HeadlessExportSessionInvarianceTest
        HeadlessExportSessionInvarianceTest.cpp
    )
    target_link_libraries(HeadlessExportSessionInvarianceTest PRIVATE AestraAudio)
    target_include_directories(HeadlessExportSessionInvarianceTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME HeadlessExportSessionInvarianceTest
        COMMAND HeadlessExportSessionInvarianceTest
    )
    set_tests_properties(HeadlessExportSessionInvarianceTest PROPERTIES
        LABELS "headless;export;engine;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# Rumble Round Contract (SPEC-025 R1): six sounds from one. Settings only, so it needs no engine.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/RumbleVariationTest.cpp")
    add_executable(RumbleVariationTest
        RumbleVariationTest.cpp
        ${CMAKE_SOURCE_DIR}/AestraPlugins/AestraRumble/src/RumbleVariation.cpp
        ${CMAKE_SOURCE_DIR}/AestraPlugins/AestraRumble/src/RumbleVoice.cpp
    )
    target_include_directories(RumbleVariationTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraPlugins/AestraRumble/include)
    target_compile_features(RumbleVariationTest PRIVATE cxx_std_17)
    add_test(NAME RumbleVariationTest COMMAND RumbleVariationTest)
    set_tests_properties(RumbleVariationTest PROPERTIES
        LABELS "headless;rumble;plugin;contract:plugins"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# Rumble Voice Contract (SPEC-025 R2): the approved sketch's 808, sample for sample.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/RumbleVoiceTest.cpp")
    add_executable(RumbleVoiceTest
        RumbleVoiceTest.cpp
        ${CMAKE_SOURCE_DIR}/AestraPlugins/AestraRumble/src/RumbleVoice.cpp
    )
    target_include_directories(RumbleVoiceTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraPlugins/AestraRumble/include
        ${CMAKE_CURRENT_SOURCE_DIR}
    )
    target_compile_features(RumbleVoiceTest PRIVATE cxx_std_17)
    add_test(NAME RumbleVoiceTest COMMAND RumbleVoiceTest)
    set_tests_properties(RumbleVoiceTest PROPERTIES
        LABELS "headless;rumble;plugin;quality;contract:plugins"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# Rumble Find Session Contract (SPEC-025 R5): the moves of finding a sound, headless.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/RumbleFindSessionTest.cpp")
    add_executable(RumbleFindSessionTest
        RumbleFindSessionTest.cpp
        ${CMAKE_SOURCE_DIR}/AestraPlugins/AestraRumble/src/RumbleFindSession.cpp
        ${CMAKE_SOURCE_DIR}/AestraPlugins/AestraRumble/src/RumbleVariation.cpp
        ${CMAKE_SOURCE_DIR}/AestraPlugins/AestraRumble/src/RumbleVoice.cpp
    )
    target_include_directories(RumbleFindSessionTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraPlugins/AestraRumble/include
    )
    target_compile_features(RumbleFindSessionTest PRIVATE cxx_std_17)
    add_test(NAME RumbleFindSessionTest COMMAND RumbleFindSessionTest)
    set_tests_properties(RumbleFindSessionTest PROPERTIES
        LABELS "headless;rumble;plugin;contract:plugins"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# Rumble Outline Contract (SPEC-025 R3): the sketch's outline, bin for bin, made off the UI thread.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/RumbleOutlineTest.cpp")
    add_executable(RumbleOutlineTest
        RumbleOutlineTest.cpp
        ${CMAKE_SOURCE_DIR}/AestraPlugins/AestraRumble/src/RumbleOutline.cpp
        ${CMAKE_SOURCE_DIR}/AestraPlugins/AestraRumble/src/RumbleVoice.cpp
    )
    target_include_directories(RumbleOutlineTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraPlugins/AestraRumble/include
        ${CMAKE_CURRENT_SOURCE_DIR}
    )
    target_compile_features(RumbleOutlineTest PRIVATE cxx_std_17)
    find_package(Threads REQUIRED)
    target_link_libraries(RumbleOutlineTest PRIVATE Threads::Threads)
    add_test(NAME RumbleOutlineTest COMMAND RumbleOutlineTest)
    set_tests_properties(RumbleOutlineTest PROPERTIES
        LABELS "headless;rumble;plugin;quality;contract:plugins"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# Rumble Instrument Contract (SPEC-025 R2): the instrument plays the approved voice exactly, levelled.
if(TARGET AestraAudioCore AND TARGET AestraPremiumPlugins AND
   EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/RumbleInstanceTest.cpp")
    add_executable(RumbleInstanceTest RumbleInstanceTest.cpp)
    if(UNIX AND NOT APPLE)
        target_link_libraries(RumbleInstanceTest PRIVATE -Wl,--start-group -Wl,--whole-archive AestraRumble -Wl,--no-whole-archive AestraAudioCore -Wl,--end-group)
    else()
        target_link_libraries(RumbleInstanceTest PRIVATE AestraPremiumPlugins AestraAudioCore)
    endif()
    target_include_directories(RumbleInstanceTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME RumbleInstanceTest COMMAND RumbleInstanceTest)
    set_tests_properties(RumbleInstanceTest PROPERTIES
        LABELS "headless;rumble;plugin;quality;contract:plugins"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# Your 808s (SPEC-025 R7): kept sounds as the producer's own Rumble presets.
if(TARGET AestraAudioCore AND TARGET AestraRumble AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/RumbleKeptTest.cpp")
    add_executable(RumbleKeptTest RumbleKeptTest.cpp)
    if(UNIX AND NOT APPLE)
        target_link_libraries(RumbleKeptTest PRIVATE -Wl,--start-group -Wl,--whole-archive AestraRumble -Wl,--no-whole-archive AestraAudioCore -Wl,--end-group)
    else()
        target_link_libraries(RumbleKeptTest PRIVATE AestraPremiumPlugins AestraAudioCore)
    endif()
    target_include_directories(RumbleKeptTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME RumbleKeptTest COMMAND RumbleKeptTest)
    set_tests_properties(RumbleKeptTest PROPERTIES
        LABELS "headless;rumble;plugin;presets;contract:durability"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# Rumble audition (SPEC-025 R6): the editor's audition through the engine's AuditionUnit, transport stopped.
if(TARGET AestraAudioCore AND TARGET AestraRumble AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/RumbleAuditionTest.cpp")
    add_executable(RumbleAuditionTest RumbleAuditionTest.cpp)
    if(UNIX AND NOT APPLE)
        target_link_libraries(RumbleAuditionTest PRIVATE -Wl,--start-group -Wl,--whole-archive AestraRumble -Wl,--no-whole-archive AestraAudioCore -Wl,--end-group)
    else()
        target_link_libraries(RumbleAuditionTest PRIVATE AestraPremiumPlugins AestraAudioCore)
    endif()
    target_include_directories(RumbleAuditionTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME RumbleAuditionTest COMMAND RumbleAuditionTest)
    set_tests_properties(RumbleAuditionTest PROPERTIES
        LABELS "headless;rumble;arsenal;audio;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()


# Rumble Factory Preset Bank Contract
if(TARGET AestraAudioCore AND TARGET AestraPremiumPlugins AND
   EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/RumblePresetBankTest.cpp")
    add_executable(RumblePresetBankTest RumblePresetBankTest.cpp)
    if(UNIX AND NOT APPLE)
        target_link_libraries(RumblePresetBankTest PRIVATE -Wl,--start-group -Wl,--whole-archive AestraRumble -Wl,--no-whole-archive AestraAudioCore -Wl,--end-group)
    else()
        target_link_libraries(RumblePresetBankTest PRIVATE AestraPremiumPlugins AestraAudioCore)
    endif()
    target_include_directories(RumblePresetBankTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME RumblePresetBankTest COMMAND RumblePresetBankTest)
    set_tests_properties(RumblePresetBankTest PROPERTIES
        LABELS "headless;rumble;plugin;presets;contract:plugins"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# Rumble Render Test
if(TARGET AestraAudioCore AND TARGET AestraPremiumPlugins AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/RumbleRenderTest.cpp")
    add_executable(RumbleRenderTest
        RumbleRenderTest.cpp
    )
    if(UNIX AND NOT APPLE)
        target_link_libraries(RumbleRenderTest PRIVATE -Wl,--start-group -Wl,--whole-archive AestraRumble -Wl,--no-whole-archive AestraAudioCore -Wl,--end-group)
    else()
        target_link_libraries(RumbleRenderTest PRIVATE AestraPremiumPlugins AestraAudioCore)
    endif()
    target_include_directories(RumbleRenderTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME RumbleRenderTest COMMAND RumbleRenderTest)
    set_tests_properties(RumbleRenderTest PROPERTIES
        LABELS "headless;rumble;plugin;render;contract:plugins"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# Rumble Arsenal Audible Test
if(TARGET AestraAudioCore AND TARGET AestraPremiumPlugins AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/RumbleArsenalAudibleTest.cpp")
    add_executable(RumbleArsenalAudibleTest
        RumbleArsenalAudibleTest.cpp
    )
    if(UNIX AND NOT APPLE)
        target_link_libraries(RumbleArsenalAudibleTest PRIVATE -Wl,--start-group -Wl,--whole-archive AestraRumble -Wl,--no-whole-archive AestraAudioCore -Wl,--end-group)
    else()
        target_link_libraries(RumbleArsenalAudibleTest PRIVATE AestraAudioCore AestraPremiumPlugins)
    endif()
    target_include_directories(RumbleArsenalAudibleTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME RumbleArsenalAudibleTest COMMAND RumbleArsenalAudibleTest)
    set_tests_properties(RumbleArsenalAudibleTest PROPERTIES
        LABELS "headless;rumble;arsenal;audio;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# Live MIDI Input Test — live note input audible with transport stopped.
# Core-mode: uses the built-in SamplerPlugin with an injected synthetic sample,
# so it runs on every CI lane (no premium modules, no files, no devices).
if(TARGET AestraAudioCore AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/LiveMidiInputTest.cpp")
    add_executable(LiveMidiInputTest
        LiveMidiInputTest.cpp
    )
    target_link_libraries(LiveMidiInputTest PRIVATE AestraAudioCore)
    target_include_directories(LiveMidiInputTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME LiveMidiInputTest COMMAND LiveMidiInputTest)
    set_tests_properties(LiveMidiInputTest PROPERTIES
        LABELS "headless;arsenal;audio;midi;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# Record MIDI (FD-114): live notes stamped by the engine during a take, and a performance turned into notes.
foreach(live_note_test LiveNoteCaptureTest LiveNoteTakeTest)
    add_executable(${live_note_test} ${live_note_test}.cpp)
    target_link_libraries(${live_note_test} PRIVATE AestraAudioCore)
    target_include_directories(${live_note_test} PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ${live_note_test} COMMAND ${live_note_test})
    set_tests_properties(${live_note_test} PROPERTIES
        LABELS "headless;audio;midi;recording;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endforeach()

# Hardware MIDI Input Test — RtMidi message translation (pure) plus the
# hardware SPSC queue path (AudioEngine::postHardwareMidiEvent) audible with
# transport stopped. Uses only header-inline APIs, so it links AestraAudioCore
# and runs on every CI lane regardless of MIDI backend presence.
# No EXISTS guard: a missing source must fail configure, not silently skip
# the test (review finding on #454).
if(TARGET AestraAudioCore)
    add_executable(HardwareMidiInputTest
        HardwareMidiInputTest.cpp
    )
    target_link_libraries(HardwareMidiInputTest PRIVATE AestraAudioCore)
    target_include_directories(HardwareMidiInputTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME HardwareMidiInputTest COMMAND HardwareMidiInputTest)
    set_tests_properties(HardwareMidiInputTest PROPERTIES
        LABELS "headless;arsenal;audio;midi;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# Unit Audition Length Test — the Sample Editor's Preview: AuditionUnit with a length plays the sample through,
# and a negative note stops it (v0.8.2, preview from the editors).
if(TARGET AestraAudioCore)
    add_executable(UnitAuditionLengthTest
        UnitAuditionLengthTest.cpp
    )
    target_link_libraries(UnitAuditionLengthTest PRIVATE AestraAudioCore)
    target_include_directories(UnitAuditionLengthTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME UnitAuditionLengthTest COMMAND UnitAuditionLengthTest)
    set_tests_properties(UnitAuditionLengthTest PROPERTIES
        LABELS "headless;arsenal;audio;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# Phrase Player Test: Muse's ideas are heard on the unit's own sound while the transport stands still.
if(TARGET AestraAudioCore)
    add_executable(PhrasePlayerTest
        PhrasePlayerTest.cpp
    )
    target_link_libraries(PhrasePlayerTest PRIVATE AestraAudioCore)
    target_include_directories(PhrasePlayerTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME PhrasePlayerTest COMMAND PhrasePlayerTest)
    set_tests_properties(PhrasePlayerTest PROPERTIES
        LABELS "headless;arsenal;audio;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )

    add_executable(TrackBounceInstrumentTest
        TrackBounceInstrumentTest.cpp
    )
    target_link_libraries(TrackBounceInstrumentTest PRIVATE AestraAudioCore)
    target_include_directories(TrackBounceInstrumentTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME TrackBounceInstrumentTest COMMAND TrackBounceInstrumentTest)
    set_tests_properties(TrackBounceInstrumentTest PROPERTIES
        LABELS "headless;arsenal;audio;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# Sampler One-Shot Envelope Test — regression for #452: one-shot samples
# shorter than the configured release must be audible with the DEFAULT
# envelope. Drives SamplerPlugin directly; core-linked, every CI lane.
# No EXISTS guard: a missing committed test source must fail configure.
if(TARGET AestraAudioCore)
    add_executable(SamplerOneShotEnvelopeTest
        SamplerOneShotEnvelopeTest.cpp
    )
    target_link_libraries(SamplerOneShotEnvelopeTest PRIVATE AestraAudioCore)
    target_include_directories(SamplerOneShotEnvelopeTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME SamplerOneShotEnvelopeTest COMMAND SamplerOneShotEnvelopeTest)
    set_tests_properties(SamplerOneShotEnvelopeTest PROPERTIES
        LABELS "headless;sampler;audio;dsp;regression;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# Sample Editor undo: one step per gesture over the sampler's envelope, trim, loop, pitch, voices and modes.
if(TARGET AestraAudioCore)
    add_executable(SamplerEditUndoTest SamplerEditUndoTest.cpp)
    target_link_libraries(SamplerEditUndoTest PRIVATE AestraAudioCore)
    target_include_directories(SamplerEditUndoTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME SamplerEditUndoTest COMMAND SamplerEditUndoTest)
    set_tests_properties(SamplerEditUndoTest PROPERTIES
        LABELS "headless;sampler;undo;regression;contract:application"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# Sampler Voice Behaviour Test: layering one-shots. Pitching (incl. a 44.1 kHz
# file on a 48 kHz engine and chords), one note-off per note for same-pitch
# overlaps in poly/cut-self/mono, and a square envelope leaves no tail.
# Drives SamplerPlugin directly; core-linked, every CI lane.
if(TARGET AestraAudioCore)
    add_executable(SamplerVoiceBehaviourTest
        SamplerVoiceBehaviourTest.cpp
    )
    target_link_libraries(SamplerVoiceBehaviourTest PRIVATE AestraAudioCore)
    target_include_directories(SamplerVoiceBehaviourTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME SamplerVoiceBehaviourTest COMMAND SamplerVoiceBehaviourTest)
    set_tests_properties(SamplerVoiceBehaviourTest PROPERTIES
        LABELS "headless;sampler;audio;dsp;regression;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# Sampler swap test: a sample swapped while notes sound must not cut or jump them, and the next hit
# uses the new sample (V81-E3). Core-linked, every CI lane.
if(TARGET AestraAudioCore)
    add_executable(SamplerSwapTest
        SamplerSwapTest.cpp
    )
    target_link_libraries(SamplerSwapTest PRIVATE AestraAudioCore)
    target_include_directories(SamplerSwapTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME SamplerSwapTest COMMAND SamplerSwapTest)
    set_tests_properties(SamplerSwapTest PROPERTIES
        LABELS "headless;sampler;audio;regression;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# Sampler Keep-Length Test: keep-length pitch mode (pitch without the resampling
# speed change). Exact pitch + source decay, Resample unchanged, render fallback,
# no stale buffers after a sample swap, save/load. Core-linked, every CI lane.
if(TARGET AestraAudioCore)
    add_executable(SamplerKeepLengthTest
        SamplerKeepLengthTest.cpp
    )
    target_link_libraries(SamplerKeepLengthTest PRIVATE AestraAudioCore)
    target_include_directories(SamplerKeepLengthTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME SamplerKeepLengthTest COMMAND SamplerKeepLengthTest)
    set_tests_properties(SamplerKeepLengthTest PROPERTIES
        LABELS "headless;sampler;audio;dsp;regression;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
        TIMEOUT 120
    )
endif()

# Automation Playback Test — end-to-end regression: lane automation curves
# must reach the engine (snapshot copy), evaluate in the beat domain across
# tempo changes, and follow UI point drags. Core-linked, every CI lane.
# No EXISTS guard: a missing committed test source must fail configure.
if(TARGET AestraAudioCore)
    add_executable(AutomationPlaybackTest
        AutomationPlaybackTest.cpp
    )
    target_link_libraries(AutomationPlaybackTest PRIVATE AestraAudioCore)
    target_include_directories(AutomationPlaybackTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME AutomationPlaybackTest COMMAND AutomationPlaybackTest)
    set_tests_properties(AutomationPlaybackTest PROPERTIES
        LABELS "headless;automation;audio;engine;regression;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# V8-A1 (FD-20): automation mutations go through the command history, and V8-A9's
# neutral-is-unity model fix which the command layer would otherwise have
# resurrected through a second construction path. Core-linked, every CI lane.
# No EXISTS guard: a missing committed test source must fail configure.
if(TARGET AestraAudioCore)
    add_executable(AutomationCommandHistoryTest
        AutomationCommandHistoryTest.cpp
    )
    target_link_libraries(AutomationCommandHistoryTest PRIVATE AestraAudioCore)
    target_include_directories(AutomationCommandHistoryTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source/Components
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME AutomationCommandHistoryTest COMMAND AutomationCommandHistoryTest)
    set_tests_properties(AutomationCommandHistoryTest PROPERTIES
        LABELS "headless;automation;undo;regression;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# SPEC-026 U1: every step says what it touched; which later steps depend on an earlier one. Header-only.
add_executable(PickableUndoFootprintTest PickableUndoFootprintTest.cpp)
target_include_directories(PickableUndoFootprintTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME PickableUndoFootprintTest COMMAND PickableUndoFootprintTest)
set_tests_properties(PickableUndoFootprintTest PROPERTIES
    LABELS "headless;undo;regression;contract:audio"
    ENVIRONMENT "AESTRA_HEADLESS=1"
)

# SPEC-026 U2: undo one past step and keep the rest; the picked undo is itself a step. Core-linked.
if(TARGET AestraAudioCore)
    add_executable(PickableUndoHistoryTest PickableUndoHistoryTest.cpp)
    target_link_libraries(PickableUndoHistoryTest PRIVATE AestraAudioCore)
    target_include_directories(PickableUndoHistoryTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME PickableUndoHistoryTest COMMAND PickableUndoHistoryTest)
    set_tests_properties(PickableUndoHistoryTest PROPERTIES
        LABELS "headless;undo;regression;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# V8-W6: placing a clip is ONE undo step through the command history, with the lane
# (and owning Track) it may need; a failed placement leaves no history. Core-linked.
if(TARGET AestraAudioCore)
    add_executable(ClipPlacementTest ClipPlacementTest.cpp)
    target_link_libraries(ClipPlacementTest PRIVATE AestraAudioCore)
    target_include_directories(ClipPlacementTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME ClipPlacementTest COMMAND ClipPlacementTest)
    set_tests_properties(ClipPlacementTest PROPERTIES
        LABELS "headless;clips;undo;regression;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# PDC v2 P1 — scaffolding tests (see Aestra-Internals: aestra-docs/PDC-v2-Design.md §12)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/PDCFlatChainTest.cpp")
    add_executable(PDCFlatChainTest PDCFlatChainTest.cpp)
    target_link_libraries(PDCFlatChainTest PRIVATE AestraAudio)
    target_include_directories(PDCFlatChainTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_CURRENT_SOURCE_DIR}
    )
    add_test(NAME PDCFlatChainTest COMMAND PDCFlatChainTest)
    set_tests_properties(PDCFlatChainTest PROPERTIES
        LABELS "headless;pdc;regression;contract:plugins"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# Plugin lifecycle smoke: Sat->Filter->OTT->LFO chain through save/reload,
# reprepare (device change), and audio — parameter preservation + finite output.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/PluginLifecycleSmokeTest.cpp")
    add_executable(PluginLifecycleSmokeTest PluginLifecycleSmokeTest.cpp)
    target_link_libraries(PluginLifecycleSmokeTest PRIVATE AestraAudio)
    target_include_directories(PluginLifecycleSmokeTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_CURRENT_SOURCE_DIR}
    )
    add_test(NAME PluginLifecycleSmokeTest COMMAND PluginLifecycleSmokeTest)
    set_tests_properties(PluginLifecycleSmokeTest PROPERTIES
        LABELS "headless;plugins;lifecycle;contract:plugins"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/PDCSolverPurityTest.cpp")
    add_executable(PDCSolverPurityTest PDCSolverPurityTest.cpp)
    target_link_libraries(PDCSolverPurityTest PRIVATE AestraAudio)
    target_include_directories(PDCSolverPurityTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_CURRENT_SOURCE_DIR}
    )
    add_test(NAME PDCSolverPurityTest COMMAND PDCSolverPurityTest)
    set_tests_properties(PDCSolverPurityTest PROPERTIES
        LABELS "headless;pdc;solver;contract:plugins"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# PDC v2 P4a — graph-aware solver tests (solver level; engine RT path in P4b)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/PDCBusChainTest.cpp")
    add_executable(PDCBusChainTest PDCBusChainTest.cpp)
    target_link_libraries(PDCBusChainTest PRIVATE AestraAudio)
    target_include_directories(PDCBusChainTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_CURRENT_SOURCE_DIR}
    )
    add_test(NAME PDCBusChainTest COMMAND PDCBusChainTest)
    set_tests_properties(PDCBusChainTest PROPERTIES
        LABELS "headless;pdc;solver;contract:plugins"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/PDCBranchingConvergenceTest.cpp")
    add_executable(PDCBranchingConvergenceTest PDCBranchingConvergenceTest.cpp)
    target_link_libraries(PDCBranchingConvergenceTest PRIVATE AestraAudio)
    target_include_directories(PDCBranchingConvergenceTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_CURRENT_SOURCE_DIR}
    )
    add_test(NAME PDCBranchingConvergenceTest COMMAND PDCBranchingConvergenceTest)
    set_tests_properties(PDCBranchingConvergenceTest PROPERTIES
        LABELS "headless;pdc;solver;regression;contract:plugins"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# PDC v2 P4b.3 — RT path exercises per-send compensation via processBlock
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/PDCRTConsumptionTest.cpp")
    add_executable(PDCRTConsumptionTest PDCRTConsumptionTest.cpp)
    target_link_libraries(PDCRTConsumptionTest PRIVATE AestraAudio)
    target_include_directories(PDCRTConsumptionTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_CURRENT_SOURCE_DIR}
    )
    add_test(NAME PDCRTConsumptionTest COMMAND PDCRTConsumptionTest)
    set_tests_properties(PDCRTConsumptionTest PROPERTIES
        LABELS "headless;pdc;engine;rt;contract:core"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# #731 — engine-side contract: setBufferConfig must be refused while a realtime
# callback is in flight (RT-visible storage must never be resized mid-callback).
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/BufferConfigContractTest.cpp")
    add_executable(BufferConfigContractTest BufferConfigContractTest.cpp)
    target_link_libraries(BufferConfigContractTest PRIVATE AestraAudio)
    target_include_directories(BufferConfigContractTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_CURRENT_SOURCE_DIR}
    )
    add_test(NAME BufferConfigContractTest COMMAND BufferConfigContractTest)
    set_tests_properties(BufferConfigContractTest PROPERTIES
        LABELS "headless;engine;contract:core"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# PDC v2 P4b.1 — engine populates LatencyGraph::edges from real project routing
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/PDCEngineEdgeConstructionTest.cpp")
    add_executable(PDCEngineEdgeConstructionTest PDCEngineEdgeConstructionTest.cpp)
    target_link_libraries(PDCEngineEdgeConstructionTest PRIVATE AestraAudio)
    target_include_directories(PDCEngineEdgeConstructionTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_CURRENT_SOURCE_DIR}
    )
    add_test(NAME PDCEngineEdgeConstructionTest COMMAND PDCEngineEdgeConstructionTest)
    set_tests_properties(PDCEngineEdgeConstructionTest PROPERTIES
        LABELS "headless;pdc;engine;contract:plugins"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# Routing send parity — acceptance tests for BUG-3 (#261) and BUG-5 (#262)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/RoutingSendPanParityTest.cpp")
    add_executable(RoutingSendPanParityTest RoutingSendPanParityTest.cpp)
    target_link_libraries(RoutingSendPanParityTest PRIVATE AestraAudio)
    target_include_directories(RoutingSendPanParityTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_CURRENT_SOURCE_DIR}
    )
    add_test(NAME RoutingSendPanParityTest COMMAND RoutingSendPanParityTest)
    set_tests_properties(RoutingSendPanParityTest PROPERTIES
        LABELS "headless;routing;dsp;regression;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# Master-direct vs channel-routed level parity (triage 2026-08-14)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/RoutingMasterDirectParityTest.cpp")
    add_executable(RoutingMasterDirectParityTest RoutingMasterDirectParityTest.cpp)
    target_link_libraries(RoutingMasterDirectParityTest PRIVATE AestraAudio)
    target_include_directories(RoutingMasterDirectParityTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_CURRENT_SOURCE_DIR}
    )
    add_test(NAME RoutingMasterDirectParityTest COMMAND RoutingMasterDirectParityTest)
    set_tests_properties(RoutingMasterDirectParityTest PROPERTIES
        LABELS "headless;routing;dsp;regression;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# PDC disable-clears-compensation regression (#684)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/PDCDisableClearsCompensationTest.cpp")
    add_executable(PDCDisableClearsCompensationTest PDCDisableClearsCompensationTest.cpp)
    target_link_libraries(PDCDisableClearsCompensationTest PRIVATE AestraAudio)
    target_include_directories(PDCDisableClearsCompensationTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_CURRENT_SOURCE_DIR}
    )
    add_test(NAME PDCDisableClearsCompensationTest COMMAND PDCDisableClearsCompensationTest)
    set_tests_properties(PDCDisableClearsCompensationTest PROPERTIES
        LABELS "headless;pdc;engine;regression;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# Headless export must contain ONLY the timeline's content. exportTo() documented that
# guarantee but implemented it with flush(), which rewinds instances rather than removing
# them, so anything already scheduled bled into the rendered file. The sibling
# HeadlessExportSessionInvarianceTest covers the TRANSPORT half of the contract only.
# Deliberately unguarded: this regression test is part of the repo, and silently omitting
# it on configuration would drop the isolation guarantee without failing loudly.
add_executable(HeadlessExportInstanceIsolationTest
    HeadlessExportInstanceIsolationTest.cpp
)
target_link_libraries(HeadlessExportInstanceIsolationTest PRIVATE AestraAudio)
target_include_directories(HeadlessExportInstanceIsolationTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Source
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME HeadlessExportInstanceIsolationTest
    COMMAND HeadlessExportInstanceIsolationTest
)
set_tests_properties(HeadlessExportInstanceIsolationTest PROPERTIES
    LABELS "headless;export;engine;regression;contract:audio"
    ENVIRONMENT "AESTRA_HEADLESS=1"
)

# Spec 1 item 1: Timeline -> Arsenal -> Timeline must not go silent. Drives
# the real setViewFocus teardown + hot-swap call sequence against live
# TrackManager/AudioEngine state with committed audible content.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/TimelineArsenalSwitchAudioTest.cpp")
    add_executable(TimelineArsenalSwitchAudioTest
        TimelineArsenalSwitchAudioTest.cpp
    )
    target_link_libraries(TimelineArsenalSwitchAudioTest PRIVATE AestraAudio)
    target_include_directories(TimelineArsenalSwitchAudioTest PRIVATE
        ${CMAKE_SOURCE_DIR}/Source
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME TimelineArsenalSwitchAudioTest
        COMMAND TimelineArsenalSwitchAudioTest
    )
    set_tests_properties(TimelineArsenalSwitchAudioTest PROPERTIES
        LABELS "headless;engine;regression;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# Playback Context Authority PR 2: PlaybackContextController is the single writer of
# the playback-mode mirrors. Pins the documented mirror table and the invariant that
# entering Timeline/Audition clears every pattern mirror from every prior state.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/PlaybackContextTest.cpp")
    add_executable(PlaybackContextTest
        PlaybackContextTest.cpp
    )
    target_link_libraries(PlaybackContextTest PRIVATE AestraAudio)
    target_include_directories(PlaybackContextTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME PlaybackContextTest COMMAND PlaybackContextTest)
    set_tests_properties(PlaybackContextTest PROPERTIES
        LABELS "headless;engine;transport;regression;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

# SPEC 3 §2.1: the piano roll's playhead follows the clip playing its pattern during
# timeline playback (it used to park at 0).
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/PianoRollPlayheadMappingTest.cpp")
    add_executable(PianoRollPlayheadMappingTest
        PianoRollPlayheadMappingTest.cpp
    )
    target_link_libraries(PianoRollPlayheadMappingTest PRIVATE AestraAudioCore)
    target_include_directories(PianoRollPlayheadMappingTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    add_test(NAME PianoRollPlayheadMappingTest COMMAND PianoRollPlayheadMappingTest)
    set_tests_properties(PianoRollPlayheadMappingTest PROPERTIES
        LABELS "headless;pattern;timeline;regression;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
    )
endif()

message(STATUS "Headless tests enabled - AudioEngine API implemented")

# AestraHeadless --check end to end: a real project file, loaded like the app,
# rendered through AudioExporter like Export, judged; determinism (bit-exact
# re-render), a level change and a missing asset each caught. Builds the same
# sources AestraHeadless does, so it tests the code the CLI ships.
add_executable(HeadlessCheckEndToEndTest
    HeadlessCheckEndToEndTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/App/HeadlessCheck.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/AudioSettingsStore.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
)
target_link_libraries(HeadlessCheckEndToEndTest PRIVATE AestraAudio)
target_include_directories(HeadlessCheckEndToEndTest PRIVATE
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
if(MSVC)
    target_compile_options(HeadlessCheckEndToEndTest PRIVATE /utf-8)
    target_compile_definitions(HeadlessCheckEndToEndTest PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
    target_link_libraries(HeadlessCheckEndToEndTest PRIVATE mfplat mfreadwrite mfuuid)
endif()
add_test(NAME HeadlessCheckEndToEndTest COMMAND HeadlessCheckEndToEndTest)
set_tests_properties(HeadlessCheckEndToEndTest PROPERTIES
    LABELS "headless;export;integration;contract:audio"
    ENVIRONMENT "AESTRA_HEADLESS=1"
    TIMEOUT 300
)

# #1332: a saved project loaded into a fresh TrackManager and engine renders the way the
# song it was saved from does, and the shipped AestraHeadless --check finds the built-in
# plugins and renders it the same way.
if(TARGET AestraHeadless)
    add_executable(SavedProjectRenderParityTest
        SavedProjectRenderParityTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/AudioSettingsStore.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
    )
    target_link_libraries(SavedProjectRenderParityTest PRIVATE AestraAudio)
    target_include_directories(SavedProjectRenderParityTest PRIVATE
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
    target_compile_definitions(SavedProjectRenderParityTest PRIVATE AESTRA_HEADLESS_EXE="$<TARGET_FILE:AestraHeadless>")
    add_dependencies(SavedProjectRenderParityTest AestraHeadless)
    if(MSVC)
        target_compile_options(SavedProjectRenderParityTest PRIVATE /utf-8)
        target_compile_definitions(SavedProjectRenderParityTest PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
        target_link_libraries(SavedProjectRenderParityTest PRIVATE mfplat mfreadwrite mfuuid)
    endif()
    add_test(NAME SavedProjectRenderParityTest COMMAND SavedProjectRenderParityTest)
    set_tests_properties(SavedProjectRenderParityTest PROPERTIES
        LABELS "headless;export;integration;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
        TIMEOUT 300
    )
endif()

# FD-104: MuseRepl --project renders what the app would render, byte for byte; the
# snapshot runner (MuseRenderOffload) drives the real helper. POSIX only: the runner
# starts the helper with posix_spawn and the test shells out.
if(NOT WIN32 AND TARGET MuseRepl)
    add_executable(MuseReplProjectParityTest
        MuseReplProjectParityTest.cpp
        ${CMAKE_SOURCE_DIR}/Source/App/MuseRenderOffload.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/AudioSettingsStore.cpp
        ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
    )
    target_link_libraries(MuseReplProjectParityTest PRIVATE AestraAudio)
    target_include_directories(MuseReplProjectParityTest PRIVATE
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
        ${CMAKE_SOURCE_DIR}/Source/App
    )
    target_compile_definitions(MuseReplProjectParityTest PRIVATE MUSE_REPL_EXE="$<TARGET_FILE:MuseRepl>")
    add_dependencies(MuseReplProjectParityTest MuseRepl)
    add_test(NAME MuseReplProjectParityTest COMMAND MuseReplProjectParityTest)
    set_tests_properties(MuseReplProjectParityTest PROPERTIES
        LABELS "headless;muse;integration;contract:audio"
        ENVIRONMENT "AESTRA_HEADLESS=1"
        TIMEOUT 300
    )
endif()

include(${CMAKE_SOURCE_DIR}/Tests/cmake/ThrowawayHome.cmake) # keep last: covers every test registered above

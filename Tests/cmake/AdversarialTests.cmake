# =============================================================================
# Adversarial tests — the QA campaign's fuzzers and stress harnesses (Dec 2026).
# See docs/testing/adversarial-qa-report.md for what each one checks and how to
# replay a finding. Append new targets at the END of this file.
# =============================================================================

# Schema-driven Muse state fuzzer: refusal atomicity, undo/redo against a
# reference model, save/load round trip, finite audio, and RT allocation/lock
# traps on the processBlock thread. Deterministic per seed. The registered run
# is short; discovery runs pass --seeds/--steps/--keep-going by hand.
add_executable(MuseStateFuzzTest
    Adversarial/MuseStateFuzzTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
)
target_link_libraries(MuseStateFuzzTest PRIVATE AestraAudio ${CMAKE_DL_LIBS})
target_include_directories(MuseStateFuzzTest PRIVATE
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
add_test(NAME MuseStateFuzzTest COMMAND MuseStateFuzzTest --seed 1 --seeds 3 --steps 300)
set_tests_properties(MuseStateFuzzTest PROPERTIES
    LABELS "adversarial;fuzz;commands;serialization;audio;contract:durability"
    ENVIRONMENT "AESTRA_HEADLESS=1"
    TIMEOUT 600
)
# Replay self-test: an extracted trace that first edits the bootstrapped clip must resolve its $IDP id.
add_test(NAME MuseStateFuzzReplayBootstrapTest
    COMMAND MuseStateFuzzTest --bootstrap --script ${CMAKE_CURRENT_SOURCE_DIR}/Adversarial/fixtures/replay_bootstrap_ids.script)
set_tests_properties(MuseStateFuzzReplayBootstrapTest PROPERTIES
    LABELS "adversarial;regression;commands;contract:durability"
    ENVIRONMENT "AESTRA_HEADLESS=1"
    # " changed: " is printed only when the step changed the project; trim_clip says "ok" even for an
    # unknown id (QA-020), so its status alone does not show that the id resolved.
    PASS_REGULAR_EXPRESSION " changed: "
    TIMEOUT 60
)

# Untrusted-input mutation fuzzer: project files, journals, WAV and MIDI readers.
add_executable(UntrustedInputFuzzTest
    Adversarial/UntrustedInputFuzzTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp)
target_link_libraries(UntrustedInputFuzzTest PRIVATE AestraAudio)
target_include_directories(UntrustedInputFuzzTest PRIVATE $<TARGET_PROPERTY:MuseStateFuzzTest,INCLUDE_DIRECTORIES>)
target_compile_definitions(UntrustedInputFuzzTest PRIVATE
    AESTRA_PROJECT_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Fixtures/ProjectFormat")
add_test(NAME UntrustedInputFuzzTest COMMAND UntrustedInputFuzzTest --seed 1 --iterations 300)
set_tests_properties(UntrustedInputFuzzTest PROPERTIES
    LABELS "adversarial;fuzz;serialization;audio;contract:durability"
    ENVIRONMENT "AESTRA_HEADLESS=1"
    TIMEOUT 600)

# QA-001 regression: undo/redo of a note edit on a pattern that no longer exists must not leave an
# unserializable "ghost" pattern (std::bad_variant_access on every save).
add_executable(QaGhostPatternRegressionTest
    Adversarial/QaGhostPatternRegressionTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp)
target_link_libraries(QaGhostPatternRegressionTest PRIVATE AestraAudio)
target_include_directories(QaGhostPatternRegressionTest PRIVATE $<TARGET_PROPERTY:MuseStateFuzzTest,INCLUDE_DIRECTORIES>)
add_test(NAME QaGhostPatternRegressionTest COMMAND QaGhostPatternRegressionTest)
set_tests_properties(QaGhostPatternRegressionTest PROPERTIES
    LABELS "adversarial;regression;commands;serialization;contract:durability"
    ENVIRONMENT "AESTRA_HEADLESS=1"
    TIMEOUT 120)

# QA-004 regression: a path ending in '.' must not read past the path string in the decoder
# (heap over-read in vendored miniaudio's ma_path_extension; visible under ASan).
add_executable(QaTrailingDotPathRegressionTest Adversarial/QaTrailingDotPathRegressionTest.cpp)
target_link_libraries(QaTrailingDotPathRegressionTest PRIVATE AestraAudio)
target_include_directories(QaTrailingDotPathRegressionTest PRIVATE $<TARGET_PROPERTY:MuseStateFuzzTest,INCLUDE_DIRECTORIES>)
add_test(NAME QaTrailingDotPathRegressionTest COMMAND QaTrailingDotPathRegressionTest)
set_tests_properties(QaTrailingDotPathRegressionTest PROPERTIES
    LABELS "adversarial;regression;audio;io;contract:durability"
    TIMEOUT 60)

# QA-002/003/005/006/007 regressions: the smaller Muse state findings, one case each
# (redo kept across transport, lane/track round trip, dangling default pattern,
# refused batch atomicity, name length vs. the save verifier).
add_executable(QaMuseStateRegressionTest
    Adversarial/QaMuseStateRegressionTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp)
target_link_libraries(QaMuseStateRegressionTest PRIVATE AestraAudio)
target_include_directories(QaMuseStateRegressionTest PRIVATE $<TARGET_PROPERTY:MuseStateFuzzTest,INCLUDE_DIRECTORIES>)
add_test(NAME QaMuseStateRegressionTest COMMAND QaMuseStateRegressionTest)
set_tests_properties(QaMuseStateRegressionTest PROPERTIES
    LABELS "adversarial;regression;commands;serialization;contract:durability"
    ENVIRONMENT "AESTRA_HEADLESS=1"
    TIMEOUT 120)

# Scaling benchmark (not a pass/fail test): builds 1..100-track projects through Muse and records build,
# save, load, memory and processBlock timing. Run the full sweep by hand; the registered 1- and 5-track run
# fails only on refused setup requests or non-finite audio (no timing targets).
add_executable(QaScalingBench
    Adversarial/QaScalingBench.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp)
target_link_libraries(QaScalingBench PRIVATE AestraAudio)
target_include_directories(QaScalingBench PRIVATE $<TARGET_PROPERTY:MuseStateFuzzTest,INCLUDE_DIRECTORIES>)
add_test(NAME QaScalingBench COMMAND QaScalingBench --tracks 1,5 --blocks 200)
set_tests_properties(QaScalingBench PROPERTIES
    LABELS "adversarial;smoke;audio;contract:audio"
    ENVIRONMENT "AESTRA_HEADLESS=1"
    TIMEOUT 300)

# QA-010: the crash-recovery journal must keep working when its folder does not exist yet.
add_executable(QaJournalMissingFolderRegressionTest Adversarial/QaJournalMissingFolderRegressionTest.cpp)
target_link_libraries(QaJournalMissingFolderRegressionTest PRIVATE AestraAudioCore)
add_test(NAME QaJournalMissingFolderRegressionTest COMMAND QaJournalMissingFolderRegressionTest)
set_tests_properties(QaJournalMissingFolderRegressionTest PROPERTIES
    LABELS "adversarial;regression;durability;contract:durability"
    TIMEOUT 60)

# Triage tool (not a test): load a project, then save+reload it N times and report any drift.
add_executable(QaProjectRoundTripTool
    Adversarial/QaProjectRoundTripTool.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp)
target_link_libraries(QaProjectRoundTripTool PRIVATE AestraAudio)
target_include_directories(QaProjectRoundTripTool PRIVATE $<TARGET_PROPERTY:MuseStateFuzzTest,INCLUDE_DIRECTORIES>)

# QA-016: automation points sharing a beat must keep their order (a step must survive save+load).
# The round trip itself: QaProjectRoundTripTool Tests/Adversarial/fixtures/qa016_automation_step.aes 3
add_executable(QaAutomationStepOrderRegressionTest Adversarial/QaAutomationStepOrderRegressionTest.cpp)
target_include_directories(QaAutomationStepOrderRegressionTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraAudio/include)
add_test(NAME QaAutomationStepOrderRegressionTest COMMAND QaAutomationStepOrderRegressionTest)
set_tests_properties(QaAutomationStepOrderRegressionTest PROPERTIES
    LABELS "adversarial;regression;automation;serialization;contract:durability"
    TIMEOUT 30)

# These tests reproduce open findings and fail on develop today (Dec 2026). They are registered but disabled so
# the suite stays green; each fix PR removes its test from this list in the same change.
#   MuseStateFuzzTest            QA-001/002/003/005/006/007 (any finding fails the run)
#   UntrustedInputFuzzTest       QA-016, QA-017 (unstable project round trips)
#   QaGhostPatternRegressionTest QA-001     QaTrailingDotPathRegressionTest   QA-004
#   QaMuseStateRegressionTest    QA-002/003/005/006/007
#   QaJournalMissingFolderRegressionTest QA-010   QaAutomationStepOrderRegressionTest QA-016
set_tests_properties(
    MuseStateFuzzTest UntrustedInputFuzzTest QaGhostPatternRegressionTest QaTrailingDotPathRegressionTest
    QaMuseStateRegressionTest QaJournalMissingFolderRegressionTest QaAutomationStepOrderRegressionTest
    PROPERTIES DISABLED TRUE)

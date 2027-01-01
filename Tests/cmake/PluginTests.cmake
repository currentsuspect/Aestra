# =============================================================================
# Plugin & DSP Tests — EQ, dynamics, modulation, saturation, filters.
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

# Aestra EQ Plugin Test
add_executable(AestraEQTest AestraAudio/AestraEQTest.cpp)
target_link_libraries(AestraEQTest PRIVATE AestraAudio)
target_include_directories(AestraEQTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraEQTest COMMAND AestraEQTest)
set_tests_properties(AestraEQTest PROPERTIES LABELS "audio;plugins;eq;contract:audio")

# A band swept while audio plays must not spike (owner report, 26 Oct).
add_executable(AestraEQSweepTest AestraAudio/AestraEQSweepTest.cpp)
target_link_libraries(AestraEQSweepTest PRIVATE AestraAudio)
target_include_directories(AestraEQSweepTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraEQSweepTest COMMAND AestraEQSweepTest)
set_tests_properties(AestraEQSweepTest PROPERTIES LABELS "audio;plugins;eq;contract:audio")

# Aestra EQ Measurement Test
add_executable(AestraEQMeasurementTest AestraAudio/AestraEQMeasurementTest.cpp)
target_link_libraries(AestraEQMeasurementTest PRIVATE AestraAudio)
target_include_directories(AestraEQMeasurementTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraEQMeasurementTest COMMAND AestraEQMeasurementTest)
set_tests_properties(AestraEQMeasurementTest PROPERTIES LABELS "audio;plugins;eq;measurement;contract:audio")

# Aestra EQ Material Lab
add_executable(AestraEQMaterialLab AestraAudio/AestraEQMaterialLab.cpp)
target_link_libraries(AestraEQMaterialLab PRIVATE AestraAudio)
target_include_directories(AestraEQMaterialLab PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
target_compile_definitions(AestraEQMaterialLab
    PRIVATE AESTRA_LAB_OUTPUT_DIR="${CMAKE_BINARY_DIR}/labs/eq/quality"
)

# Aestra Comp Phase 0 Test
add_executable(AestraCompPhase0Test AestraAudio/AestraCompPhase0Test.cpp)
target_link_libraries(AestraCompPhase0Test PRIVATE AestraAudio)
target_include_directories(AestraCompPhase0Test PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraCompPhase0Test COMMAND AestraCompPhase0Test)
set_tests_properties(AestraCompPhase0Test PROPERTIES LABELS "audio;plugins;comp;phase0;contract:audio")

# Aestra Comp Phase 1 Test
add_executable(AestraCompPhase1Test AestraAudio/AestraCompPhase1Test.cpp)
target_link_libraries(AestraCompPhase1Test PRIVATE AestraAudio)
target_include_directories(AestraCompPhase1Test PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraCompPhase1Test COMMAND AestraCompPhase1Test)
set_tests_properties(AestraCompPhase1Test PROPERTIES LABELS "audio;plugins;comp;phase1;contract:plugins")

# Aestra Comp Oversampling Test (#228)
add_executable(AestraCompOversamplingTest AestraAudio/AestraCompOversamplingTest.cpp)
target_link_libraries(AestraCompOversamplingTest PRIVATE AestraAudio)
target_include_directories(AestraCompOversamplingTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraCompOversamplingTest COMMAND AestraCompOversamplingTest)
set_tests_properties(AestraCompOversamplingTest PROPERTIES LABELS "audio;plugins;comp;oversampling;contract:audio")

# Aestra Comp Upgrade Test
add_executable(AestraCompUpgradeTest AestraAudio/AestraCompUpgradeTest.cpp)
target_link_libraries(AestraCompUpgradeTest PRIVATE AestraAudio)
target_include_directories(AestraCompUpgradeTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
if(AESTRA_ENABLE_RUNTIME_TESTS)
    add_test(NAME AestraCompUpgradeTest COMMAND AestraCompUpgradeTest)
    set_tests_properties(AestraCompUpgradeTest PROPERTIES LABELS "audio;plugins;comp;upgrade;contract:plugins")
else()
    message(STATUS "AestraCompUpgradeTest built but not registered (set AESTRA_ENABLE_RUNTIME_TESTS=ON to enable)")
endif()

# Aestra Compressor Material Lab
add_executable(AestraCompressorMaterialLab AestraAudio/AestraCompressorMaterialLab.cpp)
target_link_libraries(AestraCompressorMaterialLab PRIVATE AestraAudio)
target_include_directories(AestraCompressorMaterialLab PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
target_compile_definitions(AestraCompressorMaterialLab PRIVATE AESTRA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_test(NAME AestraCompressorMaterialLab COMMAND AestraCompressorMaterialLab)
set_tests_properties(AestraCompressorMaterialLab PROPERTIES LABELS "audio;plugins;comp;lab;contract:audio")

# Aestra Delay Upgrade Test
add_executable(AestraDelayUpgradeTest AestraAudio/AestraDelayUpgradeTest.cpp)
target_link_libraries(AestraDelayUpgradeTest PRIVATE AestraAudio)
target_include_directories(AestraDelayUpgradeTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraDelayUpgradeTest COMMAND AestraDelayUpgradeTest)
set_tests_properties(AestraDelayUpgradeTest PROPERTIES LABELS "audio;plugins;delay;upgrade;contract:audio")

add_executable(AestraDriftQualityTest AestraAudio/AestraDriftQualityTest.cpp)
target_link_libraries(AestraDriftQualityTest PRIVATE AestraAudio)
target_include_directories(AestraDriftQualityTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
)
add_test(NAME AestraDriftQualityTest COMMAND AestraDriftQualityTest)
set_tests_properties(AestraDriftQualityTest PROPERTIES LABELS "audio;plugins;drift;quality;contract:audio")

# Aestra Limit Test
add_executable(AestraLimitTest AestraAudio/AestraLimitTest.cpp)
target_link_libraries(AestraLimitTest PRIVATE AestraAudio)
target_include_directories(AestraLimitTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraLimitTest COMMAND AestraLimitTest)
set_tests_properties(AestraLimitTest PROPERTIES LABELS "audio;plugins;limiter;contract:audio")

# Aestra Sat Test
add_executable(AestraSatTest AestraAudio/AestraSatTest.cpp)
target_link_libraries(AestraSatTest PRIVATE AestraAudio)
target_include_directories(AestraSatTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraSatTest COMMAND AestraSatTest)
set_tests_properties(AestraSatTest PROPERTIES LABELS "audio;plugins;saturation;contract:audio")

# Aestra Filter plugin test.
add_executable(AestraFilterPluginTest AestraAudio/AestraFilterPluginTest.cpp)
target_link_libraries(AestraFilterPluginTest PRIVATE AestraAudio)
target_include_directories(AestraFilterPluginTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraFilterPluginTest COMMAND AestraFilterPluginTest)
set_tests_properties(AestraFilterPluginTest PROPERTIES LABELS "audio;plugins;filter;contract:audio")

# Aestra Filter multi-instance benchmark — build always, register only when
# experimental tests are enabled (never in the always-on CI tier).
add_executable(AestraFilterBench AestraAudio/AestraFilterBench.cpp)
target_link_libraries(AestraFilterBench PRIVATE AestraAudio)
target_include_directories(AestraFilterBench PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
if(AESTRA_ENABLE_EXPERIMENTAL_TESTS)
    add_test(NAME AestraFilterBench COMMAND AestraFilterBench)
    # No contract label. This case reports per-callback cost and asserts no
    # threshold, so it cannot fail on a regression — calling it
    # contract:realtime would claim a gate that does not exist.
    #
    # The exemption needs two independent keys: this role, and an exact-name
    # entry in Tests/policy/benchmark-allowlist.txt. Neither alone exempts a
    # case, so adding this label to a failing test buys nothing without a
    # separate change to the allowlist.
    set_tests_properties(AestraFilterBench PROPERTIES LABELS "audio;benchmark;experimental;role:benchmark")
else()
    message(STATUS "AestraFilterBench built but not registered (set AESTRA_ENABLE_EXPERIMENTAL_TESTS=ON to enable)")
endif()

# Aestra De-Esser: an s comes down, a vowel and a breath do not, at any level.
add_executable(AestraDeEsserTest AestraAudio/AestraDeEsserTest.cpp)
target_link_libraries(AestraDeEsserTest PRIVATE AestraAudio)
target_include_directories(AestraDeEsserTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraDeEsserTest COMMAND AestraDeEsserTest)
set_tests_properties(AestraDeEsserTest PROPERTIES LABELS "audio;plugins;deesser;contract:audio")

# Aestra OTT Test
add_executable(AestraOTTTest AestraAudio/AestraOTTTest.cpp)
target_link_libraries(AestraOTTTest PRIVATE AestraAudio)
target_include_directories(AestraOTTTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraOTTTest COMMAND AestraOTTTest)
set_tests_properties(AestraOTTTest PROPERTIES LABELS "audio;plugins;ott;contract:audio")

# Aestra LFO Test
add_executable(AestraLFOTest AestraAudio/AestraLFOTest.cpp)
target_link_libraries(AestraLFOTest PRIVATE AestraAudio)
target_include_directories(AestraLFOTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraLFOTest COMMAND AestraLFOTest)
set_tests_properties(AestraLFOTest PROPERTIES LABELS "audio;plugins;lfo;contract:audio")

# Plugin initialization contract — parameters must survive EffectChain::prepare()
# re-initialize (sample-rate/device changes), across every internal effect.
add_executable(PluginInitContractTest AestraAudio/PluginInitContractTest.cpp)
target_link_libraries(PluginInitContractTest PRIVATE AestraAudio)
target_include_directories(PluginInitContractTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME PluginInitContractTest COMMAND PluginInitContractTest)
set_tests_properties(PluginInitContractTest PROPERTIES LABELS "audio;plugins;lifecycle;contract:plugins")

# Missing-plugin state preservation (#647) — a plugin that cannot be
# instantiated must survive load/save instead of being silently erased.
add_executable(EffectChainMissingPluginTest AestraAudio/EffectChainMissingPluginTest.cpp)
target_link_libraries(EffectChainMissingPluginTest PRIVATE AestraAudio)
target_include_directories(EffectChainMissingPluginTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME EffectChainMissingPluginTest COMMAND EffectChainMissingPluginTest)
set_tests_properties(EffectChainMissingPluginTest PROPERTIES LABELS "audio;plugins;serialization;contract:durability")

# Crashed-plugin state preservation (#931) — a helper death between two saves
# must not erase the state the first save captured.
add_executable(EffectChainCrashedPluginStateTest AestraAudio/EffectChainCrashedPluginStateTest.cpp)
target_link_libraries(EffectChainCrashedPluginStateTest PRIVATE AestraAudio)
target_include_directories(EffectChainCrashedPluginStateTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME EffectChainCrashedPluginStateTest COMMAND EffectChainCrashedPluginStateTest)
set_tests_properties(EffectChainCrashedPluginStateTest PROPERTIES LABELS "audio;plugins;serialization;regression;contract:durability")

# The run loop bookkeeping behind plugin editors on Linux (V82-H3): fds and timers a VST3/CLAP editor asks the host for.
if(UNIX)
    add_executable(EditorLoopPumpTest AestraAudio/EditorLoopPumpTest.cpp)
    target_include_directories(EditorLoopPumpTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraAudio/include)
    add_test(NAME EditorLoopPumpTest COMMAND EditorLoopPumpTest)
    set_tests_properties(EditorLoopPumpTest PROPERTIES LABELS "audio;plugins;editor;regression;contract:plugins")
endif()

# The helper's hand-copied CLAP ABI against the SDK's own headers: a drift is a build failure here (V82-H1). Every
# platform: Windows' LLP64 is where unsigned long and pointer sizes part (V82-H8).
if(EXISTS ${CMAKE_SOURCE_DIR}/AestraAudio/External/clap/include/clap/clap.h)
    add_executable(ClapAbiMirrorLayoutTest AestraAudio/ClapAbiMirrorLayoutTest.cpp)
    target_include_directories(ClapAbiMirrorLayoutTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/src/Plugin
        ${CMAKE_SOURCE_DIR}/AestraAudio/External/clap/include)
    add_test(NAME ClapAbiMirrorLayoutTest COMMAND ClapAbiMirrorLayoutTest)
    set_tests_properties(ClapAbiMirrorLayoutTest PROPERTIES LABELS "audio;plugins;clap;regression;contract:plugins")
endif()

# A plugin that crashes while it is scanned does not take the app with it. Every system: Windows had no such protection.
if(TARGET AestraPluginHost)
    add_library(CrashingPluginFixture MODULE AestraAudio/fixtures/CrashingPlugin.cpp)
    add_executable(PluginScanCrashTest AestraAudio/PluginScanCrashTest.cpp)
    target_link_libraries(PluginScanCrashTest PRIVATE AestraAudioCore)
    target_include_directories(PluginScanCrashTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/src/Plugin
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include)
    # The same three files AestraAudio/CMakeLists.txt asks for before it gives the helper VST3.
    set(vst3sdk ${CMAKE_SOURCE_DIR}/AestraAudio/External/vst3sdk)
    if(EXISTS ${vst3sdk}/pluginterfaces/base/funknown.cpp AND EXISTS ${vst3sdk}/public.sdk/source/vst/hosting/module.cpp
       AND EXISTS ${vst3sdk}/base/source/fstring.cpp)
        target_compile_definitions(PluginScanCrashTest PRIVATE AESTRA_TEST_HAS_VST3)
    endif()
    add_dependencies(PluginScanCrashTest AestraPluginHost CrashingPluginFixture)
    add_test(NAME PluginScanCrashTest COMMAND PluginScanCrashTest $<TARGET_FILE:AestraPluginHost> $<TARGET_FILE:CrashingPluginFixture>)
    set_tests_properties(PluginScanCrashTest PROPERTIES TIMEOUT 120
        LABELS "audio;plugins;clap;vst3;regression;contract:plugins")
endif()

# The helper's SCANALL lists every plugin in a CLAP bundle (V82-H6); the fixture bundle holds three.
if(UNIX AND TARGET AestraPluginHost AND EXISTS ${CMAKE_SOURCE_DIR}/AestraAudio/External/clap/include/clap/clap.h)
    add_library(ClapMultiPluginFixture MODULE AestraAudio/fixtures/ClapMultiPlugin.cpp)
    target_include_directories(ClapMultiPluginFixture PRIVATE ${CMAKE_SOURCE_DIR}/AestraAudio/External/clap/include)
    set_target_properties(ClapMultiPluginFixture PROPERTIES PREFIX "" SUFFIX ".clap")
    add_executable(ClapScanAllTest AestraAudio/ClapScanAllTest.cpp)
    target_compile_definitions(ClapScanAllTest PRIVATE
        HELPER_PATH="$<TARGET_FILE:AestraPluginHost>"
        FIXTURE_PATH="$<TARGET_FILE:ClapMultiPluginFixture>")
    add_dependencies(ClapScanAllTest AestraPluginHost ClapMultiPluginFixture)
    add_test(NAME ClapScanAllTest COMMAND ClapScanAllTest)
    set_tests_properties(ClapScanAllTest PROPERTIES LABELS "audio;plugins;clap;regression;contract:plugins")

    # VST3 scanning happens in the helper so the app never keeps a scanned plugin mapped (SPEC-028 memory lever 2).
    add_executable(PluginScanProtocolTest AestraAudio/PluginScanProtocolTest.cpp)
    target_include_directories(PluginScanProtocolTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraAudio/include)
    target_compile_definitions(PluginScanProtocolTest PRIVATE HELPER_PATH="$<TARGET_FILE:AestraPluginHost>")
    add_dependencies(PluginScanProtocolTest AestraPluginHost)
    add_test(NAME PluginScanProtocolTest COMMAND PluginScanProtocolTest)
    set_tests_properties(PluginScanProtocolTest PROPERTIES LABELS "audio;plugins;vst3;regression;contract:plugins")
endif()

# The road a parameter value takes to a VST3 processor, and back from the plugin's own window (V82-H4/H5).
if(EXISTS ${CMAKE_SOURCE_DIR}/AestraAudio/External/vst3sdk/pluginterfaces/base/funknown.cpp)
    add_executable(Vst3ParamBridgeTest AestraAudio/Vst3ParamBridgeTest.cpp)
    target_link_libraries(Vst3ParamBridgeTest PRIVATE AestraAudioCore)
    target_include_directories(Vst3ParamBridgeTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/External/vst3sdk)
    add_test(NAME Vst3ParamBridgeTest COMMAND Vst3ParamBridgeTest)
    set_tests_properties(Vst3ParamBridgeTest PROPERTIES LABELS "audio;plugins;parameters;regression;contract:plugins")
endif()

# A plugin's own latency can change after it loads (V82-H2): the chain announces it so delay compensation is re-solved.
add_executable(EffectChainLatencyRefreshTest AestraAudio/EffectChainLatencyRefreshTest.cpp)
target_link_libraries(EffectChainLatencyRefreshTest PRIVATE AestraAudio)
target_include_directories(EffectChainLatencyRefreshTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME EffectChainLatencyRefreshTest COMMAND EffectChainLatencyRefreshTest)
set_tests_properties(EffectChainLatencyRefreshTest PROPERTIES LABELS "audio;plugins;pdc;regression;contract:plugins")

# Plugin-instance identity must survive chain reordering (#667) — automation
# addresses the instance a curve was drawn for, never the position it occupied.
add_executable(EffectChainInstanceIdentityTest AestraAudio/EffectChainInstanceIdentityTest.cpp)
target_link_libraries(EffectChainInstanceIdentityTest PRIVATE AestraAudio)
target_include_directories(EffectChainInstanceIdentityTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME EffectChainInstanceIdentityTest COMMAND EffectChainInstanceIdentityTest)
set_tests_properties(EffectChainInstanceIdentityTest PROPERTIES LABELS "audio;plugins;automation;regression;contract:plugins")

# FD-16: read-only automation presence aggregation (per-channel curve counts
# and target masks over playlist lanes). Unassigned mixerChannelId 0 matches
# nothing — zero is unassigned, never master.
add_executable(AutomationPresenceTest AestraAudio/AutomationPresenceTest.cpp)
target_link_libraries(AutomationPresenceTest PRIVATE AestraAudio)
target_include_directories(AutomationPresenceTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AutomationPresenceTest COMMAND AutomationPresenceTest)
set_tests_properties(AutomationPresenceTest PROPERTIES LABELS "audio;automation;mixer;contract:audio")

# FD-14 recovery regression: the loader's clear block must empty the track
# table (clearAllTracks) or every restored ownership entry collides with
# surviving default tracks and the migration doubles the table.
add_executable(TrackRestoreAfterClearTest AestraAudio/TrackRestoreAfterClearTest.cpp)
target_link_libraries(TrackRestoreAfterClearTest PRIVATE AestraAudio)
target_include_directories(TrackRestoreAfterClearTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME TrackRestoreAfterClearTest COMMAND TrackRestoreAfterClearTest)
set_tests_properties(TrackRestoreAfterClearTest PROPERTIES LABELS "audio;regression;contract:durability")

# File > New Project empties the whole project (units, patterns, tracks too),
# so a new project never inherits the last one's Arsenal rack or track table.
add_executable(NewProjectClearTest AestraAudio/NewProjectClearTest.cpp)
target_link_libraries(NewProjectClearTest PRIVATE AestraAudio)
target_include_directories(NewProjectClearTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME NewProjectClearTest COMMAND NewProjectClearTest)
set_tests_properties(NewProjectClearTest PROPERTIES LABELS "audio;regression;contract:durability")

# #747: varispeed tempo-fit math — span/rate relationship, varispeed clamp,
# input guards. Pitch-follows-tempo is definitional, not a defect.
add_executable(ClipFitToBarsTest AestraAudio/ClipFitToBarsTest.cpp)
target_link_libraries(ClipFitToBarsTest PRIVATE AestraAudio)
target_include_directories(ClipFitToBarsTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME ClipFitToBarsTest COMMAND ClipFitToBarsTest)
set_tests_properties(ClipFitToBarsTest PROPERTIES LABELS "audio;automation;contract:audio")

# Automation Identity Resolution Test (contract I2/I3/I8/I10)
add_executable(KnobAutomationTest AestraAudio/KnobAutomationTest.cpp)
target_link_libraries(KnobAutomationTest PRIVATE AestraAudio)
target_include_directories(KnobAutomationTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Tests
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME KnobAutomationTest COMMAND KnobAutomationTest)
set_tests_properties(KnobAutomationTest PROPERTIES LABELS "audio;automation;contract:audio")

add_executable(AutomationExportTest AestraAudio/AutomationExportTest.cpp)
target_link_libraries(AutomationExportTest PRIVATE AestraAudio)
target_include_directories(AutomationExportTest PRIVATE
    ${CMAKE_SOURCE_DIR}/Tests
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AutomationExportTest COMMAND AutomationExportTest)
set_tests_properties(AutomationExportTest PROPERTIES LABELS "audio;automation;offline;contract:audio")

add_executable(AutomationIdentityResolutionTest AestraAudio/AutomationIdentityResolutionTest.cpp)
target_link_libraries(AutomationIdentityResolutionTest PRIVATE AestraAudio)
target_include_directories(AutomationIdentityResolutionTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AutomationIdentityResolutionTest COMMAND AutomationIdentityResolutionTest)
set_tests_properties(AutomationIdentityResolutionTest PROPERTIES LABELS "audio;automation;contract:audio")

# Master strip is a plugin host like any other channel (triage 2026-08-14):
# processing on the summed master buffer + save/load roundtrip + old-project
# compatibility.
add_executable(MasterEffectChainTest
    AestraAudio/MasterEffectChainTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
)
target_link_libraries(MasterEffectChainTest PRIVATE AestraAudio)
target_include_directories(MasterEffectChainTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
    ${CMAKE_SOURCE_DIR}/Source
    ${CMAKE_SOURCE_DIR}/Tests
)
add_test(NAME MasterEffectChainTest COMMAND MasterEffectChainTest)
set_tests_properties(MasterEffectChainTest PROPERTIES LABELS "audio;plugins;mixer;regression;persistence;contract:plugins")

# Registry-driven conformance sweep — one contract, every built-in plugin. The
# sweep reads InternalPluginRegistry, so a plugin gets its generic contract
# coverage by being registered, with no test code of its own. This is the
# family-wide sweep that PluginInitContractTest hand-lists (and therefore
# silently skips EQ, Transient and the sampler for).
add_executable(PluginConformanceSweepTest AestraAudio/PluginConformanceSweepTest.cpp)
target_link_libraries(PluginConformanceSweepTest PRIVATE AestraAudio)
target_include_directories(PluginConformanceSweepTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME PluginConformanceSweepTest COMMAND PluginConformanceSweepTest)
set_tests_properties(PluginConformanceSweepTest PROPERTIES LABELS "audio;plugins;registry;conformance;contract:plugins" TIMEOUT 300)

# The base class must not change a byte of any plugin's saved state: every
# built-in shipped {magic, version, params[count]}, and a migrated plugin has
# to produce the identical blob or every saved project breaks (AGENTS.md, Project persistence).
add_executable(InternalPluginBaseBlobTest AestraAudio/InternalPluginBaseBlobTest.cpp)
target_link_libraries(InternalPluginBaseBlobTest PRIVATE AestraAudio)
target_include_directories(InternalPluginBaseBlobTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME InternalPluginBaseBlobTest COMMAND InternalPluginBaseBlobTest)
set_tests_properties(InternalPluginBaseBlobTest PROPERTIES LABELS "audio;plugins;serialization;contract:durability" TIMEOUT 120)

# A plugin that IS installed but rejects its own saved state must be reported
# (#1014). This is the mirror of EffectChainMissingPluginTest: that one depends
# on NO plugin resolving so it can drive the placeholder path, and this one needs
# a REAL built-in so it can drive the installed-but-rejecting path. The two
# failure modes look identical from the outside and are not the same event —
# the first loses nothing, the second loses the user's settings.
add_executable(EffectChainUnreadablePluginStateTest
    AestraAudio/EffectChainUnreadablePluginStateTest.cpp
)
target_link_libraries(EffectChainUnreadablePluginStateTest PRIVATE AestraAudio)
target_include_directories(EffectChainUnreadablePluginStateTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME EffectChainUnreadablePluginStateTest COMMAND EffectChainUnreadablePluginStateTest)
set_tests_properties(EffectChainUnreadablePluginStateTest PROPERTIES
    LABELS "audio;plugins;persistence;regression;contract:durability"
    TIMEOUT 120)

# #1015 — the state-load policy is two decisions, not one. An out-of-range
# value clamps (ambiguous: it may be a legitimate value from a build whose range
# was wider, and nothing forces a range change to bump kStateVersion); a
# non-finite value rejects the whole blob (unambiguous corruption). One test file
# pins both, because the damaging regression is one half drifting into the other
# -- NaN clamped into range is a plausible number nobody chose.
add_executable(InternalPluginBaseStatePolicyTest
    AestraAudio/InternalPluginBaseStatePolicyTest.cpp
)
target_link_libraries(InternalPluginBaseStatePolicyTest PRIVATE AestraAudio)
target_include_directories(InternalPluginBaseStatePolicyTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME InternalPluginBaseStatePolicyTest COMMAND InternalPluginBaseStatePolicyTest)
set_tests_properties(InternalPluginBaseStatePolicyTest PROPERTIES
    LABELS "audio;plugins;serialization;contract:durability"
    TIMEOUT 120)

# The oversampler FIR was rewritten to sum with SSE2 instead of a serial
# accumulator chain. The kernel did not change, only the order of the sums —
# so the test carries its own copy of the original scalar implementation and
# compares the two sample by sample, plus the round-trip error figure the
# kernel was designed for.
add_executable(OversamplerParityTest
    AestraAudio/OversamplerParityTest.cpp
)
target_link_libraries(OversamplerParityTest PRIVATE AestraAudio)
target_include_directories(OversamplerParityTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/DSP
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME OversamplerParityTest COMMAND OversamplerParityTest)
set_tests_properties(OversamplerParityTest PROPERTIES
    LABELS "audio;dsp;oversampling;regression;contract:audio"
    TIMEOUT 120)

# The true-peak meter's polyphase coefficients are stored transposed now, so
# one 4-wide accumulator holds all four phase sums at once. The tap order is
# unchanged, so the peaks must come out BIT-IDENTICAL -- this test holds a
# copy of the original scalar implementation and compares them exactly.
add_executable(TruePeakMeterParityTest
    AestraAudio/TruePeakMeterParityTest.cpp
)
target_link_libraries(TruePeakMeterParityTest PRIVATE AestraAudio)
target_include_directories(TruePeakMeterParityTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/DSP
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME TruePeakMeterParityTest COMMAND TruePeakMeterParityTest)
set_tests_properties(TruePeakMeterParityTest PROPERTIES
    LABELS "audio;dsp;meters;regression;contract:audio"
    TIMEOUT 120)


# The rough one: every plugin installed here, treated badly (PluginBreakTest.cpp). Run by hand, and on Windows by
# .github/workflows/windows-real-plugins.yml.
if(TARGET AestraPluginHost)
    add_executable(AestraPluginBreakTest Integration/PluginBreakTest.cpp)
    target_link_libraries(AestraPluginBreakTest PRIVATE AestraAudio)
    target_include_directories(AestraPluginBreakTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    target_compile_definitions(AestraPluginBreakTest PRIVATE HELPER_PATH="$<TARGET_FILE:AestraPluginHost>")
    add_dependencies(AestraPluginBreakTest AestraPluginHost)
endif()

# The plugin compatibility set through the sandbox: load, sound, state, editor (V82-H7, FD-04).
# Needs the set installed, so it only joins ctest when asked; run it directly otherwise:
#   build/Tests/AestraPluginCompatTest report.md
if(UNIX AND TARGET AestraPluginHost)
    add_executable(AestraPluginCompatTest Integration/PluginCompatTest.cpp)
    target_link_libraries(AestraPluginCompatTest PRIVATE AestraAudio)
    target_include_directories(AestraPluginCompatTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    target_compile_definitions(AestraPluginCompatTest PRIVATE HELPER_PATH="$<TARGET_FILE:AestraPluginHost>")
    add_dependencies(AestraPluginCompatTest AestraPluginHost)
    option(AESTRA_PLUGIN_COMPAT_TESTS "Run the third-party plugin compatibility set under ctest" OFF)
    if(AESTRA_PLUGIN_COMPAT_TESTS)
        add_test(NAME AestraPluginCompatTest COMMAND AestraPluginCompatTest)
        set_tests_properties(AestraPluginCompatTest PROPERTIES LABELS "plugins;compat;runtime;contract:plugins" TIMEOUT 900)
    endif()
endif()

# A CLAP plugin's parameters through the sandbox with VST3 built in too, and a blocking scan after a cancel (V82-H7).
# Every platform: on Windows it is the proof a CLAP DLL loads through the helper (V82-H8).
if(TARGET AestraPluginHost AND EXISTS ${CMAKE_SOURCE_DIR}/AestraAudio/External/clap/include/clap/clap.h)
    add_library(ClapGainFixture MODULE AestraAudio/fixtures/ClapGainPlugin.cpp)
    target_include_directories(ClapGainFixture PRIVATE ${CMAKE_SOURCE_DIR}/AestraAudio/External/clap/include)
    set_target_properties(ClapGainFixture PROPERTIES PREFIX "" SUFFIX ".clap"
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/fixtures/clap-gain)
    add_executable(ClapSandboxParamsTest AestraAudio/ClapSandboxParamsTest.cpp)
    target_link_libraries(ClapSandboxParamsTest PRIVATE AestraAudio)
    target_include_directories(ClapSandboxParamsTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    target_compile_definitions(ClapSandboxParamsTest PRIVATE
        HELPER_PATH="$<TARGET_FILE:AestraPluginHost>"
        FIXTURE_PATH="$<TARGET_FILE:ClapGainFixture>")
    add_dependencies(ClapSandboxParamsTest AestraPluginHost ClapGainFixture)
    add_test(NAME ClapSandboxParamsTest COMMAND ClapSandboxParamsTest)
    set_tests_properties(ClapSandboxParamsTest PROPERTIES LABELS "audio;plugins;clap;parameters;regression;contract:plugins")
    add_executable(ClapSaveWhilePlayingTest AestraAudio/ClapSaveWhilePlayingTest.cpp)
    target_link_libraries(ClapSaveWhilePlayingTest PRIVATE AestraAudio)
    target_include_directories(ClapSaveWhilePlayingTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    target_compile_definitions(ClapSaveWhilePlayingTest PRIVATE
        AESTRA_ENABLE_TEST_HOOKS
        HELPER_PATH="$<TARGET_FILE:AestraPluginHost>"
        FIXTURE_PATH="$<TARGET_FILE:ClapGainFixture>")
    add_dependencies(ClapSaveWhilePlayingTest AestraPluginHost ClapGainFixture)
    add_test(NAME ClapSaveWhilePlayingTest COMMAND ClapSaveWhilePlayingTest)
    set_tests_properties(ClapSaveWhilePlayingTest PROPERTIES TIMEOUT 60 LABELS "audio;plugins;clap;parameters;regression;contract:plugins")
    # What the user changes in a plugin's own window marks the song changed (AUD-08)
    add_executable(PluginWindowEditsTest AestraAudio/PluginWindowEditsTest.cpp)
    target_link_libraries(PluginWindowEditsTest PRIVATE AestraAudio)
    target_include_directories(PluginWindowEditsTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    target_compile_definitions(PluginWindowEditsTest PRIVATE
        AESTRA_ENABLE_TEST_HOOKS
        HELPER_PATH="$<TARGET_FILE:AestraPluginHost>"
        FIXTURE_PATH="$<TARGET_FILE:ClapGainFixture>")
    add_dependencies(PluginWindowEditsTest AestraPluginHost ClapGainFixture)
    add_test(NAME PluginWindowEditsTest COMMAND PluginWindowEditsTest)
    set_tests_properties(PluginWindowEditsTest PROPERTIES TIMEOUT 60 LABELS "audio;plugins;clap;parameters;regression;contract:durability")
endif()

# Aestra Comp external sidechain (Sidechain param; key on channels 3-4)
add_executable(AestraCompSidechainTest AestraAudio/AestraCompSidechainTest.cpp)
target_link_libraries(AestraCompSidechainTest PRIVATE AestraAudio)
target_include_directories(AestraCompSidechainTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME AestraCompSidechainTest COMMAND AestraCompSidechainTest)
set_tests_properties(AestraCompSidechainTest PROPERTIES LABELS "audio;plugins;comp;sidechain;contract:audio")

# Does a sandboxed plugin delay audio by exactly what it reports to PDC? Needs installed plugins; run directly:
#   build/Tests/AestraSandboxLatencyProbe [callbackFrames]
if(UNIX AND TARGET AestraPluginHost)
    add_executable(AestraSandboxLatencyProbe Integration/SandboxLatencyProbe.cpp)
    target_link_libraries(AestraSandboxLatencyProbe PRIVATE AestraAudio)
    target_include_directories(AestraSandboxLatencyProbe PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include
    )
    target_compile_definitions(AestraSandboxLatencyProbe PRIVATE HELPER_PATH="$<TARGET_FILE:AestraPluginHost>")
    add_dependencies(AestraSandboxLatencyProbe AestraPluginHost)
endif()

# The block oversampler runs DSP::Oversampler's kernels over a whole block so
# the compiler can vectorise across samples (AestraSat uses it). The test holds
# it to the per-sample oversampler sample by sample, at every block size, plus
# the latency and reset contracts.
add_executable(OversamplerBlockTest
    AestraAudio/OversamplerBlockTest.cpp
)
target_link_libraries(OversamplerBlockTest PRIVATE AestraAudio)
target_include_directories(OversamplerBlockTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/DSP
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME OversamplerBlockTest COMMAND OversamplerBlockTest)
set_tests_properties(OversamplerBlockTest PROPERTIES
    LABELS "audio;dsp;oversampling;regression;contract:audio"
    TIMEOUT 120)

# CompRangesTest: comping (SPEC-022) slice 1, the comp model and the clips it plays.
add_executable(CompRangesTest
    AestraAudio/CompRangesTest.cpp
)
target_link_libraries(CompRangesTest PRIVATE AestraAudio)
target_include_directories(CompRangesTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME CompRangesTest COMMAND CompRangesTest)
set_tests_properties(CompRangesTest PROPERTIES
    LABELS "audio;comping;regression;contract:audio"
    TIMEOUT 120)

# SetCompRangeCommandTest: comping (SPEC-022 CT-2), a swipe is one undoable step.
add_executable(SetCompRangeCommandTest
    AestraAudio/SetCompRangeCommandTest.cpp
)
target_link_libraries(SetCompRangeCommandTest PRIVATE AestraAudio)
target_include_directories(SetCompRangeCommandTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Commands
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME SetCompRangeCommandTest COMMAND SetCompRangeCommandTest)
set_tests_properties(SetCompRangeCommandTest PROPERTIES
    LABELS "audio;comping;command;regression;contract:audio"
    TIMEOUT 120)

# CompProjectRoundTripTest: a comp survives save and load (SPEC-022 CT-2).
add_executable(CompProjectRoundTripTest
    Integration/CompProjectRoundTripTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
)
target_link_libraries(CompProjectRoundTripTest PRIVATE AestraAudio)
target_include_directories(CompProjectRoundTripTest PRIVATE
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
add_test(NAME CompProjectRoundTripTest COMMAND CompProjectRoundTripTest)
set_tests_properties(CompProjectRoundTripTest PROPERTIES
    LABELS "integration;serialization;comping;contract:durability"
    TIMEOUT 120)

# CompDeleteLaneTest: deleting a take or the master keeps the comp true (SPEC-022).
add_executable(CompDeleteLaneTest
    AestraAudio/CompDeleteLaneTest.cpp
)
target_link_libraries(CompDeleteLaneTest PRIVATE AestraAudio)
target_include_directories(CompDeleteLaneTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Commands
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME CompDeleteLaneTest COMMAND CompDeleteLaneTest)
set_tests_properties(CompDeleteLaneTest PROPERTIES
    LABELS "audio;comping;lanes;command;regression;contract:audio"
    TIMEOUT 120)

# CompClipLaneMoveTest: a take moved between lanes keeps the comp playing it (SPEC-022, FD-70/FD-71).
add_executable(CompClipLaneMoveTest
    AestraAudio/CompClipLaneMoveTest.cpp
)
target_link_libraries(CompClipLaneMoveTest PRIVATE AestraAudio)
target_include_directories(CompClipLaneMoveTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Commands
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME CompClipLaneMoveTest COMMAND CompClipLaneMoveTest)
set_tests_properties(CompClipLaneMoveTest PROPERTIES
    LABELS "audio;comping;lanes;clip;regression;contract:audio"
    TIMEOUT 120)

# PresetProjectRoundTripTest: "This project only" presets survive save and load (V83-S2, FD-72).
add_executable(PresetProjectRoundTripTest
    Integration/PresetProjectRoundTripTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
)
target_link_libraries(PresetProjectRoundTripTest PRIVATE AestraAudio)
target_include_directories(PresetProjectRoundTripTest PRIVATE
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
add_test(NAME PresetProjectRoundTripTest COMMAND PresetProjectRoundTripTest)
set_tests_properties(PresetProjectRoundTripTest PROPERTIES
    LABELS "integration;serialization;presets;contract:durability"
    TIMEOUT 120)

# ProjectIdentityTest: a project's lasting id survives save and load and follows the save rules (albums, FD-109).
add_executable(ProjectIdentityTest
    Integration/ProjectIdentityTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
)
target_link_libraries(ProjectIdentityTest PRIVATE AestraAudio)
target_include_directories(ProjectIdentityTest PRIVATE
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
add_test(NAME ProjectIdentityTest COMMAND ProjectIdentityTest)
set_tests_properties(ProjectIdentityTest PROPERTIES
    LABELS "integration;serialization;albums;contract:durability"
    TIMEOUT 120)

# MarkerModelTest: markers (song sections) stay ordered, id-stable and bounded.
add_executable(MarkerModelTest
    AestraAudio/MarkerModelTest.cpp
)
target_link_libraries(MarkerModelTest PRIVATE AestraAudio)
target_include_directories(MarkerModelTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME MarkerModelTest COMMAND MarkerModelTest)
set_tests_properties(MarkerModelTest PROPERTIES
    LABELS "audio;markers;regression;contract:audio"
    TIMEOUT 120)

# MarkerCommandTest: add/delete/rename are one undoable step each, and undo keeps the marker id.
add_executable(MarkerCommandTest
    AestraAudio/MarkerCommandTest.cpp
)
target_link_libraries(MarkerCommandTest PRIVATE AestraAudio)
target_include_directories(MarkerCommandTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Commands
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Playback
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/DSP
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME MarkerCommandTest COMMAND MarkerCommandTest)
set_tests_properties(MarkerCommandTest PROPERTIES
    LABELS "audio;markers;command;regression;contract:audio"
    TIMEOUT 120)

# MarkerRoundTripTest: markers survive save/load; a project without them loads without them; damaged entries skip.
add_executable(MarkerRoundTripTest
    Integration/MarkerRoundTripTest.cpp
    ${CMAKE_SOURCE_DIR}/Source/Core/ProjectSerializer.cpp
)
target_link_libraries(MarkerRoundTripTest PRIVATE AestraAudio)
target_include_directories(MarkerRoundTripTest PRIVATE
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
add_test(NAME MarkerRoundTripTest COMMAND MarkerRoundTripTest)
set_tests_properties(MarkerRoundTripTest PROPERTIES
    LABELS "integration;serialization;markers;contract:durability"
    TIMEOUT 120)

# The helper answers an audio block while its main thread is busy with the editor: a late block plays dry, a click.
add_executable(SandboxAudioThreadTest AestraAudio/SandboxAudioThreadTest.cpp)
target_include_directories(SandboxAudioThreadTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include)
target_compile_definitions(SandboxAudioThreadTest PRIVATE AESTRA_ENABLE_TEST_HOOKS)
target_link_libraries(SandboxAudioThreadTest PRIVATE AestraAudio)
add_dependencies(SandboxAudioThreadTest AestraPluginHost) # the test drives the real helper
add_test(NAME SandboxAudioThreadTest COMMAND SandboxAudioThreadTest $<TARGET_FILE:AestraPluginHost>)
set_tests_properties(SandboxAudioThreadTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60
    LABELS "audio;plugins;rt-safety;regression;contract:plugins")

# The hand-over between the helper's pipe thread and its main thread keeps one-command-at-a-time order.
add_executable(HelperCommandMailboxTest AestraAudio/HelperCommandMailboxTest.cpp)
target_include_directories(HelperCommandMailboxTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraAudio/src)
target_link_libraries(HelperCommandMailboxTest PRIVATE Threads::Threads)
add_test(NAME HelperCommandMailboxTest COMMAND HelperCommandMailboxTest)
set_tests_properties(HelperCommandMailboxTest PROPERTIES TIMEOUT 30 LABELS "audio;plugins;threading;regression;contract:plugins")

# The helper exits when told to: EXIT used to leave main() under a waiting pipe thread, and the process never ended.
if(UNIX AND TARGET AestraPluginHost)
    add_executable(SandboxHelperExitTest AestraAudio/SandboxHelperExitTest.cpp)
    target_compile_definitions(SandboxHelperExitTest PRIVATE HELPER_PATH="$<TARGET_FILE:AestraPluginHost>")
    add_dependencies(SandboxHelperExitTest AestraPluginHost)
    add_test(NAME SandboxHelperExitTest COMMAND SandboxHelperExitTest)
    set_tests_properties(SandboxHelperExitTest PROPERTIES TIMEOUT 120 LABELS "audio;plugins;regression;contract:plugins")
endif()

# The helper's audio thread runs at real-time priority where RLIMIT_RTPRIO allows it (the app's worker already does).
if(UNIX AND NOT APPLE AND TARGET AestraPluginHost)
    add_executable(SandboxHelperPriorityTest AestraAudio/SandboxHelperPriorityTest.cpp)
    target_compile_definitions(SandboxHelperPriorityTest PRIVATE HELPER_PATH="$<TARGET_FILE:AestraPluginHost>")
    add_dependencies(SandboxHelperPriorityTest AestraPluginHost)
    add_test(NAME SandboxHelperPriorityTest COMMAND SandboxHelperPriorityTest)
    set_tests_properties(SandboxHelperPriorityTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60
        LABELS "audio;plugins;rt-safety;regression;contract:plugins")
endif()

# The scanned-plugin catalog is a snapshot, not a reference into the scanner (CodeRabbit on #1493). Runs on every
# platform: the contract is the return type, and the scan itself touches no disk.
add_executable(PluginScannerSnapshotTest AestraAudio/PluginScannerSnapshotTest.cpp)
target_link_libraries(PluginScannerSnapshotTest PRIVATE AestraAudioCore)
target_include_directories(PluginScannerSnapshotTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME PluginScannerSnapshotTest COMMAND PluginScannerSnapshotTest)
set_tests_properties(PluginScannerSnapshotTest PROPERTIES LABELS "audio;plugin;threading;contract:security")

# A VST3 bundle is one plugin, though the file inside it ends in .vst3 as well on Windows.
add_executable(PluginScanBundleTest AestraAudio/PluginScanBundleTest.cpp)
target_link_libraries(PluginScanBundleTest PRIVATE AestraAudioCore)
target_include_directories(PluginScanBundleTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
)
add_test(NAME PluginScanBundleTest COMMAND PluginScanBundleTest)
set_tests_properties(PluginScanBundleTest PROPERTIES LABELS "audio;plugins;vst3;regression;contract:plugins")

# The first-load prompt's message wrapping: a path longer than a line is split to fit, never drawn past the edge,
# and never cut inside a UTF-8 character (CodeRabbit on #1493). Header-only, no UI libraries.
add_executable(ConfirmationDialogWrapTest AestraUI/ConfirmationDialogWrapTest.cpp)
target_include_directories(ConfirmationDialogWrapTest PRIVATE ${CMAKE_SOURCE_DIR}/Source/Settings)
add_test(NAME ConfirmationDialogWrapTest COMMAND ConfirmationDialogWrapTest)
set_tests_properties(ConfirmationDialogWrapTest PROPERTIES LABELS "unit;dialog;plugin;contract:security")
# A double-click on a knob of one of Aestra's own plugins resets it to the plugin's default (nine editors share the helper).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(KnobDoubleClickResetTest AestraUI_Core AestraUI_Platform)
    add_executable(KnobDoubleClickResetTest AestraUI/KnobDoubleClickResetTest.cpp)
    target_link_libraries(KnobDoubleClickResetTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(KnobDoubleClickResetTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include)
    add_test(NAME KnobDoubleClickResetTest COMMAND KnobDoubleClickResetTest)
    set_tests_properties(KnobDoubleClickResetTest PROPERTIES LABELS "unit;ui;plugin;regression;contract:plugins" TIMEOUT 30)
endif()

# The bridge sets NUIMouseEvent::doubleClick (nothing ever did), so flag-only controls such as plugin knobs can reset on double-click.
add_executable(PressPairerTest AestraUI/PressPairerTest.cpp)
add_test(NAME PressPairerTest COMMAND PressPairerTest)
set_tests_properties(PressPairerTest PROPERTIES LABELS "unit;ui;input;regression;contract:plugins" TIMEOUT 30)

# deactivate() then activate() (a double stop's EffectChain::reset) leaves a sandboxed CLAP plugin working, not crashed.
add_executable(SandboxReactivateTest AestraAudio/SandboxReactivateTest.cpp)
target_include_directories(SandboxReactivateTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include)
target_compile_definitions(SandboxReactivateTest PRIVATE AESTRA_ENABLE_TEST_HOOKS)
target_link_libraries(SandboxReactivateTest PRIVATE AestraAudio)
add_test(NAME SandboxReactivateTest COMMAND SandboxReactivateTest $<TARGET_FILE:AestraPluginHost>)
# 39 to 56 s on the Windows runner, so 60 cut a healthy run off.
set_tests_properties(SandboxReactivateTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180
    LABELS "audio;plugins;regression;contract:plugins")

# A plugin that prints text to standard output does not break its conversation with the app.
add_executable(SandboxPrintingPluginTest AestraAudio/SandboxPrintingPluginTest.cpp)
target_include_directories(SandboxPrintingPluginTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include)
target_compile_definitions(SandboxPrintingPluginTest PRIVATE AESTRA_ENABLE_TEST_HOOKS)
target_link_libraries(SandboxPrintingPluginTest PRIVATE AestraAudio)
add_test(NAME SandboxPrintingPluginTest COMMAND SandboxPrintingPluginTest $<TARGET_FILE:AestraPluginHost>)
set_tests_properties(SandboxPrintingPluginTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60
    LABELS "audio;plugins;regression;contract:plugins")

# After a CLAP plugin loads state the helper reactivates it: the Riverflux plugins crash on the next block otherwise.
add_executable(ClapReactivateTest AestraAudio/ClapReactivateTest.cpp)
target_include_directories(ClapReactivateTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraAudio/include ${CMAKE_SOURCE_DIR}/AestraAudio/src)
add_test(NAME ClapReactivateTest COMMAND ClapReactivateTest)
set_tests_properties(ClapReactivateTest PROPERTIES LABELS "audio;plugins;regression;contract:plugins" TIMEOUT 30)

# The generic plugin editor uses the same two-row header as every other plugin window (founder report: RF-480R RVRB).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(GenericPluginEditorHeaderTest AestraUI_Core AestraUI_Platform)
    add_executable(GenericPluginEditorHeaderTest AestraUI/GenericPluginEditorHeaderTest.cpp)
    target_link_libraries(GenericPluginEditorHeaderTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(GenericPluginEditorHeaderTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraUI
        ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
        ${CMAKE_SOURCE_DIR}/AestraCore/include)
    add_test(NAME GenericPluginEditorHeaderTest COMMAND GenericPluginEditorHeaderTest)
    set_tests_properties(GenericPluginEditorHeaderTest PROPERTIES LABELS "unit;ui;plugin;regression;contract:plugins" TIMEOUT 30)
endif()

# The pointer leaving an embedded plugin editor hands keyboard focus back to Aestra, so Space plays again.
add_executable(PluginFocusReturnTest AestraUI/PluginFocusReturnTest.cpp)
add_test(NAME PluginFocusReturnTest COMMAND PluginFocusReturnTest)
set_tests_properties(PluginFocusReturnTest PROPERTIES LABELS "unit;plugin;input;regression;contract:plugins" TIMEOUT 30)

# CLAP editor resize follows the negotiation (adjust_size, set_size with that size, window takes it): RF-16VU did not resize.
add_executable(ClapGuiResizeTest AestraAudio/ClapGuiResizeTest.cpp)
target_include_directories(ClapGuiResizeTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraAudio/include ${CMAKE_SOURCE_DIR}/AestraAudio/src)
add_test(NAME ClapGuiResizeTest COMMAND ClapGuiResizeTest)
set_tests_properties(ClapGuiResizeTest PROPERTIES LABELS "audio;plugins;editor;regression;contract:plugins" TIMEOUT 30)

# The sandbox helper's standalone editor window carries a WM class and a dialog type, so tiling compositors float it.
add_executable(EditorWindowIdentityTest AestraAudio/EditorWindowIdentityTest.cpp)
target_include_directories(EditorWindowIdentityTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraAudio/include)
add_test(NAME EditorWindowIdentityTest COMMAND EditorWindowIdentityTest)
set_tests_properties(EditorWindowIdentityTest PROPERTIES LABELS "audio;plugins;editor;regression;contract:plugins" TIMEOUT 30)

# A plugin editor's own window is hidden while another panel sits on top of it (it is an X window, so it always paints over Aestra).
if(AESTRA_ENABLE_UI)
    aestra_require_ui_targets(NativeWindowOcclusionTest AestraUI_Core AestraUI_Platform)
    add_executable(NativeWindowOcclusionTest AestraUI/NativeWindowOcclusionTest.cpp)
    target_link_libraries(NativeWindowOcclusionTest PRIVATE AestraUI_Core AestraUI_Platform AestraAudio)
    target_include_directories(NativeWindowOcclusionTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraUI ${CMAKE_SOURCE_DIR}/AestraUI/Widgets
        ${CMAKE_SOURCE_DIR}/AestraAudio/include ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin ${CMAKE_SOURCE_DIR}/AestraCore/include)
    add_test(NAME NativeWindowOcclusionTest COMMAND NativeWindowOcclusionTest)
    set_tests_properties(NativeWindowOcclusionTest PROPERTIES LABELS "unit;ui;plugin;regression;contract:plugins" TIMEOUT 30)
endif()

# An offline render (bounce, freeze, export) through a sandboxed plugin is exact: the plugin waits for the helper instead of dropping blocks.
add_executable(SandboxOfflineRenderTest AestraAudio/SandboxOfflineRenderTest.cpp)
target_include_directories(SandboxOfflineRenderTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include)
target_compile_definitions(SandboxOfflineRenderTest PRIVATE AESTRA_ENABLE_TEST_HOOKS)
target_link_libraries(SandboxOfflineRenderTest PRIVATE AestraAudio)
add_test(NAME SandboxOfflineRenderTest COMMAND SandboxOfflineRenderTest $<TARGET_FILE:AestraPluginHost>)
set_tests_properties(SandboxOfflineRenderTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120
    LABELS "audio;plugins;regression;contract:plugins")

# A plugin that takes long to restore its sound (a sampler reading samples) neither freezes the app nor loses that sound.
add_executable(SandboxSlowRestoreTest AestraAudio/SandboxSlowRestoreTest.cpp)
target_include_directories(SandboxSlowRestoreTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include)
target_compile_definitions(SandboxSlowRestoreTest PRIVATE AESTRA_ENABLE_TEST_HOOKS)
target_link_libraries(SandboxSlowRestoreTest PRIVATE AestraAudio)
add_dependencies(SandboxSlowRestoreTest AestraPluginHost) # the test drives the real helper
add_test(NAME SandboxSlowRestoreTest COMMAND SandboxSlowRestoreTest $<TARGET_FILE:AestraPluginHost>)
set_tests_properties(SandboxSlowRestoreTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 90
    LABELS "audio;plugins;regression;contract:plugins")

# A plugin that stopped working is noticed while nothing plays, and Restart brings it back as the user had it.
add_executable(PluginRestartTest AestraAudio/PluginRestartTest.cpp)
target_include_directories(PluginRestartTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include)
target_compile_definitions(PluginRestartTest PRIVATE AESTRA_ENABLE_TEST_HOOKS)
target_link_libraries(PluginRestartTest PRIVATE AestraAudio)
add_dependencies(PluginRestartTest AestraPluginHost) # the test drives the real helper
add_test(NAME PluginRestartTest COMMAND PluginRestartTest $<TARGET_FILE:AestraPluginHost>)
set_tests_properties(PluginRestartTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60
    LABELS "audio;plugins;regression;contract:plugins")

# A slow plugin's reply is read as soon as the helper sends it, not a Windows timer tick later (#1597).
add_executable(SandboxReplyWakeTest AestraAudio/SandboxReplyWakeTest.cpp)
target_include_directories(SandboxReplyWakeTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include)
target_compile_definitions(SandboxReplyWakeTest PRIVATE AESTRA_ENABLE_TEST_HOOKS)
target_link_libraries(SandboxReplyWakeTest PRIVATE AestraAudio)
add_dependencies(SandboxReplyWakeTest AestraPluginHost) # the test drives the real helper
add_test(NAME SandboxReplyWakeTest COMMAND SandboxReplyWakeTest $<TARGET_FILE:AestraPluginHost>)
set_tests_properties(SandboxReplyWakeTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60
    LABELS "audio;plugins;rt-safety;regression;contract:plugins")

# Preparing an already-active CLAP plugin deactivates it first (the exporter's sample-rate change re-inits every plugin).
add_executable(ClapInitTwiceTest AestraAudio/ClapInitTwiceTest.cpp)
target_include_directories(ClapInitTwiceTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraCore/include ${CMAKE_SOURCE_DIR}/AestraAudio/include ${CMAKE_SOURCE_DIR}/AestraAudio/src ${CMAKE_SOURCE_DIR}/AestraAudio/src/Plugin)
add_test(NAME ClapInitTwiceTest COMMAND ClapInitTwiceTest)
set_tests_properties(ClapInitTwiceTest PROPERTIES LABELS "audio;plugins;regression;contract:plugins" TIMEOUT 30)

# A real plugin sounds the same live before and after a render, and after being prepared again (needs AESTRA_STRESS_PLUGIN).
add_executable(SandboxRenderBoundaryRealPluginTest AestraAudio/SandboxRenderBoundaryRealPluginTest.cpp)
target_include_directories(SandboxRenderBoundaryRealPluginTest PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
    ${CMAKE_SOURCE_DIR}/AestraCore/include)
target_link_libraries(SandboxRenderBoundaryRealPluginTest PRIVATE AestraAudio)
add_test(NAME SandboxRenderBoundaryRealPluginTest COMMAND SandboxRenderBoundaryRealPluginTest $<TARGET_FILE:AestraPluginHost>)
set_tests_properties(SandboxRenderBoundaryRealPluginTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120
    LABELS "audio;plugins;regression;contract:plugins")

# A note a synth's own window started from the computer keyboard ends once every key is up.
add_executable(TypedNoteGuardTest AestraAudio/TypedNoteGuardTest.cpp)
target_include_directories(TypedNoteGuardTest PRIVATE ${CMAKE_SOURCE_DIR}/AestraAudio/src/Plugin)
add_test(NAME TypedNoteGuardTest COMMAND TypedNoteGuardTest)
set_tests_properties(TypedNoteGuardTest PROPERTIES LABELS "unit;plugins;regression;contract:plugins" TIMEOUT 30)

# A real instrument lets go of a held note at Stop. Same two variables; skips without them.
add_executable(SandboxStopEndsNotesTest AestraAudio/SandboxStopEndsNotesTest.cpp)
target_link_libraries(SandboxStopEndsNotesTest PRIVATE AestraAudio)
add_dependencies(SandboxStopEndsNotesTest AestraPluginHost) # the test drives the real helper
add_test(NAME SandboxStopEndsNotesTest COMMAND SandboxStopEndsNotesTest $<TARGET_FILE:AestraPluginHost>)
set_tests_properties(SandboxStopEndsNotesTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60
    LABELS "audio;plugins;regression;contract:plugins")

# An instrument that is playing keeps its editor and survives a save, over and over. Needs a real plugin and an X server:
# it runs only when AESTRA_STRESS_PLUGIN and AESTRA_STRESS_PLUGIN_ID are set, and skips otherwise.
if(UNIX AND NOT APPLE AND TARGET AestraPluginHost)
    find_package(X11)
    if(X11_FOUND)
        add_executable(SandboxEditorStressTest AestraAudio/SandboxEditorStressTest.cpp)
        target_include_directories(SandboxEditorStressTest PRIVATE
            ${CMAKE_SOURCE_DIR}/AestraAudio/include
            ${CMAKE_SOURCE_DIR}/AestraAudio/include/Plugin
            ${CMAKE_SOURCE_DIR}/AestraCore/include
            ${X11_INCLUDE_DIR})
        target_link_libraries(SandboxEditorStressTest PRIVATE AestraAudio ${X11_LIBRARIES})
        add_dependencies(SandboxEditorStressTest AestraPluginHost) # the test drives the real helper
        add_test(NAME SandboxEditorStressTest COMMAND SandboxEditorStressTest $<TARGET_FILE:AestraPluginHost>)
        set_tests_properties(SandboxEditorStressTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180
            LABELS "audio;plugins;regression;contract:plugins")
    endif()
endif()

# A note's own pan reaching a hosted VST3 or CLAP synth, or the host panning for one that cannot.
if(EXISTS "${CMAKE_SOURCE_DIR}/AestraAudio/External/vst3sdk/pluginterfaces/vst/ivstaudioprocessor.h")
    add_executable(NotePanTest AestraAudio/NotePanTest.cpp)
    target_include_directories(NotePanTest PRIVATE
        ${CMAKE_SOURCE_DIR}/AestraAudio/include
        ${CMAKE_SOURCE_DIR}/AestraCore/include
        ${CMAKE_SOURCE_DIR}/AestraAudio/External/vst3sdk
    )
    target_compile_definitions(NotePanTest PRIVATE AESTRA_ENABLE_TEST_HOOKS)
    target_link_libraries(NotePanTest PRIVATE AestraAudio)
    add_test(NAME NotePanTest COMMAND NotePanTest $<TARGET_FILE:AestraPluginHost>)
    set_tests_properties(NotePanTest PROPERTIES TIMEOUT 60 LABELS "plugin;vst3;clap;contract:plugins")
endif()

cmake_minimum_required(VERSION 3.22)

# Low-memory build optimizations (include early before project())
if(AESTRA_LOW_MEMORY_BUILD)
    include(${CMAKE_SOURCE_DIR}/cmake/LowMemory.cmake)
endif()

# Use consistent CRT runtime across all targets (must be set before project())
if(POLICY CMP0091)
	cmake_policy(SET CMP0091 NEW)
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

# Optional: auto core-mode helper
if(EXISTS "${CMAKE_SOURCE_DIR}/aestra-core/cmake/AestraCoreMode.cmake")
	include(${CMAKE_SOURCE_DIR}/aestra-core/cmake/AestraCoreMode.cmake)
endif()

project(AESTRA VERSION 0.9.0 LANGUAGES C CXX)

# The version, once, where the build can see it.
#
# It used to be here and nowhere else, so the running application had no way to
# say which version it was: the startup banner carried a hand-written
# "Aestra v1.0.0" that had been wrong since 0.5, and the build id was the
# literal "Aestra-2025-Core" with no version and no commit in it. A crash report
# asking "which build?" could not be answered from the log it came with, which
# is the one place the answer has to be.
add_compile_definitions(AESTRA_VERSION_STRING="${PROJECT_VERSION}")
# What this build tells the updater it is. A release is its PROJECT_VERSION; an early-access build is "0.8.2-preview.16"
# (CI passes -DAESTRA_UPDATE_VERSION=...), so a build is never offered itself as an update. Defined for two source
# files only (Source/CMakeLists.txt), so changing it does not rebuild the world.
set(AESTRA_UPDATE_VERSION "" CACHE STRING "Version this build reports to the update service (empty = PROJECT_VERSION)")
if(AESTRA_UPDATE_VERSION STREQUAL "")
    set(AESTRA_UPDATE_VERSION "${PROJECT_VERSION}")
endif()

# Ensure CTest discovery/registration works from the build root.
include(CTest)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# =============================================================================
# Build Options
# =============================================================================

# Headless-only mode is intended for CI/containers: configure & build without UI.
option(AESTRA_HEADLESS_ONLY "Configure/build headless targets only (skips UI + app)" OFF)
option(AESTRA_ENABLE_UI "Build the AESTRA_DAW UI application" ON)
option(AESTRA_ENABLE_TESTS "Build test executables" ON)
option(AESTRA_CI "Configure deterministic CI-safe defaults" OFF)
option(AESTRA_LICENSE_ENABLE_PREMIUM_LEASES "Allow signed Supporter/Founder leases to activate premium entitlements" OFF)
option(AESTRA_ALLOW_LICENSE_GATE_OFF "Allow lab/development builds to omit offline license verification" OFF)
option(AESTRA_ENABLE_TEST_LICENSES "Enable test-only mock license acceptance" OFF)
option(AESTRA_REVERB_PROFILE "Enable AestraVerb stage profiling (lab/benchmark only)" OFF)
option(AESTRA_REVERB_DIAGNOSTICS "Enable AestraVerb output-level diagnostics (lab only)" OFF)
option(AESTRA_RT_EFFECT_CHECK "Enforce AESTRA_RT_NONBLOCKING at compile time (Clang only, B-005)" OFF)

# B-005's compile-time half. -Wfunction-effects only inspects functions carrying
# [[clang::nonblocking]] (AESTRA_RT_NONBLOCKING), so this is inert on code nobody
# has annotated — turning it on cannot break an unannotated tree. It is an error
# rather than a warning because a warning nobody fails on is not a gate.
if(AESTRA_RT_EFFECT_CHECK)
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    add_compile_options(-Wfunction-effects -Werror=function-effects)
    message(STATUS "RT effect check: ON (-Werror=function-effects)")
  else()
    # Not fatal: the annotations are no-ops off Clang, so a GCC build is simply
    # unchecked rather than wrong. Say so, because a silently-skipped gate reads
    # as a passing one.
    message(WARNING
      "AESTRA_RT_EFFECT_CHECK requested but ${CMAKE_CXX_COMPILER_ID} has no "
      "function-effects analysis — the RT annotations are inert in this build.")
  endif()
endif()

if(AESTRA_HEADLESS_ONLY)
  set(AESTRA_ENABLE_UI OFF CACHE BOOL "Build the AESTRA_DAW UI application" FORCE)
  # Tests should be allowed in headless mode (e.g. for CI)
endif()

if(AESTRA_CI)
  set(AESTRA_HEADLESS_ONLY ON CACHE BOOL "Configure/build headless targets only (skips UI + app)" FORCE)
  set(AESTRA_ENABLE_UI OFF CACHE BOOL "Build the AESTRA_DAW UI application" FORCE)
  set(AESTRA_ENABLE_TESTS ON CACHE BOOL "Build test executables" FORCE)
  set(AESTRA_ENABLE_RUNTIME_TESTS OFF CACHE BOOL "Enable runtime/device-dependent tests" FORCE)
  set(AESTRA_ENABLE_EXPERIMENTAL_TESTS OFF CACHE BOOL "Enable unstable/experimental tests" FORCE)
endif()

# Aestra's own plugins are free and always built (FD-57), so their editors are too.
set(AESTRAUI_ENABLE_PREMIUM_EDITORS ON CACHE BOOL "Build the editors of Aestra's own plugins" FORCE)

# =============================================================================
# Platform Detection & Flags
# =============================================================================
if(UNIX AND NOT APPLE)
  set(AESTRA_PLATFORM_LINUX ON)
  add_compile_definitions(AESTRA_PLATFORM_LINUX=1)

  # Detect distribution for logging/diagnostics
  find_program(LSB_RELEASE lsb_release)
  if(LSB_RELEASE)
    execute_process(COMMAND ${LSB_RELEASE} -is OUTPUT_VARIABLE LINUX_DISTRO OUTPUT_STRIP_TRAILING_WHITESPACE)
  else()
    set(LINUX_DISTRO "Unknown")
  endif()
  message(STATUS "Detected Linux platform (${LINUX_DISTRO})")
  
  # PIC for libraries
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()

# Release builds keep the files that turn an address in a crash report into a line of code (tools/update/reports.py).
# They are not shipped: the programs people get are the same size and speed.
option(AESTRA_KEEP_SYMBOLS "Make symbols for a release build" OFF)
if(AESTRA_KEEP_SYMBOLS)
    if(MSVC)
        add_compile_options(/Z7)
        # /DEBUG alone turns the size optimisations off; PDBALTPATH keeps the build folder out of the program.
        add_link_options(/DEBUG /OPT:REF /OPT:ICF /INCREMENTAL:NO /PDBALTPATH:%_PDB%)
    else()
        add_compile_options(-g1)
    endif()
endif()

# =============================================================================
# Dependencies
# =============================================================================
# SDL2
find_package(SDL2 QUIET)
if(NOT SDL2_FOUND)
  if(EXISTS "${CMAKE_SOURCE_DIR}/external/SDL2/CMakeLists.txt")
    add_subdirectory(external/SDL2)
  else()
    message(STATUS "SDL2 not found and external/SDL2 missing. Linux platform layer may fail to build.")
  endif()
endif()

# RtAudio
if(AESTRA_PLATFORM_LINUX)
  option(RTAUDIO_API_ALSA "Compile with ALSA support" ON)
  option(RTAUDIO_API_PULSE "Compile with PulseAudio support" ON)
  option(RTAUDIO_API_JACK "Compile with JACK support" OFF)
  
  if(EXISTS "${CMAKE_SOURCE_DIR}/AestraAudio/External/rtaudio/CMakeLists.txt")
    message(STATUS "RtAudio source available via AestraAudio/External/rtaudio")
  else()
    message(STATUS "AestraAudio/External/rtaudio missing. Native Linux audio backend will not build.")
  endif()
endif()

# =============================================================================
# AestraCore - Base Utilities
# =============================================================================
# windows.h defines min/max macros that break std::min/std::max across the UI code.
if(WIN32)
    add_compile_definitions(NOMINMAX)
endif()

# File names are UTF-8 text in Aestra. Windows hands a program its old regional code page unless it asks for UTF-8, and there a
# name with an emoji or a foreign letter cannot be written: std::filesystem::path::string() throws. (Windows 10 1903 and later.)
function(aestra_utf8_file_names target)
    if(MSVC)
        target_sources(${target} PRIVATE ${CMAKE_SOURCE_DIR}/cmake/aestra-utf8.manifest)
    endif()
endfunction()

add_subdirectory(AestraCore)

if(AESTRA_PLATFORM_LINUX)
    add_compile_options(-Wall -Wextra -Wpedantic)
    # Suppress known noisy warnings
    add_compile_options(
        -Wno-sequence-point
        -Wno-pedantic
        -Wno-unused-parameter
        -Wno-unused-variable
        -Wno-unused-but-set-variable
        -Wno-maybe-uninitialized
        -Wno-switch
        -Wno-format-truncation
        $<$<COMPILE_LANGUAGE:CXX>:-Wno-reorder>
    )
endif()

# =============================================================================
# AestraPlat - Platform Abstraction (Must be before AestraAudio)
# =============================================================================
add_subdirectory(AestraPlat)

# =============================================================================
# AestraLicense - Offline License Verification
# =============================================================================
if(AESTRA_ALLOW_LICENSE_GATE_OFF)
    message(WARNING "AESTRA_ALLOW_LICENSE_GATE_OFF=ON: omitting offline license verification for this lab/development build.")
elseif(EXISTS "${CMAKE_SOURCE_DIR}/AestraLicense/CMakeLists.txt")
    add_subdirectory(AestraLicense)
else()
    message(FATAL_ERROR "AestraLicense is required. Set AESTRA_ALLOW_LICENSE_GATE_OFF=ON only for lab/development builds that intentionally omit offline license verification.")
endif()

# =============================================================================
# Shared Plugin API Interface
# Provides the plugin contract headers without creating target cycles.
# =============================================================================
add_library(AestraPluginAPI INTERFACE)
target_include_directories(AestraPluginAPI INTERFACE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
)
target_link_libraries(AestraPluginAPI INTERFACE AestraCore)

# =============================================================================
# AestraPlugins - Aestra's own plugins (Rumble). Free and always built (FD-57, FD-80)
# =============================================================================
add_subdirectory(AestraPlugins)

# =============================================================================
# AestraAudio - Audio Engine
# =============================================================================
add_subdirectory(AestraAudio)
add_subdirectory(tools/crash)   # AestraCrashHelper (Windows): writes down where Aestra crashed
add_subdirectory(tools/updater) # AestraUpdater: swaps the installed copy for a verified new one

# =============================================================================
# AestraHeadless - Offline engine smoke test (no UI/OpenGL)
# =============================================================================

if(EXISTS "${CMAKE_SOURCE_DIR}/Source/App/HeadlessMain.cpp")
  add_executable(AestraHeadless
    Source/App/HeadlessMain.cpp
    Source/App/HeadlessCheck.cpp
    Source/Core/AudioSettingsStore.cpp
    Source/Core/ProjectSerializer.cpp
  )
  aestra_utf8_file_names(AestraHeadless)

  if(MSVC)
    target_compile_options(AestraHeadless PRIVATE /utf-8)
  endif()

  set_target_properties(AestraHeadless PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
  )

  target_link_libraries(AestraHeadless PRIVATE
    AestraAudioCore
    AestraCore
  )

  target_include_directories(AestraHeadless PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
    ${CMAKE_SOURCE_DIR}/Source
  )

  if(WIN32)
    target_compile_definitions(AestraHeadless PRIVATE
      _CRT_SECURE_NO_WARNINGS
      NOMINMAX
    )
    # Media Foundation symbols used by MiniAudioDecoder on Windows
    target_link_libraries(AestraHeadless PRIVATE mfplat mfreadwrite mfuuid)
  endif()

  message(STATUS "AestraHeadless configured")
endif()

# =============================================================================
# MuseRepl - Agentic runtime entry point (JSONL over stdin/stdout, no UI)
# =============================================================================

if(EXISTS "${CMAKE_SOURCE_DIR}/Source/App/MuseReplMain.cpp")
  add_executable(MuseRepl
    Source/App/MuseReplMain.cpp
  )
  aestra_utf8_file_names(MuseRepl)

  if(MSVC)
    target_compile_options(MuseRepl PRIVATE /utf-8)
  endif()

  set_target_properties(MuseRepl PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
  )

  # FD-104: --project opens a snapshot with the same loader the app uses.
  target_sources(MuseRepl PRIVATE
    Source/Core/AudioSettingsStore.cpp
    Source/Core/ProjectSerializer.cpp
  )

  target_link_libraries(MuseRepl PRIVATE
    AestraAudioCore
    AestraCore
  )

  target_include_directories(MuseRepl PRIVATE
    ${CMAKE_SOURCE_DIR}/Source
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Core
    ${CMAKE_SOURCE_DIR}/AestraAudio/include/Models
    ${CMAKE_SOURCE_DIR}/AestraCore/include
  )

  if(WIN32)
    target_compile_definitions(MuseRepl PRIVATE
      _CRT_SECURE_NO_WARNINGS
      NOMINMAX
    )
  endif()

  message(STATUS "MuseRepl configured")
endif()

# =============================================================================
# muse — one-shot CLI for the Muse socket. Built unconditionally: unlike
# muse-agent it needs no libcurl and no provider adapters, only the socket
# client and JSON, so a terminal session is always available.
# =============================================================================

if(EXISTS "${CMAKE_SOURCE_DIR}/Source/MuseAgent/MuseCliMain.cpp")
  add_executable(muse
    Source/MuseAgent/MuseCliMain.cpp
    Source/MuseAgent/MuseSocketClient.cpp
  )
  aestra_utf8_file_names(muse)
  if(MSVC)
    target_compile_options(muse PRIVATE /utf-8)
    target_compile_definitions(muse PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
  endif()
  set_target_properties(muse PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
  )
  target_include_directories(muse PRIVATE
    ${CMAKE_SOURCE_DIR}/Source/MuseAgent
    ${CMAKE_SOURCE_DIR}/AestraCore/include
  )
  target_link_libraries(muse PRIVATE AestraCore)
  if(WIN32)
    target_link_libraries(muse PRIVATE ws2_32)
  endif()
  message(STATUS "muse CLI configured")
endif()

# =============================================================================
# muse-agent — the standalone Muse driver (interchangeable intelligence).
# Deliberately OUTSIDE the Aestra binary: HTTP, TLS, and provider adapters
# never enter the DAW. Only built where libcurl is available.
# =============================================================================

find_package(CURL QUIET)
if(CURL_FOUND AND EXISTS "${CMAKE_SOURCE_DIR}/Source/MuseAgent/MuseAgentMain.cpp")
  add_library(MuseAgentCore STATIC
    Source/MuseAgent/AgentLoop.cpp
    Source/MuseAgent/AnthropicProvider.cpp
    Source/MuseAgent/HttpClient.cpp
    Source/MuseAgent/MuseSocketClient.cpp
    Source/MuseAgent/OpenAICompatProvider.cpp
  )
  set_target_properties(MuseAgentCore PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
  )
  target_include_directories(MuseAgentCore PUBLIC
    ${CMAKE_SOURCE_DIR}/Source/MuseAgent
    ${CMAKE_SOURCE_DIR}/AestraCore/include
  )
  target_link_libraries(MuseAgentCore PUBLIC AestraCore CURL::libcurl)
  if(WIN32)
    target_link_libraries(MuseAgentCore PUBLIC ws2_32)
    target_compile_definitions(MuseAgentCore PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
  endif()

  add_executable(muse-agent Source/MuseAgent/MuseAgentMain.cpp)
  if(MSVC)
    target_compile_options(muse-agent PRIVATE /utf-8)
  endif()
  set_target_properties(muse-agent PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
  )
  target_link_libraries(muse-agent PRIVATE MuseAgentCore)
  message(STATUS "muse-agent configured (libcurl ${CURL_VERSION_STRING})")
elseif(NOT CURL_FOUND)
  message(STATUS "muse-agent skipped: libcurl not found")
endif()

if(EXISTS "${CMAKE_SOURCE_DIR}/Source/App/HeadlessExportMain.cpp")
  add_executable(AestraHeadlessExport
    Source/App/HeadlessExportMain.cpp
  )
  aestra_utf8_file_names(AestraHeadlessExport)

  if(MSVC)
    target_compile_options(AestraHeadlessExport PRIVATE /utf-8)
  endif()

  set_target_properties(AestraHeadlessExport PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
  )

  target_link_libraries(AestraHeadlessExport PRIVATE
    AestraAudioCore
    AestraCore
  )

  target_include_directories(AestraHeadlessExport PRIVATE
    ${CMAKE_SOURCE_DIR}/AestraAudio/include
    ${CMAKE_SOURCE_DIR}/AestraCore/include
    ${CMAKE_SOURCE_DIR}/Source
  )

  if(WIN32)
    target_compile_definitions(AestraHeadlessExport PRIVATE
      _CRT_SECURE_NO_WARNINGS
      NOMINMAX
    )
    target_link_libraries(AestraHeadlessExport PRIVATE mfplat mfreadwrite mfuuid)
  endif()

  if(AESTRA_ENABLE_TESTS)
    add_test(NAME AestraHeadlessExportRejectsBadArgs
      COMMAND AestraHeadlessExport --duration nope)
    set_tests_properties(AestraHeadlessExportRejectsBadArgs PROPERTIES
      WILL_FAIL TRUE
      LABELS "cli;headless;contract:application")

    # Real end-to-end export invocation: arg parse -> template project -> export
    # attempt. Regression guard for the getInstance() abort (SIGABRT on develop;
    # passes once the export path owns its engine). Exit 0 must come with a real
    # non-empty WAV; exit 1 (graceful diagnosed failure) is tolerated only until
    # the HeadlessMusicGenerator commit layer is implemented — see the driver
    # script for the full contract.
    add_test(NAME AestraHeadlessExportEndToEnd
      COMMAND ${CMAKE_COMMAND}
        -DEXPORT_BIN=$<TARGET_FILE:AestraHeadlessExport>
        -DOUT_FILE=${CMAKE_BINARY_DIR}/headless_export_e2e.wav
        -P ${CMAKE_SOURCE_DIR}/Tests/Headless/run_headless_export_e2e.cmake)
    set_tests_properties(AestraHeadlessExportEndToEnd PROPERTIES
      LABELS "cli;headless;export;integrity;contract:audio"
      TIMEOUT 120)
  endif()

  message(STATUS "AestraHeadlessExport configured")
endif()

if(AESTRA_ENABLE_UI)
  # =============================================================================
  # AestraUI - UI Framework
  # =============================================================================
  add_subdirectory(AestraUI)
endif()

# =============================================================================
# Aestra - Main Application
# =============================================================================
if(AESTRA_ENABLE_UI)
  add_subdirectory(Source)
endif()

# =============================================================================
# Tests - Centralized in Tests/ directory
# =============================================================================
if(AESTRA_ENABLE_TESTS)
    add_subdirectory(Tests)
endif()

# =============================================================================
# Performance-baseline apparatus (labs/perf) -- opt-in, never on by default.
#
# The apparatus measures the engine, so it must never be part of the engine's
# default build: the thing being measured would stop being the thing that
# ships. It lives untracked here (see .gitignore) and tracked on
# perf/folio-baseline-v1, so this hook is what lets an official series be
# collected against develop's engine without moving the frozen apparatus onto
# develop.
# =============================================================================
option(AESTRA_BUILD_PERF_APPARATUS "Build the Folio performance-baseline apparatus" OFF)
if(AESTRA_BUILD_PERF_APPARATUS)
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/labs/perf/CMakeLists.txt")
        message(FATAL_ERROR
            "AESTRA_BUILD_PERF_APPARATUS is ON but labs/perf/CMakeLists.txt is missing.\n"
            "The performance apparatus is tracked on the perf/folio-baseline-dev-rev branch, not on\n"
            "develop, so a checkout of develop alone cannot build it. Check that branch out, or turn\n"
            "the option back OFF.")
    endif()
    add_subdirectory(labs/perf)
endif()

# =============================================================================
# Link-time optimisation, Release only, every compiler.
#
# The app target used to carry -flto for non-MSVC compilers only, so the
# Windows release build -- the one private-release.yml ships -- got no LTO at
# all, and AestraAudio, where the DSP lives, got none on any platform. The
# DSP kernels are spread across that library and the plugin code, so the
# cross-boundary inlining LTO buys is exactly the part that was missing.
#
# CMake's own property rather than raw flags, because it selects the right
# spelling per compiler: /GL and /LTCG on MSVC, -flto elsewhere.
#
# OFF for Debug, where LTO only makes the build slow.
# =============================================================================
include(CheckIPOSupported)
check_ipo_supported(RESULT AESTRA_IPO_SUPPORTED OUTPUT AESTRA_IPO_ERROR LANGUAGES CXX)
if(NOT AESTRA_IPO_SUPPORTED)
    message(STATUS "Link-time optimisation unavailable: ${AESTRA_IPO_ERROR}")
endif()

option(AESTRA_ENABLE_IPO "Enable link-time optimisation in Release builds" ON)

if(AESTRA_ENABLE_IPO AND AESTRA_IPO_SUPPORTED)
    set(_aestra_ipo_targets
        AestraCore
        AestraPlat
        AestraAudioCore
        AestraAudioLinux
        AestraAudioWin
        AestraLicense
        AestraUI_Core
        AestraUI_Platform
        AestraUI_OpenGL
        AestraPluginHost
        Aestra
    )
    foreach(_t IN LISTS _aestra_ipo_targets)
        if(TARGET ${_t})
            set_property(TARGET ${_t} PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
        endif()
    endforeach()
    message(STATUS "Link-time optimisation: ON for Release")
endif()


message(STATUS "")
message(STATUS "=================================")
message(STATUS "  Aestra - Pure Native")
message(STATUS "=================================")
message(STATUS "UI: AestraUI (OpenGL)")
message(STATUS "Audio: AestraAudio (RtAudio)")
message(STATUS "Platform: ${CMAKE_SYSTEM_NAME}")
message(STATUS "=================================")
message(STATUS "")

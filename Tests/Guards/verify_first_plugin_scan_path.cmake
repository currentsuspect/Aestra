# First-run plugin scan guard (#1514).
#
# With no plugin cache, the first scan has to end the way a Scan press does:
# by republishing the catalog to every finder. It used to start inside
# PluginManager::initialize() with no completion hook, and AestraContent::onUpdate
# watched isScanning() for a running-to-done edge. A scan that finished before
# the first frame (a few plugins, a slow project load) never showed that edge,
# so the mixer strip's finder kept the built-ins until a restart.
#
# The app now asks initialize() to leave that scan to it (InitialScan::Defer)
# and runs it through AestraContent::scanPlugins(), the one scan path whose
# completion republishes. This is not expressible as a unit test while Source/
# has no linkable library target (#666), so the wiring is pinned here. The
# path is resolved HERE, not in Tests/cmake/, for the classifier reason given in
# verify_crash_flag_shutdown_order.cmake (#669).

cmake_minimum_required(VERSION 3.16)

if(NOT DEFINED AESTRA_SOURCE_ROOT OR AESTRA_SOURCE_ROOT STREQUAL "")
    message(FATAL_ERROR "AESTRA_SOURCE_ROOT was not provided to the first-scan guard")
endif()

set(APP_SOURCE "${AESTRA_SOURCE_ROOT}/Source/App/AestraApp.cpp")
if(NOT EXISTS "${APP_SOURCE}")
    message(FATAL_ERROR "Guard cannot find the application source at ${APP_SOURCE}")
endif()
file(READ "${APP_SOURCE}" APP_TEXT)

# Scoped to initializePlugins(): its body runs to the first closing brace at column 0.
string(FIND "${APP_TEXT}" "void AestraApp::initializePlugins()" FN_AT)
if(FN_AT EQUAL -1)
    message(FATAL_ERROR "Could not find AestraApp::initializePlugins() to inspect")
endif()
string(SUBSTRING "${APP_TEXT}" ${FN_AT} -1 BODY)
string(FIND "${BODY}" "\n}" BODY_END)
if(NOT BODY_END EQUAL -1)
    string(SUBSTRING "${BODY}" 0 ${BODY_END} BODY)
endif()

string(FIND "${BODY}" "InitialScan::Defer" DEFERS)
string(FIND "${BODY}" "initialScanDeferred()" ASKS)
string(FIND "${BODY}" "m_content->scanPlugins()" USES_SCAN_PATH)
if(DEFERS EQUAL -1 OR ASKS EQUAL -1 OR USES_SCAN_PATH EQUAL -1)
    message(FATAL_ERROR
        "AestraApp::initializePlugins() no longer runs the first plugin scan through AestraContent::scanPlugins().\n"
        "It must call PluginManager::initialize(InitialScan::Defer) and, when initialScanDeferred(), start the scan\n"
        "with m_content->scanPlugins(), whose completion republishes every finder. A scan started inside initialize()\n"
        "has no completion hook, and the strip finder stays on the built-ins until a restart (#1514).")
endif()

message(STATUS "First plugin scan guard: initializePlugins() defers the scan to AestraContent::scanPlugins()")

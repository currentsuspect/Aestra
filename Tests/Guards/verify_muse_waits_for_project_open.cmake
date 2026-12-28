# Source guard: Muse requests wait while a project open is decoding (#1607).
#
# Opening a project decodes its audio on a background thread, then loads it on
# the main thread. A Muse request run in between (add_track, project.open, ...)
# would edit the outgoing project, and the open that lands after it would replace
# that edit without asking. So the main loop does not pump Muse requests while an
# open is in flight; they wait in the socket inbox and run against the new project.
#
# The main loop has no headless harness (Source/ has no linkable library target,
# #666), so this pins the shape one layer down: the one Muse pump in the app is
# gated on isProjectOpenInFlight(), and that predicate is true for the whole open.
# Path resolution lives here, not in Tests/cmake/, for the classifier (#669).

cmake_minimum_required(VERSION 3.16)

if(NOT DEFINED AESTRA_SOURCE_ROOT OR AESTRA_SOURCE_ROOT STREQUAL "")
    message(FATAL_ERROR "AESTRA_SOURCE_ROOT was not provided to the Muse open guard")
endif()

set(APP_SOURCE "${AESTRA_SOURCE_ROOT}/Source/App/AestraApp.cpp")
set(APP_HEADER "${AESTRA_SOURCE_ROOT}/Source/App/AestraApp.h")
set(OPEN_SOURCE "${AESTRA_SOURCE_ROOT}/Source/App/ProjectOpenWithProgress.cpp")
foreach(f IN ITEMS "${APP_SOURCE}" "${APP_HEADER}" "${OPEN_SOURCE}")
    if(NOT EXISTS "${f}")
        message(FATAL_ERROR "Muse open guard cannot find ${f}")
    endif()
endforeach()

file(READ "${APP_SOURCE}" APP_TEXT)
file(READ "${APP_HEADER}" HEADER_TEXT)
file(READ "${OPEN_SOURCE}" OPEN_TEXT)

# 1. Exactly one Muse pump in the app, so a second, ungated one can't appear unnoticed.
string(REGEX MATCHALL "processPending\\(" PUMPS "${APP_TEXT}")
list(LENGTH PUMPS PUMP_COUNT)
if(NOT PUMP_COUNT EQUAL 1)
    message(FATAL_ERROR "Expected exactly one Muse processPending() call in AestraApp.cpp, found ${PUMP_COUNT}")
endif()

# 2. The statement that guards it names isProjectOpenInFlight(). The window runs
#    from 400 characters back to the start of the pump's own line (which is an
#    `if` of its own), and the guard is the last `if (` in it.
string(FIND "${APP_TEXT}" "processPending(" PUMP_AT)
math(EXPR WINDOW_START "${PUMP_AT} - 400")
if(WINDOW_START LESS 0)
    set(WINDOW_START 0)
endif()
math(EXPR WINDOW_LEN "${PUMP_AT} - ${WINDOW_START}")
string(SUBSTRING "${APP_TEXT}" ${WINDOW_START} ${WINDOW_LEN} BEFORE_PUMP)
string(FIND "${BEFORE_PUMP}" "\n" PUMP_LINE_START REVERSE)
string(SUBSTRING "${BEFORE_PUMP}" 0 ${PUMP_LINE_START} BEFORE_PUMP)
string(FIND "${BEFORE_PUMP}" "if (" LAST_IF REVERSE)
if(LAST_IF EQUAL -1)
    message(FATAL_ERROR "Could not find the condition that guards the Muse pump")
endif()
string(SUBSTRING "${BEFORE_PUMP}" ${LAST_IF} -1 PUMP_GUARD)
string(FIND "${PUMP_GUARD}" "\n" GUARD_EOL)
string(SUBSTRING "${PUMP_GUARD}" 0 ${GUARD_EOL} PUMP_GUARD_LINE)
string(FIND "${PUMP_GUARD_LINE}" "!isProjectOpenInFlight()" GATED)
if(GATED EQUAL -1)
    message(FATAL_ERROR
        "The Muse pump must wait while a project open is in flight; its guard is:\n  ${PUMP_GUARD_LINE}")
endif()

# 3. The predicate is true from the start of an open until it is finished or stopped:
#    it reads m_projectOpen, which the opener sets before decoding and clears after loading.
string(FIND "${HEADER_TEXT}" "bool isProjectOpenInFlight() const { return m_projectOpen != nullptr; }" PRED_AT)
if(PRED_AT EQUAL -1)
    message(FATAL_ERROR "isProjectOpenInFlight() must report m_projectOpen != nullptr")
endif()
string(FIND "${OPEN_TEXT}" "m_projectOpen = " OPEN_SET)
if(OPEN_SET EQUAL -1)
    message(FATAL_ERROR "openProjectWithProgress() no longer sets m_projectOpen")
endif()

message(STATUS "MuseWaitsForProjectOpenGuard: the Muse pump waits while a project open is in flight")

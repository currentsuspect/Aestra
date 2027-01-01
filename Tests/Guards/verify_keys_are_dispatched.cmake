# Key presses reach the interface through NUIComponent::dispatchKeyEvent, never by calling onKeyEvent directly (AUD-11).
#
# A key can close what it was sent to: Enter on a clip's menu runs "Delete clip", which rebuilds the track rows and with
# them the menu that is still handling the key. dispatchKeyEvent holds such changes back until the key is done, as the
# mouse path always did. AestraWindowManager is where every key enters, and Source/ has no linkable application target
# (#666), so EditorCloseDeferredTest proves dispatchKeyEvent and this guard proves that it is used.

cmake_minimum_required(VERSION 3.16)

if(NOT DEFINED AESTRA_SOURCE_ROOT OR AESTRA_SOURCE_ROOT STREQUAL "")
    message(FATAL_ERROR "AESTRA_SOURCE_ROOT was not provided to the key dispatch guard")
endif()

set(path "${AESTRA_SOURCE_ROOT}/Source/Core/AestraWindowManager.cpp")
if(NOT EXISTS "${path}")
    message(FATAL_ERROR "The key dispatch guard cannot find Source/Core/AestraWindowManager.cpp")
endif()
file(READ "${path}" text)
if(text MATCHES "(->|\\.)[ \t\r\n]*onKeyEvent[ \t]*\\(")
    message(FATAL_ERROR "AestraWindowManager.cpp calls onKeyEvent directly. Use NUIComponent::dispatchKeyEvent: a key "
                        "that closes its own target would otherwise run on freed memory.")
endif()
if(NOT text MATCHES "dispatchKeyEvent")
    message(FATAL_ERROR "The key dispatch guard found no key dispatch in AestraWindowManager.cpp. Did it move? Point the guard at it.")
endif()
message(STATUS "Key dispatch guard: clean")

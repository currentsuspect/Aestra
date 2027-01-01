# Recorded takes are never deleted by New, Open or the engine.
#
# Songs saved in one folder share its Recordings folder, and so do all songs that were never saved. Code that looks at
# one song cannot tell that another song's take is unused, so nothing may clear that folder. Source/ has no linkable
# application-layer target (#666): RecordingsKeptTest proves the model, and this guard pins the New and Open code.

cmake_minimum_required(VERSION 3.16)

if(NOT DEFINED AESTRA_SOURCE_ROOT OR AESTRA_SOURCE_ROOT STREQUAL "")
    message(FATAL_ERROR "AESTRA_SOURCE_ROOT was not provided to the recordings guard")
endif()

set(REMOVES "(fs|filesystem)::remove(_all)?[ \t]*\\(")

function(read_source path out)
    if(NOT EXISTS "${AESTRA_SOURCE_ROOT}/${path}")
        message(FATAL_ERROR "The recordings guard cannot find ${path}")
    endif()
    file(READ "${AESTRA_SOURCE_ROOT}/${path}" text)
    set(${out} "${text}" PARENT_SCOPE)
endfunction()

# The body of one function: from its definition to the closing brace in the first column.
function(function_body text signature out)
    string(FIND "${text}" "${signature}" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "The recordings guard cannot find ${signature}")
    endif()
    string(SUBSTRING "${text}" ${at} -1 rest)
    string(FIND "${rest}" "\n}" end)
    string(SUBSTRING "${rest}" 0 ${end} body)
    set(${out} "${body}" PARENT_SCOPE)
endfunction()

read_source("Source/App/ProjectLifecycle.cpp" LIFECYCLE)
foreach(signature "void AestraApp::createNewProject()" "AestraApp::openProjectFromPath(")
    function_body("${LIFECYCLE}" "${signature}" BODY)
    string(TOLOWER "${BODY}" BODY_LOWER)
    if(BODY MATCHES "${REMOVES}" OR BODY_LOWER MATCHES "(cleanup|purge|prune|delete|discard)[a-z]*(recording|take)")
        message(FATAL_ERROR "${signature} deletes recordings. Other songs use the same Recordings folder.")
    endif()
endforeach()

read_source("AestraAudio/include/Models/TrackManager.h" HEADER)
if(HEADER MATCHES "${REMOVES}")
    message(FATAL_ERROR "TrackManager.h deletes files. Recorded takes may belong to another song.")
endif()

# A .partial is the one file the engine may delete, once its take is written out or the producer discards it.
foreach(path "AestraAudio/src/Models/TrackManager.cpp" "AestraAudio/src/Models/RecordingTakeStream.cpp")
    read_source("${path}" TEXT)
    string(REGEX MATCHALL "${REMOVES}[^,;]*" CALLS "${TEXT}")
    foreach(call IN LISTS CALLS)
        if(NOT call MATCHES "[pP]artialPath$")
            message(FATAL_ERROR "${path} deletes something other than a .partial: ${call}")
        endif()
    endforeach()
endforeach()

message(STATUS "Recordings are kept")

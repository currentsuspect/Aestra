# AestraUpdater: the small program that swaps the installed Aestra for a verified new copy (see AestraUpdater.cpp).
# Standard library and OS calls only: it has to keep working while everything else is being replaced.
cmake_minimum_required(VERSION 3.22)
add_executable(AestraUpdater AestraUpdater.cpp UpdateApply.h)
target_compile_features(AestraUpdater PRIVATE cxx_std_17)
target_include_directories(AestraUpdater PRIVATE ${CMAKE_SOURCE_DIR}/AestraLicense/include) # ReplacedVersionFiles.h, standard library only
set_target_properties(AestraUpdater PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
aestra_utf8_file_names(AestraUpdater) # the app folder can be in any language, and arrives as an argument
# The app copies this program alone to a temporary folder, without the Visual C++ runtime that sits beside Aestra, so it
# carries its own: on a PC without the runtime it would not start, and Aestra would close for the update and stay closed.
set_property(TARGET AestraUpdater PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(WIN32)
    # No console window flashing up for a program the user did not start.
    if(MSVC)
        target_link_options(AestraUpdater PRIVATE /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup)
    endif()
endif()

# AestraCrashHelper.exe: waits beside Aestra on Windows and writes down where it crashed (see AestraCrashHelper.cpp).
# OS calls only, and no Aestra library: it has to work when Aestra does not.
if(WIN32)
    add_executable(AestraCrashHelper AestraCrashHelper.cpp CrashHandover.h CrashRecord.h)
    target_compile_features(AestraCrashHelper PRIVATE cxx_std_17)
    target_compile_definitions(AestraCrashHelper PRIVATE UNICODE _UNICODE)
    target_link_libraries(AestraCrashHelper PRIVATE dbghelp psapi)
    set_target_properties(AestraCrashHelper PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
    if(MSVC)
        target_link_options(AestraCrashHelper PRIVATE /SUBSYSTEM:WINDOWS /ENTRY:wmainCRTStartup)
    endif()
endif()

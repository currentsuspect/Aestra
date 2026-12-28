// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Windows' own media files (Media Foundation), which "N" editions of Windows leave out. The build loads them on first use
// (/DELAYLOAD in AestraAudio/CMakeLists.txt), so Aestra starts without them. Ask here before calling them: a call into a
// file that is not there ends the program.
#pragma once

#ifdef _WIN32
#include <Windows.h>

namespace Aestra {
namespace Audio {

inline bool mediaFoundationIsInstalled() {
    static const bool installed = [] {
        for (const wchar_t* file : {L"mfplat.dll", L"mfreadwrite.dll"}) {
            if (!LoadLibraryExW(file, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) return false; // kept loaded: it is used next
        }
        return true;
    }();
    return installed;
}

} // namespace Audio
} // namespace Aestra
#endif

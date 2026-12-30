// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "OpenInBrowser.h"

#include "AestraLog.h"

#include <cstdlib>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

namespace Aestra {

void openInBrowser(const std::string& target) {
#ifdef _WIN32
    ShellExecuteA(nullptr, "open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
    std::string quoted = "'";
    for (const char c : target) quoted += c == '\'' ? std::string("'\\''") : std::string(1, c);
    quoted += "'";
#ifdef __APPLE__
    const std::string command = "open " + quoted;
#else
    // The AppImage runtime puts its own folders first on the library path; the browser must not inherit them.
    const std::string command = "env -u LD_LIBRARY_PATH xdg-open " + quoted;
#endif
    if (std::system((command + " >/dev/null 2>&1 &").c_str()) != 0) Log::warning("[App] could not open " + target);
#endif
}

} // namespace Aestra

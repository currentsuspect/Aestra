// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// A message from the system itself, for when Aestra's own window cannot open.
#include "../../include/AestraPlatform.h"
#include "PlatformUtilsWin32.h"
#include "WinHeaders.h"

#include <tlhelp32.h>

namespace Aestra {

namespace {
std::wstring wide(const std::string& text) {
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), size);
    return out;
}
} // namespace

void Platform::showPlainMessage(const std::string& title, const std::string& text, const std::string& details) {
    const std::wstring question = wide(text + "\n\nCopy the details for a bug report?");
    if (MessageBoxW(nullptr, question.c_str(), wide(title).c_str(), MB_YESNO | MB_ICONERROR | MB_SETFOREGROUND) != IDYES) return;
    while (!PlatformUtilsWin32().setClipboardText(details)) {
        const wchar_t* const busy = L"The details could not be copied: another program is using the clipboard.";
        if (MessageBoxW(nullptr, busy, wide(title).c_str(), MB_RETRYCANCEL | MB_ICONWARNING | MB_SETFOREGROUND) != IDRETRY) return;
    }
}

std::string Platform::parentProgram() {
    const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (all == INVALID_HANDLE_VALUE) return {};
    const auto find = [all](DWORD id, PROCESSENTRY32W& entry) {
        entry.dwSize = sizeof(entry);
        for (BOOL more = Process32FirstW(all, &entry); more; more = Process32NextW(all, &entry))
            if (entry.th32ProcessID == id) return true;
        return false;
    };
    PROCESSENTRY32W entry{};
    std::string name;
    if (find(GetCurrentProcessId(), entry) && find(entry.th32ParentProcessID, entry))
        for (const wchar_t* c = entry.szExeFile; *c; ++c) name += *c < 128 ? static_cast<char>(*c) : '?';
    CloseHandle(all);
    return name;
}

} // namespace Aestra

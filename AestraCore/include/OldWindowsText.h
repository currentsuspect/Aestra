// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The Windows side of OldText.h.
#pragma once

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <string>

namespace Aestra {

/// The PC's regional code page. Not CP_ACP: that is UTF-8 inside a program that asked for UTF-8.
inline UINT oldWindowsCodePage() {
    DWORD page = 0;
    const int read = GetLocaleInfoEx(LOCALE_NAME_SYSTEM_DEFAULT, LOCALE_IDEFAULTANSICODEPAGE | LOCALE_RETURN_NUMBER,
                                     reinterpret_cast<LPWSTR>(&page), sizeof(page) / sizeof(wchar_t));
    return read > 0 && page != 0 ? page : CP_ACP;
}

inline std::string readOldWindowsText(const std::string& old) {
    const int size = static_cast<int>(old.size());
    std::wstring wide(static_cast<size_t>(MultiByteToWideChar(oldWindowsCodePage(), 0, old.data(), size, nullptr, 0)), L'\0');
    MultiByteToWideChar(oldWindowsCodePage(), 0, old.data(), size, wide.data(), static_cast<int>(wide.size()));
    const int length = static_cast<int>(wide.size());
    std::string text(static_cast<size_t>(WideCharToMultiByte(CP_UTF8, 0, wide.data(), length, nullptr, 0, nullptr, nullptr)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), length, text.data(), static_cast<int>(text.size()), nullptr, nullptr);
    return text.empty() ? old : text;
}

} // namespace Aestra
#endif

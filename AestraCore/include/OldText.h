// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Text saved before Aestra asked Windows for UTF-8 (cmake/aestra-utf8.manifest): a path like C:\Users\José was written in the
// PC's regional code page, in songs, favourites and settings alike. Whatever is not UTF-8 is read as that, so nothing is lost.
#pragma once

#include <string>

namespace Aestra {

inline bool isUtf8(const std::string& text) {
    for (size_t i = 0; i < text.size();) {
        const auto c = static_cast<unsigned char>(text[i]);
        const size_t more = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : 4;
        if (more == 4 || i + more >= text.size()) return false;
        for (size_t k = 1; k <= more; ++k)
            if ((static_cast<unsigned char>(text[i + k]) & 0xC0) != 0x80) return false;
        i += more + 1;
    }
    return true;
}

/// Turns old text into UTF-8. Only Windows has any: Platform::initialize() sets it there, before anything is read.
using OldTextReader = std::string (*)(const std::string&);
inline OldTextReader& oldTextReader() {
    static OldTextReader reader = nullptr;
    return reader;
}

inline std::string asUtf8(std::string text) {
    const OldTextReader read = oldTextReader();
    return read && !isUtf8(text) ? read(text) : text;
}

} // namespace Aestra

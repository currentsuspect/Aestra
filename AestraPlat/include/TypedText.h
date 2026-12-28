// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

/// Typed text arrives as UTF-8 (SDL on Linux); the app takes it one character at a time. Every whole character is
/// handed on, accented letters included, and broken bytes are skipped (PR #1604 review: the Linux bridge used to drop
/// everything past ASCII, so "Café" typed into the save name became "Caf" without a word).
namespace Aestra::TypedText {

template <typename OnCharacter>
void forEachCharacter(const char* utf8, OnCharacter&& onCharacter) {
    const auto* p = reinterpret_cast<const unsigned char*>(utf8);
    while (p && *p) {
        unsigned int cp = *p;
        const int more = cp < 0x80 ? 0 : (cp & 0xE0) == 0xC0 ? 1 : (cp & 0xF0) == 0xE0 ? 2 : (cp & 0xF8) == 0xF0 ? 3 : -1;
        ++p;
        if (more < 0) continue;  // a stray continuation byte
        cp &= more == 0 ? 0x7Fu : (0x3Fu >> more);
        bool whole = true;
        for (int i = 0; i < more; ++i, ++p) {
            if ((*p & 0xC0) != 0x80) { whole = false; break; }  // cut short: the next byte starts afresh
            cp = (cp << 6) | (*p & 0x3Fu);
        }
        if (whole) onCharacter(cp);
    }
}

} // namespace Aestra::TypedText

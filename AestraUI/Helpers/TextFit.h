// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Shorten a label to fit a width, ending it with "...". Header-only and renderer-free (the caller passes how to
// measure), so it is tested without a window. The kit had four hand-rolled copies of this loop (NUIDropdown,
// NUILabel, NUIDragDrop, NUIProgressBar); new code uses this one.

#pragma once

#include <string>

namespace AestraUI::TextFit {

/// @p text unchanged if it fits in @p maxWidth, else its longest prefix that fits with "..." after it, or "" when
/// not even "..." fits. Never cuts a UTF-8 character in half. @p width measures a string in the caller's font.
template <typename Measure> std::string fitToWidth(const std::string& text, float maxWidth, Measure&& width) {
    if (width(text) <= maxWidth)
        return text;
    static const std::string kDots = "...";
    if (width(kDots) > maxWidth)
        return {};
    size_t lo = 0, hi = text.size(); // largest prefix length that fits, found by bisection
    while (lo < hi) {
        const size_t mid = (lo + hi + 1) / 2;
        if (width(text.substr(0, mid) + kDots) <= maxWidth)
            lo = mid;
        else
            hi = mid - 1;
    }
    while (lo > 0 && (static_cast<unsigned char>(text[lo]) & 0xC0) == 0x80)
        --lo; // back off a continuation byte
    while (lo > 0 && text[lo - 1] == ' ')
        --lo; // no "Multiband ..."
    return text.substr(0, lo) + kDots;
}

} // namespace AestraUI::TextFit

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Shorten a label to fit a width, ending it with "...". Header-only and renderer-free (the caller passes how to
// measure), so it is tested without a window. The kit had four hand-rolled copies of this loop (NUIDropdown,
// NUILabel, NUIDragDrop, NUIProgressBar); new code uses this one.

#pragma once

#include <string>
#include <vector>

namespace AestraUI::TextFit {

/// @p text unchanged if it fits in @p maxWidth, else its longest prefix that fits with "..." after it, or "" when
/// not even "..." fits. Never cuts a UTF-8 character in half. @p width measures a string in the caller's font.
template <typename Measure> std::string fitToWidth(const std::string& text, float maxWidth, Measure&& width) {
    if (width(text) <= maxWidth)
        return text;
    static const std::string kDots = "...";
    if (width(kDots) > maxWidth)
        return {};
    // Bisect over the places a character starts, never inside one: a renderer stops decoding at a cut character,
    // so a prefix ending mid-character would measure short and could be accepted although it does not fit.
    std::vector<size_t> cuts; // prefix lengths that end on a character boundary
    for (size_t i = 0; i < text.size(); ++i)
        if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80)
            cuts.push_back(i);
    size_t lo = 0, hi = cuts.size() - 1; // indices into cuts; cuts[0] == 0 always fits ("..." alone)
    while (lo < hi) {
        const size_t mid = (lo + hi + 1) / 2;
        if (width(text.substr(0, cuts[mid]) + kDots) <= maxWidth)
            lo = mid;
        else
            hi = mid - 1;
    }
    size_t len = cuts[lo];
    while (len > 0 && text[len - 1] == ' ')
        --len; // no "Multiband ..."
    return text.substr(0, len) + kDots;
}

} // namespace AestraUI::TextFit

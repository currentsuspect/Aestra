// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Graphics/NUIRenderer.h"

#include <algorithm>
#include <cstddef>
#include <string>

namespace AestraUI {

inline std::string ellipsizeMiddle(NUIRenderer& renderer, const std::string& text, float fontSize, float maxWidth) {
    constexpr const char* kEllipsis = "...";

    if (text.empty()) return text;
    if (maxWidth <= 0.0f) return "";

    // Check full string first (common case)
    if (renderer.measureText(text, fontSize).width <= maxWidth) {
        return text;
    }

    // Measure prefix (first 60%) and suffix (last 40%) to maintain context
    size_t prefixLen = static_cast<size_t>(text.size() * 0.6);
    size_t suffixLen = text.size() - prefixLen;

    std::string prefix = text.substr(0, prefixLen);
    std::string suffix = text.substr(text.size() - suffixLen);

    // Shrink suffix first, then prefix
    while (!suffix.empty() && renderer.measureText(prefix + kEllipsis + suffix, fontSize).width > maxWidth) {
        suffix = suffix.substr(1);
    }
    while (!prefix.empty() && renderer.measureText(prefix + kEllipsis + suffix, fontSize).width > maxWidth) {
        prefix = prefix.substr(0, prefix.size() - 1);
    }

    return prefix + kEllipsis + suffix;
}

inline std::string ellipsizeEnd(NUIRenderer& renderer, const std::string& text, float fontSize, float maxWidth) {
    if (text.empty()) return text;
    if (maxWidth <= 0.0f) return "";

    if (renderer.measureText(text, fontSize).width <= maxWidth) return text;

    constexpr const char* kEllipsis = "...";
    const float ellipsisW = renderer.measureText(kEllipsis, fontSize).width;
    if (ellipsisW >= maxWidth) return text;

    static constexpr size_t MIN_VISIBLE = 24;
    const size_t startChars = std::min(MIN_VISIBLE, text.size());
    std::string minCandidate = text.substr(0, startChars) + kEllipsis;
    if (renderer.measureText(minCandidate, fontSize).width > maxWidth) return minCandidate;

    int low = static_cast<int>(startChars);
    int high = static_cast<int>(text.size());
    std::string best = minCandidate;

    while (low <= high) {
        int mid = low + (high - low) / 2;
        std::string candidate = text.substr(0, mid) + kEllipsis;
        if (renderer.measureText(candidate, fontSize).width <= maxWidth) {
            best = candidate;
            low = mid + 1;
        } else {
            high = mid - 1;
        }
    }

    return best;
}

} // namespace AestraUI

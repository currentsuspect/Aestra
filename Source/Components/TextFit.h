// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Graphics/NUIRenderer.h"

#include <algorithm>
#include <cstddef>
#include <string>

namespace AestraUI {


namespace {
bool utf8Continuation(unsigned char c) {
    return (c & 0xC0) == 0x80;
}

size_t utf8FloorBoundary(const std::string& text, size_t pos) {
    size_t p = std::min(pos, text.size());
    while (p > 0 && p < text.size() && utf8Continuation(static_cast<unsigned char>(text[p]))) --p;
    return p;
}

size_t utf8FirstCodePointLength(const std::string& text) {
    if (text.empty()) return 0;
    size_t p = 1;
    while (p < text.size() && utf8Continuation(static_cast<unsigned char>(text[p]))) ++p;
    return p;
}

size_t utf8LastCodePointStart(const std::string& text) {
    if (text.empty()) return 0;
    size_t p = text.size() - 1;
    while (p > 0 && utf8Continuation(static_cast<unsigned char>(text[p]))) --p;
    return p;
}
} // namespace

inline std::string ellipsizeMiddle(NUIRenderer& renderer, const std::string& text, float fontSize, float maxWidth) {
    constexpr const char* kEllipsis = "...";

    if (text.empty()) return text;
    if (maxWidth <= 0.0f) return "";

    // Check full string first (common case)
    if (renderer.measureText(text, fontSize).width <= maxWidth) {
        return text;
    }

    // Measure prefix (first ~60%) and suffix (last ~40%) to maintain context; cut only at UTF-8 code-point boundaries.
    size_t prefixLen = static_cast<size_t>(text.size() * 0.6);
    size_t suffixLen = text.size() - prefixLen;

    std::string prefix = text.substr(0, utf8FloorBoundary(text, prefixLen));
    std::string suffix = text.substr(utf8FloorBoundary(text, text.size() - suffixLen));

    // Shrink suffix first, then prefix; never slice a multibyte code point.
    while (!suffix.empty() && renderer.measureText(prefix + kEllipsis + suffix, fontSize).width > maxWidth) {
        suffix.erase(0, utf8FirstCodePointLength(suffix));
    }
    while (!prefix.empty() && renderer.measureText(prefix + kEllipsis + suffix, fontSize).width > maxWidth) {
        prefix.resize(utf8LastCodePointStart(prefix));
    }

    return prefix + kEllipsis + suffix;
}

inline std::string ellipsizeEnd(NUIRenderer& renderer, const std::string& text, float fontSize, float maxWidth) {
    if (text.empty()) return text;
    if (maxWidth <= 0.0f) return "";

    if (renderer.measureText(text, fontSize).width <= maxWidth) return text;

    constexpr const char* kEllipsis = "...";
    const float ellipsisW = renderer.measureText(kEllipsis, fontSize).width;
    if (ellipsisW > maxWidth) return ""; // width smaller than ellipsis: shortened-away, never full input
    if (ellipsisW == maxWidth) return kEllipsis;

    // Binary-search the longest safe UTF-8 prefix + ellipsis that fits. Fewer than 24 characters is allowed;
    // the initial `minCandidate` path is not needed. We only return candidates measured to fit `maxWidth`.
    int low = 0;
    int high = static_cast<int>(text.size());
    std::string best = kEllipsis; // known to fit once ellipsisW <= maxWidth

    while (low <= high) {
        int mid = low + (high - low) / 2;
        const size_t cut = utf8FloorBoundary(text, static_cast<size_t>(mid));
        std::string candidate = text.substr(0, cut) + kEllipsis;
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

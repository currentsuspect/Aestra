// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUITypes.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace Aestra {

/**
 * @brief Where each part of the Versions dock sits: one column, top to bottom, that scrolls as a whole.
 *
 * The dock used to pin its parts to fixed spots (the rescued sessions to the bottom edge, the buttons above them,
 * the bounce card and the steps from the top), so on a short panel they ran into each other: the buttons sat on the
 * waveform and the steps' note ran under the rescued sessions (owner, 17 Dec 2026). Here every part takes the height
 * it needs, the parts follow one another with a gap, and when the column is taller than the dock it scrolls, so
 * nothing ever covers anything else. Pure: heights in, rectangles out, testable without a window.
 *
 * Order: the version (its name and when), its bounce, what you can do with it, its steps (or its notes and log),
 * then the rescued sessions, which belong to no version.
 */
struct VersionsDock {
    enum Part { Header = 0, Bounce, Actions, Detail, Rescued, PartCount };

    static constexpr float kTopPad = 22.0f;
    static constexpr float kBottomPad = 24.0f;
    static constexpr float kGap = 18.0f;          ///< between two parts that are both there
    static constexpr float kSideInset = 24.0f;    ///< the dock's left and right margin

    struct Input {
        AestraUI::NUIRect dock;                    ///< the visible dock, in window space
        std::array<float, PartCount> heights{};    ///< 0 = the part is not there (no bounce, no rescued sessions...)
        float scroll = 0.0f;                       ///< how far the column is scrolled down, clamped here
    };

    struct Result {
        std::array<AestraUI::NUIRect, PartCount> parts{};  ///< window space, scrolled; empty (0 x 0) when absent
        float contentHeight = 0.0f;                        ///< the whole column, pads included
        float maxScroll = 0.0f;                            ///< 0 when everything fits
        float scroll = 0.0f;                               ///< the scroll actually used (clamped)
        bool has(Part p) const { return parts[p].width > 0.0f && parts[p].height > 0.0f; }
    };

    static Result layout(const Input& in) {
        Result out;
        float y = kTopPad;
        bool first = true;
        std::array<float, PartCount> top{};
        for (int p = 0; p < PartCount; ++p) {
            const float h = std::max(0.0f, in.heights[p]);
            if (h <= 0.0f) continue;
            if (!first) y += kGap;
            top[p] = y;
            y += h;
            first = false;
        }
        out.contentHeight = y + kBottomPad;
        out.maxScroll = std::max(0.0f, out.contentHeight - in.dock.height);
        out.scroll = std::clamp(in.scroll, 0.0f, out.maxScroll);
        const float x = in.dock.x + kSideInset;
        const float w = std::max(0.0f, in.dock.width - kSideInset * 2.0f);
        for (int p = 0; p < PartCount; ++p) {
            const float h = std::max(0.0f, in.heights[p]);
            if (h <= 0.0f) continue;
            out.parts[p] = AestraUI::NUIRect(x, std::round(in.dock.y + top[p] - out.scroll), w, h);
        }
        return out;
    }

    /// How many lines @p text needs at @p width when each character is about @p charWidth wide. For parts whose
    /// height depends on wrapped copy before a renderer has measured it; the panel replaces it with the measured value.
    static int estimateLines(size_t characters, float width, float charWidth) {
        if (characters == 0 || width <= 0.0f || charWidth <= 0.0f) return characters == 0 ? 0 : 1;
        const float perLine = std::max(1.0f, std::floor(width / charWidth));
        return static_cast<int>(std::ceil(static_cast<float>(characters) / perLine));
    }

    /// True when @p a and @p b share any area (touching edges do not count).
    static bool overlaps(const AestraUI::NUIRect& a, const AestraUI::NUIRect& b) {
        return a.x < b.right() && b.x < a.right() && a.y < b.bottom() && b.y < a.bottom();
    }
};

} // namespace Aestra

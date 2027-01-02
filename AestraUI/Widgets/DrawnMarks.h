// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "../Core/NUISkin.h"
#include "../Core/NUIThemeSystem.h"
#include "../Graphics/NUIDepth.h"
#include "../Graphics/NUIRenderer.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace AestraUI {

/**
 * The small marks of the new look, drawn on whole pixels. A font's "+" sits low and between pixels, and so did the lines
 * and icons these replace: one arm came out thicker than the other (owner, 30 Dec 2026).
 */
namespace Marks {

/// A bar of @p w by @p h whole pixels, its middle as near (@p cx, @p cy) as whole pixels allow.
inline NUIRect bar(float cx, float cy, float w, float h) {
    return {std::floor(cx - w * 0.5f + 0.5f), std::floor(cy - h * 0.5f + 0.5f), w, h};
}

/// A minus @p size wide and @p weight thick. Keep both odd, or both even, so the plus has equal arms.
inline void minus(NUIRenderer& r, float cx, float cy, const NUIColor& ink, float size = 9.0f, float weight = 1.0f) {
    const NUIRect box = bar(cx, cy, size, size);
    r.fillRect({box.x, box.y + (size - weight) * 0.5f, size, weight}, ink);
}

inline void plus(NUIRenderer& r, float cx, float cy, const NUIColor& ink, float size = 9.0f, float weight = 1.0f) {
    const NUIRect box = bar(cx, cy, size, size);
    const float arm = (size - weight) * 0.5f;
    minus(r, cx, cy, ink, size, weight);
    r.fillRect({box.x + arm, box.y, weight, arm}, ink); // two halves: a see-through ink must not show a brighter middle
    r.fillRect({box.x + arm, box.y + arm + weight, weight, arm}, ink);
}

/// An arrow 7 wide and 9 tall with a one-pixel stem in its middle.
inline void arrow(NUIRenderer& r, float cx, float cy, bool up, const NUIColor& ink) {
    const NUIRect box = bar(cx, cy, 7.0f, 9.0f);
    r.fillRect({box.x + 3.0f, box.y, 1.0f, 9.0f}, ink);
    for (int i = 1; i <= 3; ++i) {
        const float y = up ? box.y + static_cast<float>(i) : box.bottom() - 1.0f - static_cast<float>(i);
        r.fillRect({box.x + 3.0f - static_cast<float>(i), y, 1.0f, 1.0f}, ink);
        r.fillRect({box.x + 3.0f + static_cast<float>(i), y, 1.0f, 1.0f}, ink);
    }
}

inline void pause(NUIRenderer& r, float cx, float cy, const NUIColor& ink) {
    const NUIRect box = bar(cx, cy, 11.0f, 11.0f);
    r.fillRect({box.x, box.y, 4.0f, 11.0f}, ink);
    r.fillRect({box.x + 7.0f, box.y, 4.0f, 11.0f}, ink);
}

inline void stop(NUIRenderer& r, float cx, float cy, const NUIColor& ink) { r.fillRect(bar(cx, cy, 10.0f, 10.0f), ink); }

/// A panel's edge you can drag: a hairline with a slim raised piece in its middle, lit while it is held.
inline void grip(NUIRenderer& r, float x, float top, float bottom, bool held) {
    const float left = std::floor(x);
    const NUIRect piece{left - 2.0f, std::round((top + bottom) * 0.5f - 20.0f), 5.0f, 40.0f};
    if (held) Depth::lightKey(r, piece, 2.5f);
    else Depth::key(r, piece, 2.5f);
}

/// A lane that holds more than it shows: its pads sink into the well at the end that has more, instead of being cut there.
inline void fadeCutEnds(NUIRenderer& r, const NUIRect& lane, float offset, float maxOffset) {
    const auto& t = NUIThemeManager::getInstance().getCurrentTheme();
    const NUIColor well = Skin::dark() ? t.timelineBed : t.backgroundPrimary;
    const float w = std::min(18.0f, lane.width * 0.25f);
    const auto end = [&](float x, float more, bool left) { // deeper the more there is that way, so it arrives with the scroll
        const NUIColor full = well.withAlpha(std::clamp(more / w, 0.0f, 1.0f)), none = well.withAlpha(0.0f);
        if (more <= 0.5f) return;
        r.fillRectGradient({x, lane.y, w, lane.height}, left ? full : none, left ? none : full, false);
        r.fillRect({left ? x - 4.0f : x + w, lane.y, 4.0f, lane.height}, full); // the clip rounds outward: nothing shows past the fade
    };
    end(lane.x, offset, true);
    end(lane.right() - w, maxOffset - offset, false);
}

/// "+ Track" and its like, centred in @p area: in the new look the plus is drawn, in Classic the words are the font's own.
inline void centredLabel(NUIRenderer& r, const std::string& text, const NUIRect& area, float fontSize, const NUIColor& ink) {
    if (!Skin::dark() || text.empty() || text[0] != '+' || (text.size() > 1 && text[1] != ' ')) {
        r.drawTextCentered(text, area, fontSize, ink);
        return;
    }
    const float cy = area.y + area.height * 0.5f;
    if (text.size() < 3) return plus(r, area.x + area.width * 0.5f, cy, ink);
    constexpr float kMark = 7.0f, kGap = 6.0f;
    const std::string words = text.substr(2);
    const float w = r.measureText(words, fontSize).width;
    const float x = std::round(area.x + (area.width - kMark - kGap - w) * 0.5f);
    plus(r, x + kMark * 0.5f, cy, ink, kMark);
    r.drawTextCentered(words, {x + kMark + kGap, area.y, w, area.height}, fontSize, ink);
}

} // namespace Marks
} // namespace AestraUI

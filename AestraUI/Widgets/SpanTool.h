// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIRenderer.h"
#include "NUIThemeSystem.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

/// The loop and selection tool the timeline and the piano roll share (owner, 22 Dec 2026): a bar in its own lane on top
/// of the ruler, an edge line at each end running to the bottom, and stripes through what is selected. Its ends resize
/// it, its middle moves it.
namespace AestraUI::SpanTool {

constexpr float kBarHeight = 13.0f;
constexpr float kLaneHeight = kBarHeight + 4.0f; ///< 2 px clear above and below
constexpr float kGrab = 12.0f;                   ///< how near an end the pointer takes that end
constexpr float kStripePeriod = 16.0f;

enum class Part { None, Start, End, Body };

/// Which part of a span the pointer is on. A span too short for two ends and a middle keeps its middle: the ends are
/// then taken from just outside it.
inline Part hit(float x, float startX, float endX) {
    if (endX <= startX || x <= startX - kGrab || x >= endX + kGrab) return Part::None;
    const float inside = (endX - startX) >= 3.0f * kGrab ? kGrab : 0.0f;
    if (x < startX + inside) return Part::Start;
    if (x > endX - inside) return Part::End;
    return Part::Body;
}

/// Stripes running up to the right, cut to @p area. They are fixed to @p anchorX (the span's start), so they travel with
/// the span as it is moved or scrolled instead of crawling through it.
inline std::vector<std::pair<NUIPoint, NUIPoint>> stripes(const NUIRect& area, float anchorX) {
    std::vector<std::pair<NUIPoint, NUIPoint>> out;
    if (area.width <= 0.0f || area.height <= 0.0f) return out;
    const float top = area.y, bottom = area.bottom();
    // One stripe is x = c - (y - top): it enters at the top at c and leaves at the bottom at c - height.
    const float first = anchorX + std::ceil((area.x - anchorX) / kStripePeriod) * kStripePeriod;
    for (float c = first; c - area.height < area.right(); c += kStripePeriod) {
        const float right = std::min(c, area.right()), left = std::max(c - area.height, area.x);
        if (right - left < 0.5f) continue;
        out.push_back({{left, std::min(bottom, top + (c - left))}, {right, top + (c - right)}});
    }
    return out;
}

/// The bar in the ruler. @p view is the visible stretch of that lane; @p lit is the part under the pointer.
inline void drawBar(NUIRenderer& renderer, const NUIRect& view, float startX, float endX, const NUIColor& fill, Part lit,
                    bool grips) {
    auto& theme = NUIThemeManager::getInstance();
    // Cut near the view before rounding: a long span at a close zoom is wider than the renderer's coordinates like.
    const float left = std::max(std::round(startX), view.x - 20.0f), right = std::min(std::round(endX), view.right() + 20.0f);
    if (right <= left) return;
    const float top = view.y + 2.0f;
    renderer.fillRoundedRect({left, top, right - left, kBarHeight}, 4.0f, lit == Part::Body ? theme.getColor("hoverSelected") : fill);
    if (!grips || endX - startX < 20.0f) return; // narrower than that, two grips would be one blot
    const auto grip = [&](float at, float inward, bool on) {
        const float x = std::round(at);
        if (x < view.x - 20.0f || x > view.right() + 20.0f) return;
        if (on) renderer.fillRoundedRect({inward > 0.0f ? x : x - 9.0f, top, 9.0f, kBarHeight}, 4.0f, theme.getColor("hoverSelected"));
        renderer.fillRoundedRect({x + inward * 4.5f - 1.0f, top + 3.0f, 2.0f, kBarHeight - 6.0f}, 1.0f,
                                 theme.getColor("selectedText").withAlpha(on ? 1.0f : 0.75f));
    };
    grip(startX, 1.0f, lit == Part::Start);
    grip(endX, -1.0f, lit == Part::End);
}

/// The span over the lanes or the notes: an edge line at each end, top to bottom, and stripes through it when it is
/// selected, in white (the owner's pick; the theme's text ink, so it shows on a light theme too). A loop that is only
/// running keeps quiet lines and no stripes.
inline void drawSpan(NUIRenderer& renderer, const NUIRect& view, float startX, float endX, bool selected) {
    if (endX <= startX || endX < view.x || startX > view.right()) return;
    const auto edge = NUIThemeManager::getInstance().getColor("textPrimary");
    const float left = std::max(startX, view.x), right = std::min(endX, view.right());
    if (selected) {
        const auto stripe = edge.withAlpha(0.12f);
        renderer.fillRect({left, view.y, right - left, view.height}, edge.withAlpha(0.05f));
        for (const auto& s : stripes({left, view.y, right - left, view.height}, startX)) renderer.drawLine(s.first, s.second, 3.0f, stripe);
    }
    for (const float at : {startX, endX}) {
        const float x = std::floor(at) + 0.5f;
        if (x >= view.x && x <= view.right()) renderer.drawLine({x, view.y}, {x, view.bottom()}, 1.0f, edge.withAlpha(selected ? 0.9f : 0.35f));
    }
}

} // namespace AestraUI::SpanTool

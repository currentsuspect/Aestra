// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Drawing pieces shared by the Palette plugin finder (UIMixerPluginDropdown) and its full list
// (UIPluginPalettePanel): an SVG glyph, a key cap, a chip. One copy, so the two surfaces stay one language.

#pragma once

#include "NUIIcon.h"
#include "NUIRenderer.h"
#include "SlotText.h"

#include <memory>
#include <string>
#include <unordered_map>

namespace AestraUI::PaletteDraw {

/// Draw @p svg (a string with static storage: the cache keys on its address) tinted @p color in @p at.
inline void icon(NUIRenderer& renderer, const char* svg, const NUIRect& at, const NUIColor& color) {
    static std::unordered_map<const char*, std::shared_ptr<NUIIcon>> cache;
    auto& glyph = cache[svg];
    if (!glyph)
        glyph = std::make_shared<NUIIcon>(svg);
    glyph->setIconSize(at.width, at.height);
    glyph->setColor(color);
    glyph->setBounds(at);
    glyph->onRender(renderer);
}

/// A key cap ("Tab", "Esc"), right-aligned at @p right and centred on @p midY. Returns its left edge.
inline float keyCap(NUIRenderer& renderer, const char* label, float right, float midY, const NUIColor& fill,
                    const NUIColor& ink) {
    constexpr float kFont = 10.0f;
    const float w = renderer.measureText(label, kFont).width + 10.0f;
    const NUIRect cap{right - w, midY - 8.0f, w, 16.0f};
    renderer.fillRoundedRect(cap, 4.0f, fill);
    renderer.drawTextCentered(label, cap, kFont, ink);
    return cap.x;
}

/// The width a chip with @p label takes at @p fontSize (text plus its side padding).
inline float chipWidth(NUIRenderer& renderer, const std::string& label, float fontSize, float padX = 10.0f) {
    return renderer.measureText(label, fontSize).width + padX * 2.0f;
}

/// A rounded chip with @p label centred in @p rect.
inline void chip(NUIRenderer& renderer, const NUIRect& rect, const std::string& label, float fontSize,
                 const NUIColor& fill, const NUIColor& ink, float radius = 4.0f) {
    renderer.fillRoundedRect(rect, radius, fill);
    renderer.drawTextCentered(label, rect, fontSize, ink);
}

inline constexpr const char* kSearchSvg =
    R"(<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><circle cx="11" cy="11" r="7"/><line x1="16" y1="16" x2="21" y2="21"/></svg>)";
inline constexpr const char* kCloseSvg =
    R"(<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round"><path d="M6 6l12 12M18 6L6 18"/></svg>)";
/// A solid star (the favourite mark): one silhouette, as the house rules want at 14px.
inline constexpr const char* kStarSvg =
    R"(<svg viewBox="0 0 24 24" fill="currentColor"><path d="M12 2.6l2.9 5.9 6.5.9-4.7 4.6 1.1 6.5L12 17.4l-5.8 3.1 1.1-6.5L2.6 9.4l6.5-.9z"/></svg>)";

} // namespace AestraUI::PaletteDraw

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "../AestraUI/Core/NUISkin.h"
#include "../AestraUI/Widgets/DrawnMarks.h"
#include "ArsenalRackLayout.h"
#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "../AestraUI/Graphics/NUIDepth.h"

#include <string>

namespace Aestra {

/// A group header in the Arsenal rack: "DRUMS  5 ————" (FD-27 point 2), drawn across the row width.
inline void drawArsenalGroupHeader(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& rect, const char* label, int count) {
    auto& theme = AestraUI::NUIThemeManager::getInstance();
    const auto muted = theme.getColor("textSecondary");
    const std::string text = AestraUI::Skin::label(label);
    const float y = rect.y + rect.height - 20.0f;
    constexpr float kInset = 16.0f; // the Arsenal's one content edge: pattern cards, length stepper, "+ Add a sound"
    renderer.drawText(text, {rect.x + kInset, y}, 10.0f, muted.withAlpha(0.8f));
    const float tw = renderer.measureText(text, 10.0f).width;
    const std::string n = std::to_string(count);
    renderer.drawText(n, {rect.x + kInset + tw + 10.0f, y}, 10.0f, muted.withAlpha(0.5f));
    const float lx = rect.x + kInset + tw + 10.0f + renderer.measureText(n, 10.0f).width + 10.0f;
    renderer.fillRect(AestraUI::NUIRect{lx, y + 6.0f, std::max(0.0f, rect.right() - lx), 1.0f}, theme.getColor("border").withAlpha(0.35f));
}

/// Every header of the rack that is in view, clipped to the list viewport.
inline void drawArsenalRackHeaders(AestraUI::NUIRenderer& renderer, const ArsenalRackLayout& rack,
                                   const AestraUI::NUIRect& viewport, float rackTop) {
    if (viewport.height <= 0.0f) return;
    renderer.setClipRect(viewport);
    for (const auto& item : rack.items) {
        if (item.kind == ArsenalRackItem::Kind::Header) {
            drawArsenalGroupHeader(renderer, AestraUI::NUIRect(viewport.x, rackTop + item.y, viewport.width, item.h),
                                   ArsenalRackLayout::groupLabel(item.group), item.count);
        }
    }
    renderer.clearClipRect();
}

/// The Arsenal's zoom: a sunk well holding minus, how many bars are on screen, plus, and Fit. Fit stands up while all of the
/// pattern shows; a minus or plus with nowhere to go is dim.
struct ArsenalZoomLook {
    AestraUI::NUIRect well, less, text, more, fit;
    std::string words;
    bool canLess = false, canMore = false, whole = true;
    int hover = -1; ///< 0 minus, 1 plus, 2 Fit
};
inline void drawArsenalZoom(AestraUI::NUIRenderer& renderer, const ArsenalZoomLook& z) {
    using namespace AestraUI;
    if (z.well.width <= 0.0f) return;
    auto& theme = NUIThemeManager::getInstance();
    const NUIColor ink = theme.getColor("textPrimary"), quiet = theme.getColor("textMuted");
    Depth::bed(renderer, z.well, buttonRadius(z.well.height), Depth::Cut::Shallow);
    const auto raised = [&](const NUIRect& r, bool hot) {
        const float radius = buttonRadius(r.height);
        if (Skin::dark()) return Depth::key(renderer, r, radius, hot);
        Depth::ObjectLook look;
        look.base = theme.getCurrentTheme().surfaceRaised;
        look.lightTop = hot ? 0.18f : 0.12f;
        look.shadeBottom = 0.14f;
        Depth::object(renderer, r, radius, look);
    };
    const auto middle = [](const NUIRect& r) { return NUIPoint{r.x + r.width * 0.5f, r.y + r.height * 0.5f}; };
    if (z.canLess) raised(z.less, z.hover == 0);
    if (z.canMore) raised(z.more, z.hover == 1);
    if (z.whole) raised(z.fit, false);
    Marks::minus(renderer, middle(z.less).x, middle(z.less).y, z.canLess ? ink : quiet.withAlpha(0.45f));
    Marks::plus(renderer, middle(z.more).x, middle(z.more).y, z.canMore ? ink : quiet.withAlpha(0.45f));
    if (z.text.width > 0.0f) {
        std::string words = z.words;
        if (renderer.measureText(words, 11.5f).width > z.text.width && words.size() > 5) words.resize(words.size() - 5); // no room for " bars"
        renderer.drawTextCentered(words, z.text, 11.5f, theme.getColor("textSecondary"));
    }
    renderer.drawTextCentered("Fit", z.fit, 11.5f, z.whole || z.hover == 2 ? ink : quiet);
}

/// A length control as the locked board draws it: one sunk well (no outline) with the value in the
/// middle and a quiet minus and plus either side, dimmed when that way is at its limit.
inline void drawArsenalStepper(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& dec, const AestraUI::NUIRect& value,
                               const AestraUI::NUIRect& inc, const std::string& text, bool decEnabled, bool incEnabled) {
    using namespace AestraUI;
    auto& theme = NUIThemeManager::getInstance();
    const auto& tp = theme.getCurrentTheme();
    const NUIColor glyph = theme.getColor("textSecondary").withAlpha(0.85f);
    const NUIColor off = theme.getColor("textDisabled");
    const float pillH = std::min(24.0f, dec.height), pillY = dec.y + (dec.height - pillH) * 0.5f;
    // The same sunk bed as the Fit | Scroll track beside it: it carries its own edge, so it still reads on the near-black panel body.
    Depth::bed(renderer, NUIRect(dec.x, pillY, inc.right() - dec.x, pillH), buttonRadius(pillH), Depth::Cut::Shallow);
    if (Skin::dark()) { // two keys in the well; one you cannot use lies flat
        const float k = pillH - 4.0f, decW = std::min(k + 2.0f, dec.width - 2.0f), incW = std::min(k + 2.0f, inc.width - 2.0f);
        const NUIRect less(dec.x + 2.0f, pillY + 2.0f, decW, k), more(inc.right() - 2.0f - incW, pillY + 2.0f, incW, k);
        if (decEnabled) Depth::key(renderer, less, 6.0f);
        if (incEnabled) Depth::key(renderer, more, 6.0f);
        // The same minus and plus as the song key's in the top bar, in the middle of the drawn keys.
        const NUIColor ink = theme.getColor("textPrimary");
        Marks::minus(renderer, less.x + less.width * 0.5f, less.y + less.height * 0.5f, decEnabled ? ink : off);
        Marks::plus(renderer, more.x + more.width * 0.5f, more.y + more.height * 0.5f, incEnabled ? ink : off);
        renderer.drawTextCentered(text, value, tp.fontSizeXS, ink);
        return;
    }
    renderer.drawTextCentered("\xE2\x88\x92", dec, tp.fontSizeS, decEnabled ? glyph : off);
    renderer.drawTextCentered(text, value, tp.fontSizeXS, theme.getColor("textPrimary").withAlpha(0.92f));
    renderer.drawTextCentered("+", inc, tp.fontSizeS, incEnabled ? glyph : off);
}

} // namespace Aestra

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

/// The Fit | Scroll segment switch as the board draws it: a sunk pill track, the chosen side a raised pill thumb.
inline void drawArsenalFitToggle(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& toggle, const AestraUI::NUIRect& fitRect,
                                 const AestraUI::NUIRect& scrollRect, bool fitToWidth, int hover = -1, float position = -1.0f) {
    using namespace AestraUI;
    if (toggle.width <= 0.0f) return;
    auto& theme = NUIThemeManager::getInstance();
    const float h = toggle.height, y = toggle.y + (toggle.height - h) * 0.5f;
    // The same sunk bed and lit thumb as the Arsenal | Timeline | Audition switcher, so the two read as one control.
    Depth::bed(renderer, {toggle.x, y, toggle.width, h}, buttonRadius(h), Depth::Cut::Shallow);
    const auto side = [&](const NUIRect& r, const char* text, bool on, bool hot) {
        if (r.width <= 0.0f) return;
        renderer.drawTextCentered(text, {r.x, y + 3.0f, r.width, h - 6.0f}, 11.0f,
                                  theme.getColor(on || hot ? "textPrimary" : "textMuted")); // hover lights the label, as in the title-bar switcher
    };
    const NUIRect fitCell{fitRect.x + 3.0f, y + 3.0f, fitRect.width - 6.0f, h - 6.0f};
    const NUIRect scrollCell{scrollRect.x + 3.0f, y + 3.0f, scrollRect.width - 6.0f, h - 6.0f};
    const NUIRect snapped = fitToWidth ? fitCell : scrollCell;
    // The thumb slides between the two cells (same speed as the title-bar switcher); position<0 means snap.
    NUIRect thumb = snapped;
    if (position >= 0.0f) {
        const float t = std::clamp(position, 0.0f, 1.0f);
        thumb.x = fitCell.x + (scrollCell.x - fitCell.x) * t;
        thumb.width = fitCell.width + (scrollCell.width - fitCell.width) * t;
    }
    Depth::ObjectLook look;
    look.base = theme.getCurrentTheme().surfaceRaised;
    look.lightTop = 0.12f;
    look.shadeBottom = 0.14f;
    Depth::object(renderer, thumb, buttonRadius(thumb.height), look);
    side(fitRect, "Fit", fitToWidth, hover == 0);
    side(scrollRect, "Scroll", !fitToWidth, hover == 1);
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

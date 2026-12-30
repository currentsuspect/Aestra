// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "../AestraUI/Core/NUIComponent.h"
#include "../AestraUI/Core/NUISkin.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Graphics/NUIDepth.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "../AestraUI/Widgets/PluginEditorKit.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace Aestra {

/// Settings > Look as pictures (approved drawing, 29 Dec 2026): what each choice looks like, instead of its name in a list.
/// One row of cards; a click picks one. Two kinds: a surface, drawn as a knob and two keys, and a palette, as four strips.
class LookCards : public AestraUI::NUIComponent {
public:
    struct Card {
        std::string label, note;
        AestraUI::NUISkin skin = AestraUI::NUISkin::Classic; ///< a surface card's own
        std::vector<AestraUI::NUIColor> strips;               ///< a palette card's; empty for a surface
    };

    LookCards(std::vector<Card> cards, float cardWidth) : m_cards(std::move(cards)), m_cardWidth(cardWidth) {}

    std::function<void(int)> onPicked;

    void setChosen(int index) { if (index != m_chosen) { m_chosen = index; repaint(); } }

    void onRender(AestraUI::NUIRenderer& r) override {
        const auto& t = AestraUI::NUIThemeManager::getInstance().getCurrentTheme();
        for (int i = 0; i < static_cast<int>(m_cards.size()); ++i) {
            const auto& card = m_cards[static_cast<size_t>(i)];
            const auto b = rectOf(i);
            const bool on = i == m_chosen;
            if (AestraUI::Skin::on()) {
                AestraUI::Depth::card(r, b, 8.0f, on);
            } else {
                r.fillRoundedRect(b, 8.0f, on ? t.surfaceRaised : t.surfaceTertiary);
                if (on) r.strokeRoundedRect(b, 8.0f, 1.4f, t.selectionEdge);
            }
            if (!on && i == m_hover) r.strokeRoundedRect(b, 8.0f, 1.0f, t.textPrimary.withAlpha(0.22f));
            const AestraUI::NUIRect picture(b.x + 9.0f, b.y + 9.0f, b.width - 18.0f, b.height - 41.0f);
            if (card.strips.empty()) paintSurface(r, picture, card.skin);
            else paintPalette(r, picture, card.strips);
            constexpr float kSize = 12.0f;
            const AestraUI::NUIRect line(b.x + 10.0f, b.bottom() - 27.0f, b.width - 20.0f, 20.0f);
            if (card.note.empty()) {
                r.drawTextCentered(card.label, line, kSize, t.textPrimary);
            } else {
                const float y = r.calculateTextY(line, kSize), w = r.measureText(card.note, 11.0f).width;
                r.drawText(card.label, {line.x, y}, kSize, t.textPrimary);
                if (r.measureText(card.label, kSize).width + w + 10.0f <= line.width)
                    r.drawText(card.note, {line.right() - w, r.calculateTextY(line, 11.0f)}, 11.0f, t.textSecondary);
            }
        }
    }

    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override {
        if (!isVisible() || !isEnabled()) return false;
        int over = -1;
        for (int i = 0; i < static_cast<int>(m_cards.size()); ++i)
            if (rectOf(i).contains(event.position)) over = i;
        if (over != m_hover) { m_hover = over; repaint(); }
        if (over < 0 || !event.pressed || event.button != AestraUI::NUIMouseButton::Left) return false;
        if (over != m_chosen && onPicked) onPicked(over);
        return true;
    }

    void onMouseLeave() override {
        if (m_hover >= 0) { m_hover = -1; repaint(); }
        AestraUI::NUIComponent::onMouseLeave();
    }

private:
    AestraUI::NUIRect rectOf(int index) const {
        const auto b = getBounds();
        constexpr float kGap = 12.0f;
        const float n = static_cast<float>(m_cards.size());
        const float w = std::floor(std::min(m_cardWidth, (b.width - kGap * (n - 1.0f)) / n));
        return {b.x + static_cast<float>(index) * (w + kGap), b.y + 8.0f, w, b.height - 16.0f}; // air under the section's line
    }

    // The three surfaces are told apart by their own drawing, whatever is on now, so the shades here are fixed.
    static void paintSurface(AestraUI::NUIRenderer& r, const AestraUI::NUIRect& p, AestraUI::NUISkin skin) {
        using AestraUI::NUIColor;
        const bool deep = skin == AestraUI::NUISkin::Tactile, classic = skin == AestraUI::NUISkin::Classic;
        r.fillRoundedRect(p, 5.0f, NUIColor::fromHex(0x060606));
        const AestraUI::NUIPoint c(p.x + p.width * 0.34f, p.center().y);
        const NUIColor ink = NUIColor::fromHex(0xebe7e3), light = NUIColor::fromHex(0xd1ceca);
        const float start = 0.75f * 3.14159265f, sweep = 1.5f * 3.14159265f, radius = 18.0f;
        AestraUI::EditorKit::drawArc(r, c, radius, start, start + sweep, 3.0f, NUIColor::fromHex(0x333231));
        AestraUI::EditorKit::drawArc(r, c, radius, start, start + sweep * 0.68f, 3.0f, light);
        if (deep) r.fillRoundedRectVertical({c.x - 13.0f, c.y - 13.0f, 26.0f, 26.0f}, 13.0f, NUIColor::fromHex(0x595857), NUIColor::fromHex(0x302f2e));
        if (!classic) {
            const float a = start + sweep * 0.68f;
            r.drawLine({c.x + std::cos(a) * 5.0f, c.y + std::sin(a) * 5.0f}, {c.x + std::cos(a) * 11.0f, c.y + std::sin(a) * 11.0f}, 2.2f, ink);
        }
        const float kx = p.x + p.width * 0.52f, ky = c.y - 13.0f;
        if (deep) {
            r.fillRoundedRect({kx - 4.0f, ky - 3.0f, 66.0f, 33.0f}, 8.0f, NUIColor::white().withAlpha(0.18f));
            r.fillRoundedRect({kx - 4.0f, ky - 4.0f, 66.0f, 33.0f}, 8.0f, NUIColor::fromHex(0x020202));
        }
        for (int i = 0; i < 2; ++i) {
            const AestraUI::NUIRect key(kx + static_cast<float>(i) * 31.0f, ky, 27.0f, 25.0f);
            if (deep) r.fillRoundedRectVertical(key, 6.0f, NUIColor::fromHex(0x474645), NUIColor::fromHex(0x343332));
            else if (classic) r.strokeRoundedRect(key, 5.0f, 1.0f, NUIColor::fromHex(0x474645));
            else r.fillRoundedRect(key, 6.0f, NUIColor::fromHex(0x3b3a39));
            const auto m = key.center();
            if (i == 1) r.fillRect({m.x - 4.0f, m.y - 4.0f, 8.0f, 8.0f}, ink);
            else for (int row = 0; row < 9; ++row) // the play triangle, a line at a time
                r.fillRect({m.x - 3.0f, m.y - 4.5f + static_cast<float>(row), 8.0f - std::abs(static_cast<float>(row) - 4.0f) * 2.0f + 0.5f, 1.0f}, NUIColor::fromHex(0x5fc98a));
        }
    }

    static void paintPalette(AestraUI::NUIRenderer& r, const AestraUI::NUIRect& p, const std::vector<AestraUI::NUIColor>& strips) {
        const float w = p.width / static_cast<float>(strips.size());
        for (size_t i = 0; i < strips.size(); ++i) {
            const float x0 = std::round(p.x + w * static_cast<float>(i)), x1 = std::round(p.x + w * static_cast<float>(i + 1));
            const bool first = i == 0, last = i + 1 == strips.size();
            const AestraUI::NUIRect strip(x0, p.y, x1 - x0, p.height);
            if (!first && !last) { r.fillRect(strip, strips[i]); continue; }
            r.fillRoundedRect(strip, 5.0f, strips[i]); // round outside, square where it meets the next
            r.fillRect({first ? x0 + 6.0f : x0, p.y, strip.width - 6.0f, p.height}, strips[i]);
        }
    }

    std::vector<Card> m_cards;
    float m_cardWidth;
    int m_chosen = -1;
    int m_hover = -1;
};

} // namespace Aestra

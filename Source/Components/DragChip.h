// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// What the pointer carries during a drag: one small floating card, the same for a sound, a pattern and a plugin. It
// grows in when the drag starts, steps aside while the target draws the landing itself (the timeline shows the clip),
// and on release either folds away into the target or, when nothing took it, travels back to where it was picked up.
// The window owns one and draws it last.
#pragma once

#include "../AestraUI/Core/NUIDragDrop.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Core/NUIGlyphs.h"
#include "../AestraUI/Core/PanelMotion.h"
#include "../AestraUI/Graphics/NUIDepth.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "../AestraUI/Widgets/PaletteDraw.h"
#include "TextFit.h"

#include <algorithm>
#include <chrono>
#include <string>

namespace Aestra {

class DragChip {
public:
    void render(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& window) {
        using namespace AestraUI;
        const auto& drag = NUIDragDropManager::getInstance();
        const auto now = std::chrono::steady_clock::now();
        const float dt = std::min(0.05f, std::chrono::duration<float>(now - m_last).count()); // a stall must not skip the motion
        m_last = now;

        const bool held = drag.isDragging() && drag.hasDragStarted();
        if (held) {
            m_type = drag.getDragData().type;
            m_name = drag.getDragData().displayName;
            m_at = drag.getDragPosition();
            m_from = drag.getDragStartPosition();
            m_refused = drag.getCurrentFeedback() == DropFeedback::Invalid;
            m_returning = false;
            if (drag.targetShowsLanding()) m_motion.close();
            else m_motion.open();
        } else if (m_wasHeld) {
            m_returning = !drag.lastDropAccepted() && !m_motion.hidden();
            m_back = 0.0f;
            m_motion.close();
        }
        m_wasHeld = held;

        const auto& t = NUIThemeManager::getInstance().getCurrentTheme();
        m_motion.setDurations(t.durationFast, m_returning ? kReturnMs : t.durationFast);
        m_motion.update(dt);
        if (m_motion.hidden()) return;

        NUIPoint at = m_at;
        if (m_returning) {
            m_back = std::min(1.0f, m_back + dt * 1000.0f / kReturnMs);
            const float e = 1.0f - (1.0f - m_back) * (1.0f - m_back) * (1.0f - m_back);
            at = {m_at.x + (m_from.x - m_at.x) * e, m_at.y + (m_from.y - m_at.y) * e};
        }
        paint(renderer, window, at);
    }

private:
    static constexpr float kReturnMs = 240.0f;
    static constexpr float kH = 32.0f, kPad = 10.0f, kGlyph = 14.0f, kMaxText = 200.0f;

    void paint(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& window, const AestraUI::NUIPoint& at) const {
        using namespace AestraUI;
        const auto& t = NUIThemeManager::getInstance().getCurrentTheme();
        const std::string name = ellipsizeEnd(renderer, m_name, t.fontSizeS, kMaxText);
        const float w = kPad + kGlyph + 8.0f + renderer.measureText(name, t.fontSizeS).width + kPad + 2.0f;

        // Beside the pointer, never under it, and never off the window.
        NUIRect card{at.x + 14.0f, at.y + 12.0f, w, kH};
        if (card.right() > window.right() - 6.0f) card.x = at.x - 14.0f - w;
        if (card.bottom() > window.bottom() - 6.0f) card.y = at.y - 12.0f - kH;
        const float s = m_motion.scale();
        card = {card.x + card.width * (1.0f - s) * 0.5f, card.y + kH * (1.0f - s) * 0.5f, card.width * s, kH * s};

        const float base = renderer.opacityBase();
        renderer.setOpacityBase(base * m_motion.amount());
        Depth::floatingCard(renderer, card, Depth::Radius::medium, t.surfaceTertiary);
        // Where it cannot go it only goes quiet: no badge, no red.
        glyph(renderer, {card.x + kPad, card.y + (card.height - kGlyph) * 0.5f, kGlyph, kGlyph},
              m_refused ? t.textDisabled : t.textSecondary);
        const NUIRect text{card.x + kPad + kGlyph + 8.0f, card.y, card.width, card.height};
        renderer.drawText(name, {text.x, renderer.calculateTextY(text, t.fontSizeS)}, t.fontSizeS,
                          m_refused ? t.textMuted : t.textPrimary);
        renderer.setOpacityBase(base);
    }

    /// A waveform, a few notes or a knob: what is being carried, in one ink.
    void glyph(AestraUI::NUIRenderer& r, const AestraUI::NUIRect& b, const AestraUI::NUIColor& ink) const {
        using namespace AestraUI;
        switch (m_type) {
        case DragDataType::Pattern:
        case DragDataType::MidiClip:
            r.fillRoundedRect({b.x, b.y + 9.0f, 6.0f, 3.0f}, 1.5f, ink);
            r.fillRoundedRect({b.x + 4.0f, b.y + 5.5f, 6.0f, 3.0f}, 1.5f, ink);
            r.fillRoundedRect({b.x + 8.0f, b.y + 2.0f, 6.0f, 3.0f}, 1.5f, ink);
            break;
        case DragDataType::Project: PaletteDraw::icon(r, Glyphs::kAestraMark, b, ink); break;
        case DragDataType::Plugin: {
            const NUIPoint c{b.x + kGlyph * 0.5f, b.y + kGlyph * 0.5f};
            r.strokeCircle(c, 5.5f, 1.5f, ink);
            r.drawLine(c, {c.x + 2.6f, c.y - 2.6f}, 1.5f, ink);
            break;
        }
        default: {
            static constexpr float bars[] = {5.0f, 11.0f, 14.0f, 8.0f};
            for (int i = 0; i < 4; ++i)
                r.fillRoundedRect({b.x + static_cast<float>(i) * 4.0f, b.y + (kGlyph - bars[i]) * 0.5f, 2.0f, bars[i]}, 1.0f, ink);
        }
        }
    }

    AestraUI::PanelMotion m_motion;
    std::chrono::steady_clock::time_point m_last{};
    AestraUI::DragDataType m_type{AestraUI::DragDataType::None};
    std::string m_name;
    AestraUI::NUIPoint m_at, m_from;
    float m_back{0.0f};
    bool m_wasHeld{false}, m_refused{false}, m_returning{false};
};

} // namespace Aestra

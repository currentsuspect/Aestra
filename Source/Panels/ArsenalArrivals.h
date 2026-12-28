// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// How a sound arrives in the Arsenal: the row a drop would make, the line a dragged row would land on, and the row
// that is loading or has just landed. The same idea as the timeline's (TimelineLanding.h): what is held, loading and
// landed is one thing in one place, and it settles without bouncing or glowing.
#pragma once

#include "ArsenalRackLayout.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Graphics/NUIDepth.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "../Components/TextFit.h"
#include "../Components/TimelineLanding.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <string>

namespace Aestra {

/// Where a sound dropped on open floor becomes a row: a row-sized card in the space kept under the add line, or at the
/// bottom of the list when that space is scrolled away.
inline AestraUI::NUIRect arsenalLandingSlot(const AestraUI::NUIRect& viewport, float addLineBottom) {
    constexpr float h = ArsenalRackLayout::kRowH, gap = 6.0f;
    const float lowest = viewport.bottom() - h - gap;
    return {viewport.x, std::max(viewport.y, std::min(addLineBottom + gap, lowest)), viewport.width, h};
}

inline void drawArsenalLandingSlot(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& slot, const std::string& name,
                                   Audio::UnitGroup group) {
    using namespace AestraUI;
    const auto& t = NUIThemeManager::getInstance().getCurrentTheme();
    Depth::floatingCard(renderer, slot, 6.0f, t.backgroundSecondary); // the fill its row will have
    renderer.fillRoundedRect({slot.x, slot.y + 8.0f, 5.0f, slot.height - 16.0f}, 2.5f, t.textSecondary); // a row's colour strip, not yet given one
    const std::string where = group == Audio::UnitGroup::Unknown ? std::string("New sampler")
                                                                 : std::string("New sampler in ") + ArsenalRackLayout::groupLabel(group);
    const float x = slot.x + 42.0f, room = std::max(0.0f, slot.width - 58.0f);
    renderer.drawText(ellipsizeEnd(renderer, name, t.fontSizeS, room), {x, slot.y + 7.0f}, t.fontSizeS, t.textPrimary);
    renderer.drawText(ellipsizeEnd(renderer, where, t.fontSizeXS, room), {x, slot.y + 25.0f}, t.fontSizeXS, t.textSecondary);
}

/// The line a dragged row lands on, @p y from the top of the rack.
inline void drawArsenalInsertLine(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& viewport, float y) {
    if (y < viewport.y - 2.0f || y > viewport.bottom() + 2.0f) return;
    const auto ink = AestraUI::NUIThemeManager::getInstance().getCurrentTheme().textPrimary;
    renderer.fillRoundedRect({viewport.x + 4.0f, y - 1.0f, viewport.width - 8.0f, 2.0f}, 1.0f, ink);
    renderer.fillCircle({viewport.x + 4.0f, y}, 3.5f, ink);
}

/// Rows that are loading a sound, or have just been given one.
class ArsenalArrivals {
public:
    void loading(Audio::UnitID unit) { m_rows[unit] = {std::chrono::steady_clock::now(), false}; }
    /// The load ended. Only a row that got its sound is lit; one that did not simply stops.
    void loaded(Audio::UnitID unit, bool ok) {
        if (ok) m_rows[unit] = {std::chrono::steady_clock::now(), true};
        else m_rows.erase(unit);
    }

    /// Draws over the rows. True while anything is still moving (the panel repaints).
    template <typename Rows>
    bool draw(AestraUI::NUIRenderer& renderer, const Rows& rows, const AestraUI::NUIRect& viewport) {
        if (m_rows.empty()) return false;
        const auto now = std::chrono::steady_clock::now();
        renderer.setClipRect(viewport);
        for (auto it = m_rows.begin(); it != m_rows.end();) {
            const float age = std::chrono::duration<float>(now - it->second.since).count();
            const float light = Audio::TimelineLanding::settleLight(age);
            if (it->second.landed && light <= 0.0f) {
                it = m_rows.erase(it);
                continue;
            }
            for (const auto& row : rows) {
                if (!row || row->getUnitId() != it->first) continue;
                const AestraUI::NUIRect r = row->getBounds();
                if (it->second.landed) renderer.fillRoundedRect(r, 6.0f, AestraUI::NUIColor(1.0f, 1.0f, 1.0f, light));
                else if (age > kQuietSeconds) drawWorking(renderer, r, age - kQuietSeconds);
            }
            ++it;
        }
        renderer.clearClipRect();
        return !m_rows.empty();
    }

private:
    static constexpr float kQuietSeconds = 0.15f; ///< most sounds load quicker than this: they show no bar at all
    struct Arrival {
        std::chrono::steady_clock::time_point since;
        bool landed = false;
    };

    /// A short bar travelling along the row's lower edge: the decoder does not say how far it is, so nothing pretends to.
    static void drawWorking(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& row, float t) {
        const auto ink = AestraUI::NUIThemeManager::getInstance().getCurrentTheme().textPrimary;
        const AestraUI::NUIRect track{row.x + 12.0f, row.bottom() - 4.0f, row.width - 24.0f, 2.0f};
        const float w = track.width * 0.22f, pos = 0.5f - 0.5f * std::cos(t * 3.2f);
        renderer.fillRoundedRect(track, 1.0f, ink.withAlpha(0.12f));
        renderer.fillRoundedRect({track.x + (track.width - w) * pos, track.y, w, 2.0f}, 1.0f, ink.withAlpha(0.7f));
    }

    std::map<Audio::UnitID, Arrival> m_rows;
};

} // namespace Aestra

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIComponent.h"
#include "NUIDepth.h"
#include "NUIRenderer.h"
#include "NUISkin.h"
#include "NUIThemeSystem.h"
#include "TextFit.h"
#include "../../AestraUI/Graphics/ButtonShape.h"

#include <algorithm>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace Aestra {
namespace Audio {

/**
 * @brief A quiet segmented switch (clip editor): a filled track, the chosen option raised on it. No outline, no glow.
 *
 * It only changes when an option is clicked (or select() is called): nothing else moves it.
 */
class ClipSwitch final : public AestraUI::NUIComponent {
public:
    explicit ClipSwitch(std::vector<std::string> options) : m_options(std::move(options)) {}

    size_t selected() const { return m_selected; }
    /// From the model: no callback.
    void setSelected(size_t index) {
        if (index < m_options.size() && index != m_selected) {
            m_selected = index;
            repaint();
        }
    }
    /// As a click does: sets and tells.
    void choose(size_t index) {
        if (index >= m_options.size() || index == m_selected)
            return;
        m_selected = index;
        repaint();
        if (onChange)
            onChange(index);
    }
    const std::vector<std::string>& options() const { return m_options; }
    /// The option's cell, in this switch's parent's coordinates (what a click on it would hit).
    AestraUI::NUIRect cellRect(size_t index) const {
        const auto b = getBounds();
        const float w = (b.width - kPad * 2.0f) / static_cast<float>(std::max<size_t>(1, m_options.size()));
        return {b.x + kPad + w * static_cast<float>(index), b.y + kPad, w, b.height - kPad * 2.0f};
    }

    std::function<void(size_t)> onChange;

    void onRender(AestraUI::NUIRenderer& renderer) override {
        if (!isVisible())
            return;
        auto& theme = AestraUI::NUIThemeManager::getInstance();
        const auto b = getBounds();
        const bool skin = AestraUI::Skin::dark();
        if (skin) AestraUI::Depth::bed(renderer, b, AestraUI::buttonRadius(b.height) + kPad * 0.5f);
        else renderer.fillRoundedRect(b, AestraUI::buttonRadius(b.height), theme.getColor("surfaceTertiary"));
        for (size_t i = 0; i < m_options.size(); ++i) {
            const auto cell = cellRect(i);
            const bool on = i == m_selected;
            if (on && skin)
                AestraUI::Depth::key(renderer, cell, AestraUI::buttonRadius(cell.height));
            else if (on)
                renderer.fillRoundedRect(cell, AestraUI::buttonRadius(cell.height), theme.getColor("surfaceRaised"));
            const std::string text = AestraUI::ellipsizeEnd(renderer, m_options[i], 12.0f, std::max(0.0f, cell.width - 8.0f));
            renderer.drawTextCentered(text, cell, 12.0f, theme.getColor(on ? "textPrimary" : "textSecondary"));
        }
        setDirty(false);
    }

    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override {
        if (!isVisible() || !isEnabled() || !getBounds().contains(event.position))
            return false;
        if (event.pressed && event.button == AestraUI::NUIMouseButton::Left) {
            for (size_t i = 0; i < m_options.size(); ++i)
                if (cellRect(i).contains(event.position)) {
                    choose(i);
                    break;
                }
        }
        return true;
    }

private:
    static constexpr float kPad = 3.0f;
    std::vector<std::string> m_options;
    size_t m_selected{0};
};

} // namespace Audio
} // namespace Aestra

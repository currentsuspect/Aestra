// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIComponent.h"
#include "NUIDoubleClick.h"

#include <functional>
#include <string>

namespace Aestra {
namespace Audio {

/**
 * @brief A knob in the clip editor (CE-3), drawn as the locked Ember knob (EditorKit::drawEmberKnob, small).
 *
 * Drag up or down to turn it (Shift for fine), double-click to reset. It reports every move while you turn it
 * (onChange, so you hear it) and the start and end of each gesture (onBegin / onEnd), so a whole turn is one
 * undo step. Disabled, it draws dimmed and ignores the mouse.
 */
class ClipKnob final : public AestraUI::NUIComponent {
public:
    using Format = std::function<std::string(float)>;
    ClipKnob(std::string label, float minimum, float maximum, float defaultValue, bool bipolar, Format format);

    void setValue(float value); ///< from the model: no callbacks
    void setRange(float minimum, float maximum); ///< e.g. a fade that may run the clip's length
    float value() const { return m_value; }
    bool isTurning() const { return m_dragging; }

    std::function<void()> onBegin;
    std::function<void(float)> onChange;
    std::function<void()> onEnd;

    void onRender(AestraUI::NUIRenderer& renderer) override;
    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override;

private:
    /// Move to @p value and report it. @p notifyEvenIfUnchanged is the double-click reset:
    /// the value may already sit at the default while a multi-selection still holds others.
    void turnTo(float value, bool notifyEvenIfUnchanged = false);

    std::string m_label;
    float m_min, m_max, m_default;
    bool m_bipolar;
    Format m_format;
    float m_value;
    bool m_dragging{false};
    bool m_hovered{false};
    float m_lastY{0.0f};
    AestraUI::NUIDoubleClickTracker m_clicks;
};

} // namespace Audio
} // namespace Aestra

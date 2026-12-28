// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "ClipKnob.h"

#include "NUIRenderer.h"
#include "Widgets/PluginEditorKit.h"

#include <algorithm>
#include <cmath>

using namespace AestraUI;

namespace Aestra {
namespace Audio {

namespace {
constexpr float kPixelsForFullTurn = 160.0f; // a full sweep in 160 px; Shift makes it five times finer
}

ClipKnob::ClipKnob(std::string label, float minimum, float maximum, float defaultValue, bool bipolar, Format format)
    : m_label(std::move(label)), m_min(minimum), m_max(maximum), m_default(defaultValue), m_bipolar(bipolar),
      m_format(std::move(format)), m_value(defaultValue) {}

void ClipKnob::setValue(float value) {
    value = std::clamp(value, m_min, m_max);
    if (value == m_value)
        return;
    m_value = value;
    repaint();
}

void ClipKnob::setRange(float minimum, float maximum) {
    if (!(maximum > minimum) || (minimum == m_min && maximum == m_max))
        return;
    m_min = minimum;
    m_max = maximum;
    m_default = std::clamp(m_default, m_min, m_max);
    m_value = std::clamp(m_value, m_min, m_max);
    repaint();
}

void ClipKnob::turnTo(float value, bool notifyEvenIfUnchanged) {
    value = std::clamp(value, m_min, m_max);
    if (value == m_value && !notifyEvenIfUnchanged)
        return;
    m_value = value;
    repaint();
    if (onChange)
        onChange(m_value);
}

void ClipKnob::onRender(NUIRenderer& renderer) {
    if (!isVisible())
        return;
    const auto b = getBounds();
    const float norm = m_max > m_min ? (m_value - m_min) / (m_max - m_min) : 0.0f;
    const auto state = !isEnabled() ? EditorKit::ControlState::Disabled
                       : m_dragging ? EditorKit::ControlState::Drag
                       : m_hovered  ? EditorKit::ControlState::Hover
                                    : EditorKit::ControlState::Idle;
    EditorKit::drawEmberKnob(renderer, {b.x, b.y}, EditorKit::KnobSize::Small, norm, m_label,
                             m_format ? m_format(m_value) : std::string(), state, m_bipolar, !isEnabled());
    setDirty(false);
}

bool ClipKnob::onMouseEvent(const NUIMouseEvent& event) {
    if (!isVisible() || !isEnabled()) {
        m_dragging = false;
        return false;
    }
    const auto b = getBounds();
    const bool inside = b.contains(event.position);
    if (!event.cursorCaptured && inside != m_hovered) {
        m_hovered = inside;
        repaint();
    }
    if (!inside && !m_dragging)
        return false;
    if (event.pressed && event.button == NUIMouseButton::Left) {
        if (m_clicks.registerPress() || event.doubleClick) { // the platform never fills doubleClick: pair presses
            if (onBegin)
                onBegin();
            turnTo(m_default, true); // reset is explicit: notify even if the displayed value is already there
            if (onEnd)
                onEnd();
            return true;
        }
        m_dragging = true;
        m_lastY = event.position.y;
        if (onBegin)
            onBegin();
        repaint();
        return true;
    }
    if (event.released && event.button == NUIMouseButton::Left && m_dragging) {
        m_dragging = false;
        if (onEnd)
            onEnd();
        repaint();
        return true;
    }
    if (m_dragging && event.button == NUIMouseButton::None) {
        const float dy = m_lastY - event.position.y; // up turns it up
        m_lastY = event.position.y;
        const bool fine = static_cast<bool>(event.modifiers & NUIModifiers::Shift);
        turnTo(m_value + dy / kPixelsForFullTurn * (m_max - m_min) * (fine ? 0.2f : 1.0f));
        return true;
    }
    return inside;
}

} // namespace Audio
} // namespace Aestra

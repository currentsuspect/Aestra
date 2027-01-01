// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "NUICoreWidgets.h"

#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include <algorithm>
#include <cmath>

namespace AestraUI {

NUIToggle::NUIToggle()
    : state_(State::Off), animated_(true), hovered_(false) {}

void NUIToggle::onRender(NUIRenderer& renderer)
{
    if (!isVisible()) return;

    auto bounds = getBounds();
    auto& themeManager = NUIThemeManager::getInstance();
    const auto& theme = themeManager.getCurrentTheme();

    // Dimensions
    float width = 40.0f;
    float height = 24.0f;
    // Centered vertically in the allocated bounds
    float x = bounds.x; 
    float y = bounds.y + (bounds.height - height) / 2.0f;
    
    NUIRect toggleRect(x, y, width, height);
    float radius = height / 2.0f;

    bool on = (state_ == State::On);
    
    // Colors
    auto trackColor = on ? theme.toggleActive : theme.toggleDefault;
    if (pressed_) {
        trackColor = on ? theme.primaryPressed : theme.pressed;
    } else if (hovered_) {
        trackColor = on ? theme.primaryHover : theme.toggleHover;
    }
    if (!isEnabled() || state_ == State::Disabled) {
        trackColor = trackColor.withAlpha(0.38f);
    }
    auto knobColor = on ? theme.textOnPrimary : theme.textPrimary;
    
    // Draw Track
    renderer.fillRoundedRect(toggleRect, radius, trackColor);
    renderer.strokeRoundedRect(toggleRect, radius, isFocused() ? 1.5f : theme.layout.dividerWidth,
                               isFocused() ? theme.focusRing : theme.borderStrong);

    // Draw Knob
    float knobPadding = 3.0f;
    float knobSize = height - (knobPadding * 2.0f);
    
    float knobXOff = x + knobPadding;
    float knobXOn = x + width - knobSize - knobPadding;
    
    // Simple animation interpolation could be done here if we had an animation timer
    // For now, just snap or use simplistic logic
    float knobX = on ? knobXOn : knobXOff;
    
    NUIRect knobRect(knobX, y + knobPadding, knobSize, knobSize);
    renderer.fillRoundedRect(knobRect, knobSize / 2.0f, knobColor);
}

bool NUIToggle::onMouseEvent(const NUIMouseEvent& event)
{
    if (!isVisible() || !isEnabled() || state_ == State::Disabled)
        return false;

    const bool inside = containsPoint(event.position);

    if (event.button == NUIMouseButton::Left) {
        if (event.pressed && inside) {
            pressed_ = true;
            setFocused(true);
            repaint();
            return true;
        }
        if (event.released && pressed_) {
            pressed_ = false;
            if (inside) {
                setOn(!isOn());
                if (onToggle_) {
                    onToggle_(isOn());
                }
            }
            repaint();
            return true;
        }
    }
    return false;
}

void NUIToggle::onMouseEnter()
{
    hovered_ = true;
    updateVisualState();
}

void NUIToggle::onMouseLeave()
{
    hovered_ = false;
    updateVisualState();
}

void NUIToggle::setState(State state)
{
    if (state_ == state)
        return;
    state_ = state;
    repaint();
}

void NUIToggle::setAnimated(bool animated)
{
    animated_ = animated;
}

void NUIToggle::setOnToggle(std::function<void(bool)> callback)
{
    onToggle_ = std::move(callback);
}

void NUIToggle::setOn(bool enabled)
{
    setState(enabled ? State::On : State::Off);
}

void NUIToggle::updateVisualState()
{
    repaint();
}

} // namespace AestraUI

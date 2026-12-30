// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "NUICoreWidgets.h"

#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "../Graphics/NUIDepth.h"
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
    if (Skin::dark() && isEnabled() && state_ != State::Disabled) {
        Depth::toggle(renderer, toggleRect, on);
        if (isFocused()) renderer.strokeRoundedRect(toggleRect, radius, 1.5f, theme.focusRing);
        return;
    }
    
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

NUITextField::NUITextField()
{
    setPlaceholder("");
}

void NUITextField::setPlaceholder(const std::string& text)
{
    placeholder_ = text;
    repaint();
}

void NUITextField::onRender(NUIRenderer& renderer)
{
    NUITextInput::onRender(renderer);
    if (getText().empty() && !placeholder_.empty() && !isFocused())
    {
        (void)renderer;
        // Placeholder text rendering to be implemented with text renderer
    }
}

NUIMeter::NUIMeter()
    : decayRate_(0.75f), holdEnabled_(false)
{
    setChannelCount(2);
}

void NUIMeter::onRender(NUIRenderer& renderer)
{
    (void)renderer;
}

void NUIMeter::onUpdate(double deltaTime)
{
    if (!holdEnabled_)
    {
        const float decayAmount = static_cast<float>(deltaTime) * decayRate_;
        for (auto& channel : channels_)
        {
            channel.peak = std::max(0.0f, channel.peak - decayAmount);
            channel.rms = std::max(0.0f, channel.rms - decayAmount);
        }
    }
}

void NUIMeter::setChannelCount(size_t count)
{
    channels_.resize(count);
    repaint();
}

void NUIMeter::setLevels(size_t channel, float peak, float rms)
{
    if (channel >= channels_.size())
        return;

    channels_[channel].peak = std::clamp(peak, 0.0f, 1.0f);
    channels_[channel].rms = std::clamp(rms, 0.0f, 1.0f);
    repaint();
}

NUIMeter::ChannelLevel NUIMeter::getLevels(size_t channel) const
{
    if (channel >= channels_.size())
        return {};
    return channels_[channel];
}

void NUIMeter::setDecayRate(float rate)
{
    decayRate_ = std::max(0.0f, rate);
}

void NUIMeter::setHoldEnabled(bool enabled)
{
    holdEnabled_ = enabled;
}

NUIScrollView::NUIScrollView()
    : contentSize_{0.0f, 0.0f}, scrollOffset_{0.0f, 0.0f}, direction_(Direction::Both)
{
}

void NUIScrollView::onRender(NUIRenderer& renderer)
{
    (void)renderer;
}

bool NUIScrollView::onMouseEvent(const NUIMouseEvent& event)
{
    // Map legacy scroll fields: use wheelDelta as vertical scroll amount
    if (event.wheelDelta != 0.0f)
    {
        NUIPoint newOffset = scrollOffset_;
        newOffset.x -= 0.0f; // horizontal wheel not available in core event
        newOffset.y -= event.wheelDelta;
        setScrollOffset(newOffset);
        return true;
    }
    return false;
}

void NUIScrollView::setContentSize(const NUISize& size)
{
    contentSize_ = size;
    setScrollOffset(scrollOffset_);
}

void NUIScrollView::setScrollOffset(const NUIPoint& offset)
{
    scrollOffset_ = clampOffset(offset);
    repaint();
}

void NUIScrollView::setDirection(Direction direction)
{
    direction_ = direction;
}

NUIPoint NUIScrollView::clampOffset(const NUIPoint& offset) const
{
    NUIPoint clamped = offset;
    const float maxX = std::max(0.0f, contentSize_.width - getWidth());
    const float maxY = std::max(0.0f, contentSize_.height - getHeight());

    if (direction_ == Direction::Vertical)
    {
        clamped.x = 0.0f;
    }
    else
    {
        clamped.x = std::clamp(clamped.x, 0.0f, maxX);
    }

    if (direction_ == Direction::Horizontal)
    {
        clamped.y = 0.0f;
    }
    else
    {
        clamped.y = std::clamp(clamped.y, 0.0f, maxY);
    }
    return clamped;
}

NUIPanel::NUIPanel()
    : backgroundColor_(NUIColor::fromHex(0x121216ff)),
      borderColor_(NUIColor::fromHex(0x1e1e24ff)),
      variant_(Variant::Plain)
{
}

void NUIPanel::onRender(NUIRenderer& renderer)
{
    (void)renderer;
}

void NUIPanel::setBackgroundColor(const NUIColor& color)
{
    backgroundColor_ = color;
    repaint();
}

void NUIPanel::setBorderColor(const NUIColor& color)
{
    borderColor_ = color;
    repaint();
}

void NUIPanel::setVariant(Variant variant)
{
    variant_ = variant;
    repaint();
}

NUIPopupMenu::NUIPopupMenu() = default;

void NUIPopupMenu::onRender(NUIRenderer& renderer)
{
    (void)renderer;
}

bool NUIPopupMenu::onMouseEvent(const NUIMouseEvent& event)
{
    if (event.pressed && event.button == NUIMouseButton::Left)
    {
        const int index = static_cast<int>((event.position.y - getY()) / 24.0f);
        if (index >= 0 && index < static_cast<int>(items_.size()))
        {
            const auto& item = items_[index];
            if (item.enabled && onSelect_)
            {
                onSelect_(item);
            }
            return true;
        }
    }
    return false;
}

void NUIPopupMenu::setItems(std::vector<NUIPopupMenuItem> items)
{
    items_ = std::move(items);
    repaint();
}

void NUIPopupMenu::setOnSelect(std::function<void(const NUIPopupMenuItem&)> callback)
{
    onSelect_ = std::move(callback);
}

NUIComboBox::NUIComboBox() = default;

void NUIComboBox::onRender(NUIRenderer& renderer)
{
    if (!isVisible()) return;

    const auto bounds = getBounds();
    auto& theme = NUIThemeManager::getInstance();

    const auto bg = active_ ? theme.getColor("surfaceRaised") : theme.getColor("inputBgDefault");
    const auto border = active_ ? theme.getColor("primary") : theme.getColor("border");
    const auto text = isEnabled() ? theme.getColor("textPrimary") : theme.getColor("textDisabled");

    renderer.fillRoundedRect(bounds, 4.0f, bg);
    renderer.strokeRoundedRect(bounds, 4.0f, 1.0f, border);

    // Text
    std::string label = getSelectedLabel();
    if (label.empty()) label = placeholder_;
    
    // Reserve space for arrow
    NUIRect textRect = bounds;
    textRect.width -= 20.0f;
    textRect.x += 8.0f;
    
    renderer.drawText(label, {textRect.x, textRect.y + (textRect.height - 14.0f) * 0.5f}, 12.0f, text);

    // Arrow
    NUIRect arrowRect = bounds;
    arrowRect.x = bounds.right() - 20.0f;
    arrowRect.width = 20.0f;
    
    // Simple down arrow geometry
    float cy = arrowRect.center().y;
    float cx = arrowRect.center().x;
    renderer.drawLine({cx - 4.0f, cy - 2.0f}, {cx, cy + 2.0f}, 1.5f, text.withAlpha(0.7f));
    renderer.drawLine({cx, cy + 2.0f}, {cx + 4.0f, cy - 2.0f}, 1.5f, text.withAlpha(0.7f));
}

bool NUIComboBox::onMouseEvent(const NUIMouseEvent& event)
{
    if (!isEnabled() || !isVisible()) return false;

    if (getBounds().contains(event.position)) {
        if (event.pressed && event.button == NUIMouseButton::Left) {
            active_ = !active_;
            if (active_) showPopup();
            repaint();
            return true;
        }
    }
    return false;
}

void NUIComboBox::setItems(const std::vector<Item>& items)
{
    items_ = items;
    // Validate selection
    if (!selectedId_.empty()) {
        bool found = false;
        for (const auto& i : items_) if (i.id == selectedId_) found = true;
        if (!found) selectedId_.clear();
    }
    repaint();
}

void NUIComboBox::setSelectedId(const std::string& id)
{
    if (selectedId_ == id) return;
    selectedId_ = id;
    repaint();
    if (onSelectionChanged_) onSelectionChanged_(selectedId_);
}

std::string NUIComboBox::getSelectedLabel() const
{
    for (const auto& item : items_) {
        if (item.id == selectedId_) return item.label;
    }
    return "";
}

void NUIComboBox::setOnSelectionChanged(std::function<void(const std::string&)> callback)
{
    onSelectionChanged_ = std::move(callback);
}

void NUIComboBox::showPopup()
{
    // For now, toggle simple cycling interactions or log because sophisticated windowing 
    // overlays require access to a root layer not exposed here.
    // In a real implementation, this would spawn a NUIPopupMenu at screen coordinates.
    // Temporary simulation: Cycle through items for testing
    if (items_.empty()) return;

    auto it = std::find_if(items_.begin(), items_.end(), [&](const Item& i){ return i.id == selectedId_; });
    size_t idx = 0;
    if (it != items_.end()) {
        idx = std::distance(items_.begin(), it) + 1;
    }
    if (idx >= items_.size()) idx = 0;
    
    setSelectedId(items_[idx].id);
    active_ = false; // Auto-close
}

} // namespace AestraUI

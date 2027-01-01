// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIComponent.h"
#include "NUITypes.h"
#include "NUIIcon.h"
#include <functional>
#include <string>
#include <memory>

namespace AestraUI {

/**
 * NUICheckbox - A checkbox/toggle component
 * Supports both checkbox and toggle switch styles
 * Replaces juce::ToggleButton with AestraUI styling and theming
 */
class NUICheckbox : public NUIComponent
{
public:
    // Checkbox styles
    enum class Style
    {
        Checkbox,   // Traditional checkbox with checkmark
        Toggle,     // Toggle switch style
        Radio       // Radio button style (exclusive selection)
    };

    // Checkbox states
    enum class State
    {
        Unchecked,
        Checked,
        Indeterminate  // For tri-state checkboxes
    };

    NUICheckbox(const std::string& text = "");
    ~NUICheckbox() override = default;

    // Component interface
    void onRender(NUIRenderer& renderer) override;
    void onThemeChanged(const NUIThemeProperties& theme) override;
    bool onMouseEvent(const NUIMouseEvent& event) override;
    void onMouseEnter() override;
    void onMouseLeave() override;

    // Checkbox properties
    void setText(const std::string& text);
    const std::string& getText() const { return text_; }

    void setStyle(Style style);
    Style getStyle() const { return style_; }

    void setState(State state);
    State getState() const { return state_; }

    void setChecked(bool checked);
    bool isChecked() const { return state_ == State::Checked; }

    void setEnabled(bool enabled);
    bool isEnabled() const { return enabled_; }

    bool isToggleable() const { return toggleable_; }

    bool isTriState() const { return triState_; }

    bool isIndeterminate() const { return state_ == State::Indeterminate; }

    float getCheckboxSize() const { return checkboxSize_; }

    float getCheckboxRadius() const { return checkboxRadius_; }

    void setTextColor(const NUIColor& color);
    NUIColor getTextColor() const { return textColor_; }

    void setBackgroundColor(const NUIColor& color);
    NUIColor getBackgroundColor() const { return backgroundColor_; }

    void setBorderColor(const NUIColor& color);
    NUIColor getBorderColor() const { return borderColor_; }

    NUIColor getCheckColor() const { return checkColor_; }

    void setHoverColor(const NUIColor& color);
    NUIColor getHoverColor() const { return hoverColor_; }

    NUIColor getPressedColor() const { return pressedColor_; }

    NUIColor getToggleThumbColor() const { return toggleThumbColor_; }

    NUIColor getToggleTrackColor() const { return toggleTrackColor_; }

    NUIColor getToggleTrackCheckedColor() const { return toggleTrackCheckedColor_; }

    NUITextAlignment getTextAlignment() const { return textAlignment_; }

    float getTextMargin() const { return textMargin_; }

    void setOnCheckedChange(std::function<void(bool)> callback);
    void setOnClick(std::function<void()> callback);

    // Utility
    void toggle();
    void setNextState();

protected:
    // Override these for custom checkbox styles
    virtual void drawCheckbox(NUIRenderer& renderer);
    virtual void drawToggle(NUIRenderer& renderer);
    virtual void drawRadio(NUIRenderer& renderer);
    virtual void drawText(NUIRenderer& renderer);

    // Hit testing
    virtual bool isPointOnCheckbox(const NUIPoint& point) const;
    virtual bool isPointOnText(const NUIPoint& point) const;

    // Helper drawing methods
    virtual void drawCheckmark(NUIRenderer& renderer, const NUIRect& rect);
    virtual void drawIndeterminate(NUIRenderer& renderer, const NUIRect& rect);

private:
    void updateState();
    void triggerStateChange();
    void triggerCheckedChange();
    void triggerClick();
    
    // Enhanced drawing methods
    void drawEnhancedCheckbox(NUIRenderer& renderer, const NUIRect& bounds);
    void drawEnhancedToggle(NUIRenderer& renderer, const NUIRect& bounds);
    void drawEnhancedRadio(NUIRenderer& renderer, const NUIRect& bounds);
    void drawGlowingCheckmark(NUIRenderer& renderer, const NUIRect& rect);

    // Basic properties
    std::string text_;
    Style style_ = Style::Checkbox;
    State state_ = State::Unchecked;
    bool enabled_ = true;
    bool toggleable_ = true;
    bool triState_ = false;

    // Visual properties
    float checkboxSize_ = 16.0f;
    static constexpr float kToggleW = 36.0f; ///< Design Spec toggle track
    static constexpr float kToggleH = 20.0f;
    float checkboxRadius_ = 2.0f;
    NUIColor textColor_ = NUIColor::fromHex(0xffffffff);
    NUIColor backgroundColor_ = NUIColor::fromHex(0xff2a2d32);
    NUIColor borderColor_ = NUIColor::fromHex(0xff666666);
    NUIColor checkColor_ = NUIColor::fromHex(0xffa855f7);
    NUIColor hoverColor_ = NUIColor::fromHex(0xff3a3d42);
    NUIColor pressedColor_ = NUIColor::fromHex(0xff1a1d22);

    // Toggle switch colors
    NUIColor toggleThumbColor_ = NUIColor::fromHex(0xffffffff);
    NUIColor toggleTrackColor_ = NUIColor::fromHex(0xff2a2d32);
    NUIColor toggleTrackCheckedColor_ = NUIColor::fromHex(0xffa855f7);
    bool customColors_ = false;

    // Text properties
    NUITextAlignment textAlignment_ = NUITextAlignment::Left;
    float textMargin_ = 8.0f;

    // Interaction state
    bool isHovered_ = false;
    bool isPressed_ = false;

    // Callbacks
    std::function<void(State)> onStateChangeCallback_;
    std::function<void(bool)> onCheckedChangeCallback_;
    std::function<void()> onClickCallback_;
    
    // Icon for checkmark
    std::shared_ptr<NUIIcon> checkIcon_;
};

} // namespace AestraUI

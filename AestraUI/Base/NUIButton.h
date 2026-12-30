// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIComponent.h"
#include "../Core/NUIButtonMotion.h"
#include "../Core/NUIProgressFill.h"
#include "NUIRenderer.h"
#include "NUIIcon.h"
#include <memory>
#include <string>
#include <functional>

namespace AestraUI {

/**
 * Button widget for Aestra UI.
 * 
 * Features:
 * - Text label
 * - Hover/pressed states
 * - Click callback
 * - Customizable colors
 * - Smooth animations
 */
class NUIButton : public NUIComponent {
public:
    // Button styles
    enum class Style
    {
        Primary,    // Main action button
        Secondary,  // Secondary action button
        Text,       // Text-only button
        Icon        // Icon-only button
    };

    NUIButton();
    NUIButton(const std::string& text);
    ~NUIButton() override = default;
    
    // ========================================================================
    // Configuration
    // ========================================================================
    
    /**
     * Set the button text.
     */
    void setText(const std::string& text);
    std::string getText() const { return text_; }

    void setStyle(Style style);
    Style getStyle() const { return style_; }

    /// Design Spec looks (FD-79), all pills. Legacy keeps the older drawing for call sites not yet moved.
    enum class Look { Legacy, Solid, Soft, Outline, Quiet };
    enum class Tone { Neutral, Accent, Danger };
    /// Full: the tone grows out from where the pointer entered and the button lifts (standalone buttons: dialog
    /// actions, Export, empty-state actions). Quiet: one step lighter, no growth, no lift (anything in a dense row).
    /// The test: could the pointer cross this on its way to something else? Then it is Quiet.
    enum class HoverStrength { Full, Quiet };
    void setLook(Look look, Tone tone = Tone::Neutral, HoverStrength hover = HoverStrength::Full);
    Look getLook() const { return look_; }
    Tone getTone() const { return tone_; }
    /// A trailing arrow that nudges forward on hover ("Open the library ->").
    void setTrailingArrow(bool on) { trailingArrow_ = on; setDirty(); }
    /// A small chevron after the text: this button opens a menu (Design Spec pill picker). Flat ink in the text's
    /// colour, centred on the text's middle, never sunk.
    void setTrailingChevron(bool on) { trailingChevron_ = on; opensMenu_ = opensMenu_ || on; setDirty(); }
    /// This button opens a menu (menu rule 8): with another menu open, a click on it switches straight to its menu
    /// rather than only closing the open one. A trailing chevron sets it.
    void setOpensMenu(bool opens) { opensMenu_ = opens; }
    bool opensMenu() const { return opensMenu_; }
    /// Menu rule 8: while the menu this button opened is up, the button sits pushed in.
    void setHeldOpen(bool held) { heldOpen_ = held; setDirty(); }
    /// A leading glyph drawn in the text's colour; with no text the button is an icon button (Design Spec).
    void setIcon(std::shared_ptr<NUIIcon> icon) { icon_ = std::move(icon); setDirty(); }

    /**
     * Set the click callback.
     */
    void setOnClick(std::function<void()> callback) { onClick_ = callback; }

    /**
     * Set the toggle callback.
     */
    void setOnToggle(std::function<void(bool)> callback) { onToggle_ = callback; }

    /**
     * Toggle state.
     */
    void setToggleable(bool toggleable) { toggleable_ = toggleable; }
    bool isToggleable() const { return toggleable_; }

    void setToggled(bool toggled) { toggled_ = toggled; setDirty(); }
    bool isToggled() const { return toggled_; }
    
    /**
     * Set custom colors (overrides theme).
     */
    void setBackgroundColor(const NUIColor& color) { backgroundColor_ = color; hasCustomBg_ = true; setDirty(); }
    void setTextColor(const NUIColor& color) { textColor_ = color; hasCustomText_ = true; setDirty(); }
    void setHoverColor(const NUIColor& color) { hoverColor_ = color; hasCustomHover_ = true; setDirty(); }
    void setPressedColor(const NUIColor& color) { pressedColor_ = color; hasCustomPressed_ = true; setDirty(); }
    
    /// What a button with its own colours is in the new look: a key, or one side of a switch lying in a well its panel draws
    /// (only the chosen side is raised). Classic keeps the colours it was given.
    enum class Cap { None, Key, SegmentOff, SegmentOn };
    void setCap(Cap cap) { if (cap_ != cap) { cap_ = cap; setDirty(); } }

    /**
     * Reset to theme colors.
     */
    void resetColors() { 
        hasCustomBg_ = false; 
        hasCustomText_ = false; 
        hasCustomHover_ = false; 
        hasCustomPressed_ = false; 
        hasCustomBorderColor_ = false;
        hasCustomBorderWidth_ = false;
        setDirty(); 
    }
    
    /**
     * Set font size.
     */
    void setFontSize(float size) { fontSize_ = size; setDirty(); }
    float getFontSize() const { return fontSize_; }

    /**
     * Set corner radius.
     * -1.0f = use theme/default radius.
     */
    void setCornerRadius(float radius) { cornerRadius_ = radius; setDirty(); }
    float getCornerRadius() const { return cornerRadius_; }

    /**
     * Check if button is currently pressed.
     */
    bool isPressed() const { return pressed_; }
    
    /**
     * Enable/disable border.
     */
    void setBorderEnabled(bool enabled) { borderEnabled_ = enabled; setDirty(); }
    bool isBorderEnabled() const { return borderEnabled_; }
    
    /**
     * The button's motion group (NUIButtonMotion.h). Pills are Action; glyph-only buttons should be Icon.
     * A toggleable button is a Toggle unless a group was set.
     */
    void setButtonGroup(ButtonGroup group) { motion_.setGroup(group); groupSet_ = true; }
    ButtonGroup buttonGroup() const { return motion_.group(); }

    /**
     * Enable/disable glow effect on hover.
     */
    void setGlowEnabled(bool enabled) { glowEnabled_ = enabled; setDirty(); }
    bool isGlowEnabled() const { return glowEnabled_; }

    /**
     * Set custom border color.
     */
    void setBorderColor(const NUIColor& color) { borderColor_ = color; hasCustomBorderColor_ = true; setDirty(); }
    
    /**
     * Set custom border width.
     */
    void setBorderWidth(float width) { borderWidth_ = width; hasCustomBorderWidth_ = true; setDirty(); }
    
    /**
     * FD-106: the button is its own progress bar. 0..1 fills it left to right (eased, flat: no glow, no lift); a
     * negative value clears it. The caller also sets the label ("Downloading 40%", "Denoising...").
     */
    void setProgress(float fraction) { progress_.set(fraction); setDirty(); }
    bool hasProgress() const { return progress_.active(); }
    float getProgress() const { return progress_.shown(); }
    void setProgressColor(const NUIColor& color) { progressColor_ = color; hasProgressColor_ = true; setDirty(); }

    // ========================================================================
    // Component Overrides
    // ========================================================================
    
    void onRender(NUIRenderer& renderer) override;
    void onUpdate(double deltaTime) override;
    bool onMouseEvent(const NUIMouseEvent& event) override;
    
private:
    // Text
    std::string text_;
    float fontSize_ = 0.0f; // 0 = use theme default
    float cornerRadius_ = -1.0f; // -1 = use theme default
    
    // Colors
    // Granular flags to allow mixing custom and theme colors
    bool hasCustomBg_ = false;
    bool hasCustomText_ = false;
    bool hasCustomHover_ = false;
    bool hasCustomPressed_ = false;
    
    NUIColor backgroundColor_;
    NUIColor textColor_;
    NUIColor hoverColor_;
    NUIColor pressedColor_;
    NUIColor borderColor_;
    Cap cap_ = Cap::None;
    
    bool hasCustomBorderColor_ = false;
    bool hasCustomBorderWidth_ = false;
    float borderWidth_ = 1.0f;
    
    // State
    bool pressed_ = false;
    bool groupSet_ = false;
    bool latchedForMotion_ = false;
    float hoverAlpha_ = 0.0f; // Animated hover state (0.0 to 1.0)
    bool toggleable_ = false;
    bool toggled_ = false;
    
    // Style
    Style style_ = Style::Primary;
    bool borderEnabled_ = true;
    bool glowEnabled_ = true;
    
    // Callbacks
    std::function<void()> onClick_;
    std::function<void(bool)> onToggle_;
    
    NUIProgressFill progress_;
    NUIColor progressColor_;
    bool hasProgressColor_ = false;
    void renderProgressFill(NUIRenderer& renderer, const NUIRect& rect, float radius);

    // Design Spec look
    Look look_ = Look::Legacy;
    Tone tone_ = Tone::Neutral;
    HoverStrength hoverStrength_ = HoverStrength::Full;
    bool trailingArrow_ = false;
    bool trailingChevron_ = false;
    bool heldOpen_ = false;
    bool opensMenu_ = false;
    std::shared_ptr<NUIIcon> icon_;
    void drawLabel(NUIRenderer& renderer, const NUIRect& r, float fontSize, const NUIColor& text);
    ButtonMotion motion_{ButtonGroup::Action}; ///< hover colour pop and the press bounce (NUIButtonMotion.h)
    void renderSpecLook(NUIRenderer& renderer);
    void renderContents(NUIRenderer& renderer);

    // Helpers
    NUIColor getCurrentBackgroundColor() const;
    NUIColor getCurrentTextColor() const;
};

} // namespace AestraUI

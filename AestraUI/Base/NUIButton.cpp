#include "NUIButton.h"
#include "../Widgets/DrawnMarks.h"
#include "../Graphics/NUIDepth.h"
#include "NUITheme.h"
#include "NUIThemeSystem.h"
#include <algorithm>
#include <cmath>

namespace AestraUI {

NUIButton::NUIButton() : NUIButton("Button") {
}

NUIButton::NUIButton(const std::string& text) : text_(text) {
}

// ============================================================================
// Configuration
// ============================================================================

void NUIButton::setStyle(Style style) {
    style_ = style;
    
    // Reset to defaults first
    resetColors();
    borderEnabled_ = true;
    
    switch (style) {
        case Style::Primary:
            break;
            
        case Style::Secondary:
            // A tonal pill, no outline (owner, 19 Dec 2026: thin outlines on buttons read cheap; Design Spec rule).
            borderEnabled_ = false;
            break;
            
        case Style::Text:
        case Style::Icon:
            borderEnabled_ = false;
            break;
    }
    setDirty();
}

void NUIButton::setText(const std::string& text) {
    if (text_ != text) {
        text_ = text;
        setDirty();
    }
}

// ============================================================================
// Component Overrides
// ============================================================================

void NUIButton::setLook(Look look, Tone tone, HoverStrength hover) {
    look_ = look;
    tone_ = tone;
    hoverStrength_ = hover;
    if (look != Look::Legacy)
        cornerRadius_ = -1.0f;
    setDirty();
}

void NUIButton::renderSpecLook(NUIRenderer& renderer) {
    // Design Spec, Buttons (locked 12 Nov 2026). Values from the spec's .ak-btn.
    const auto& t = NUIThemeManager::getInstance().getCurrentTheme();
    const auto b = getBounds();
    NUIRect r{std::floor(b.x), std::floor(b.y), std::floor(b.width), std::floor(b.height)};
    const float radius = Depth::Radius::button(r.height);
    const float fontSize = fontSize_ > 0.0f ? fontSize_ : (r.height <= 26.0f ? t.fontSizeS : t.fontSizeM);

    // tc: the tone; ton: what reads on it; tt: the tone as text.
    NUIColor tc = t.textPrimary, ton = t.backgroundPrimary, tt = t.textPrimary;
    if (tone_ == Tone::Accent) {
        tc = t.primary;
        ton = t.textOnPrimary;
        tt = t.secondary;
    } else if (tone_ == Tone::Danger) {
        tc = t.error;
        ton = t.textOnStatus;
        tt = t.error;
    }
    if (look_ == Look::Quiet && tone_ == Tone::Neutral)
        tt = t.textSecondary;

    if (!isEnabled()) {
        if (look_ != Look::Quiet)
            renderer.fillRoundedRect(r, radius, t.surfaceTertiary);
        drawLabel(renderer, r, fontSize, t.textDisabled);
        renderChildren(renderer);
        return;
    }

    const bool full = hoverStrength_ == HoverStrength::Full;
    const float e = motion_.hover();
    const bool latched = (toggleable_ && toggled_) || heldOpen_;

    NUIColor text = look_ == Look::Solid ? ton : tt;
    const bool accentKey = look_ == Look::Solid && tone_ == Tone::Accent && Skin::dark(); // the one light key of its group

    if (!full && latched) {
        // In a dense row an engaged button is pushed into the surface (Design Spec rule 1).
        Depth::bed(renderer, r, radius, Depth::Cut::Shallow);
        text = tone_ == Tone::Neutral ? t.textPrimary : tt;
    } else {
        const NUIColor fill = look_ == Look::Solid ? NUIColor::lerp(tc, ton, 0.18f) : tc;
        switch (look_) {
        case Look::Solid:
            if (accentKey) Depth::lightKey(renderer, r, radius, e > 0.5f);
            else renderer.fillRoundedRect(r, radius, tc);
            break;
        case Look::Soft:
            if (Skin::on() && t.mode == 0) Depth::key(renderer, r, radius, e > 0.5f);
            else renderer.fillRoundedRect(r, radius, (!full && e > 0.0f) ? NUIColor::lerp(t.surfaceTertiary, t.surfaceRaised, e)
                                                                    : t.surfaceTertiary);
            break;
        case Look::Outline:
            renderer.strokeRoundedRect(r, radius, 1.0f, tt.withAlpha(0.55f));
            break;
        default:
            break;
        }
        if (full && e > 0.0f && !accentKey) {
            // Hover fills the pill in its tone: a plain, quick colour change (owner 13 Nov: no glow, no grow).
            renderer.fillRoundedRect(r, radius, fill.withAlpha(fill.a * e));
            text = NUIColor::lerp(text, ton, e);
        } else if (!full && e > 0.0f && look_ == Look::Quiet) {
            renderer.fillRoundedRect(r, radius, t.hover.withAlpha(t.hover.a * e));
            text = NUIColor::lerp(text, tone_ == Tone::Neutral ? t.textPrimary : tt, e);
        }
        if (pressed_)
            renderer.fillRoundedRect(r, radius, t.pressed);
    }

    NUIRect textRect = r;
    if (trailingArrow_) {
        textRect.width -= 14.0f;
        const float ax = textRect.right() + 2.0f, ay = r.y + r.height * 0.5f;
        renderer.drawLine({ax - 4.0f, ay}, {ax + 4.0f, ay}, 1.5f, text);
        renderer.drawLine({ax + 1.0f, ay - 3.0f}, {ax + 4.0f, ay}, 1.5f, text);
        renderer.drawLine({ax + 1.0f, ay + 3.0f}, {ax + 4.0f, ay}, 1.5f, text);
    }
    renderProgressFill(renderer, r, radius);
    drawLabel(renderer, textRect, fontSize, text);
    renderChildren(renderer);
}

// The icon, the text and the chevron as one group centred in the pill: each glyph sits on the text's middle line.
void NUIButton::drawLabel(NUIRenderer& renderer, const NUIRect& r, float fontSize, const NUIColor& text) {
    if (!icon_ && !trailingChevron_) {
        Marks::centredLabel(renderer, text_, r, fontSize, text);
        return;
    }
    constexpr float kIcon = 14.0f, kGap = 6.0f, kChevron = 8.0f;
    const float textW = text_.empty() ? 0.0f : renderer.measureText(text_, fontSize).width;
    const float iconW = icon_ ? kIcon + (text_.empty() ? 0.0f : kGap) : 0.0f;
    const float chevronW = trailingChevron_ ? kGap + kChevron : 0.0f;
    float x = std::round(r.x + (r.width - (iconW + textW + chevronW)) * 0.5f);
    const float cy = r.y + r.height * 0.5f;
    if (icon_) {
        icon_->renderAt(renderer, {x, std::round(cy - kIcon * 0.5f), kIcon, kIcon}, text);
        x += iconW;
    }
    if (!text_.empty())
        renderer.drawTextCentered(text_, {x, r.y, textW, r.height}, fontSize, text);
    if (trailingChevron_) {
        const float cx = x + textW + kGap + kChevron * 0.5f;
        const NUIColor ink = text.withAlpha(text.a * 0.7f);
        renderer.drawLine({cx - 3.5f, cy - 1.5f}, {cx, cy + 2.0f}, 1.4f, ink);
        renderer.drawLine({cx, cy + 2.0f}, {cx + 3.5f, cy - 1.5f}, 1.4f, ink);
    }
}

void NUIButton::renderProgressFill(NUIRenderer& renderer, const NUIRect& rect, float radius) {
    if (!progress_.active())
        return;
    const float shown = progress_.shown();
    if (shown <= 0.0f)
        return;
    NUIColor color = hasProgressColor_ ? progressColor_ : NUIThemeManager::getInstance().getColor("selectionFill");
    NUIRect fill = rect;
    fill.width = std::max(1.0f, rect.width * shown);
    renderer.fillRoundedRect(fill, std::min(radius, fill.width * 0.5f), color);
}

void NUIButton::onRender(NUIRenderer& renderer) {
    if (!isVisible()) return;
    // The press dip and bounce scale the whole button about its centre (children and text included).
    const float s = motion_.scale();
    if (s != 1.0f) {
        const auto b = getBounds();
        renderer.pushTransform((b.x + b.width * 0.5f) * (1.0f - s), (b.y + b.height * 0.5f) * (1.0f - s), s);
        renderContents(renderer);
        renderer.popTransform();
        return;
    }
    renderContents(renderer);
}

void NUIButton::renderContents(NUIRenderer& renderer) {
    if (look_ != Look::Legacy) {
        renderSpecLook(renderer);
        return;
    }
    if (cap_ != Cap::None && Skin::dark()) {
        const auto& t = NUIThemeManager::getInstance().getCurrentTheme();
        const auto b = getBounds();
        const NUIRect r{std::floor(b.x), std::floor(b.y), std::floor(b.width), std::floor(b.height)};
        const float round = Depth::Radius::button(r.height);
        const bool hot = isEnabled() && isHovered();
        if (cap_ == Cap::Key && pressed_) Depth::bed(renderer, r, round);
        else if (cap_ != Cap::SegmentOff && isEnabled()) Depth::key(renderer, r, round, hot);
        const bool lit = cap_ != Cap::SegmentOff || hot;
        Marks::centredLabel(renderer, text_, r, fontSize_ > 0.0f ? fontSize_ : t.fontSizeS, !isEnabled() ? t.textDisabled : lit ? t.textPrimary : t.textSecondary);
        renderChildren(renderer);
        return;
    }

    auto theme = getTheme();
    auto& themeManager = NUIThemeManager::getInstance();
    const auto& themeProps = themeManager.getCurrentTheme();
    const bool active = isEnabled() && (pressed_ || (toggleable_ && toggled_));
    const bool hovered = isEnabled() && isHovered();
    
    // Check custom color flags
    NUIColor backgroundColor = getCurrentBackgroundColor();
    NUIColor borderColor;
    
    // Determine border color
    if (active || hovered) {
        borderColor = backgroundColor;
    } else {
        borderColor = theme ? theme->getBorder() : themeProps.borderSubtle;
    }
    
    auto bounds = getBounds();
    float radius = cornerRadius_ >= 0.0f ? cornerRadius_ : Depth::Radius::button(bounds.height);
    NUIRect visualRect{
        std::floor(bounds.x) + 0.5f,
        std::floor(bounds.y) + 0.5f,
        std::max(1.0f, std::floor(bounds.width) - 1.0f),
        std::max(1.0f, std::floor(bounds.height) - 1.0f)
    };

    // Keep button geometry stable; visual press is conveyed by fill/border change.
    
    // Create render rect for background
    // If background relies on flat design logic, we should be careful.
    const float pop = motion_.hover(); // colour pop: eased in and out, the same for every group
    // Secondary is a tonal pill: its surface fill is drawn at rest too, easing one step lighter with the hover.
    const bool tonalPill = style_ == Style::Secondary && !hasCustomBg_ && !hasCustomHover_ && !active;
    const bool themeHover = !hasCustomBg_ && !active && !hasCustomHover_ && style_ != Style::Primary && !tonalPill;
    // The new look: both are keys, like every other button; the one you cannot use lies flat.
    const bool skinKey = Skin::dark() && isEnabled() && !pressed_ && !hasCustomBg_ && (tonalPill || style_ == Style::Primary);
    bool shouldDrawBackground = hovered || active || hasCustomBg_ || style_ == Style::Primary || tonalPill ||
                                (themeHover && pop > 0.0f);
    
    if (shouldDrawBackground) {
        NUIColor drawColor = backgroundColor;
        
        if (tonalPill) {
            const NUIColor& rest = themeProps.surfaceTertiary;
            const NUIColor& lit = themeProps.surfaceRaised;
            drawColor = NUIColor(rest.r + (lit.r - rest.r) * pop, rest.g + (lit.g - rest.g) * pop,
                                 rest.b + (lit.b - rest.b) * pop, rest.a + (lit.a - rest.a) * pop);
        } else if (themeHover) {
            // The theme's hover fill eases in and out instead of switching, so a button fading out is not
            // cut off. (A button with its own colours keeps them exactly, as before.)
            const NUIColor hover = hovered ? backgroundColor : themeProps.hover;
            drawColor = hover.withAlpha(std::max(0.18f, hover.a) * pop);
        }
        
        if (skinKey && style_ == Style::Primary) Depth::lightKey(renderer, visualRect, radius, hovered);
        else if (skinKey) Depth::key(renderer, visualRect, radius, pop > 0.5f);
        else renderer.fillRoundedRect(visualRect, radius, drawColor);
    }
    
    // Draw border
    if (borderEnabled_ && !skinKey) {
        // Adjust border color
        if (hasCustomBorderColor_) {
             borderColor = borderColor_;
             // Optionally brighten on interaction if desired, but custom usually implies "exact"
             if (active) borderColor = borderColor.lightened(0.2f);
             else if (hovered) borderColor = borderColor.lightened(0.1f);
        } else if (theme) {
             borderColor = theme->getBorder();
             if (active) borderColor = theme->getColor("borderActive").withAlpha(0.9f);
             else if (hovered) borderColor = theme->getColor("borderActive").withAlpha(0.55f);
             else borderColor = borderColor.withAlpha(0.85f);
        } else {
             NUIControlVisualState state{isEnabled(), hovered, pressed_, toggleable_ && toggled_, isFocused()};
             borderColor = resolveControlColors(themeProps, state).border;
        }
        
        const NUIControlVisualState state{isEnabled(), hovered, pressed_, toggleable_ && toggled_, isFocused()};
        const float resolvedBorderWidth = resolveControlColors(themeProps, state).borderWidth;
        float borderWidth = hasCustomBorderWidth_ ? borderWidth_ : (theme ? theme->getBorderWidth() : resolvedBorderWidth);
        // Inset stroke
        NUIRect strokeRect = visualRect;
        strokeRect.x += borderWidth * 0.5f;
        strokeRect.y += borderWidth * 0.5f;
        strokeRect.width -= borderWidth;
        strokeRect.height -= borderWidth;
        float strokeRadius = std::max(0.0f, radius - borderWidth * 0.5f);
        
        renderer.strokeRoundedRect(strokeRect, strokeRadius, borderWidth, borderColor);
    }
    
    renderProgressFill(renderer, visualRect, radius);

    // Draw text
    float fontSize = fontSize_ > 0.0f ? fontSize_ : (theme ? theme->getFontSizeNormal() : themeProps.fontSizeS);
    NUIColor textColor = getCurrentTextColor();
    
    Marks::centredLabel(renderer, text_, visualRect, fontSize, textColor);
    
    // Render children
    renderChildren(renderer); // Using NUIComponent helper
}

void NUIButton::onUpdate(double deltaTime) {
    NUIComponent::onUpdate(deltaTime);
    if (!groupSet_) motion_.setGroup(toggleable_ ? ButtonGroup::Toggle : ButtonGroup::Action);
    const bool hovered = isEnabled() && isHovered();
    const bool wasLatched = latchedForMotion_;
    latchedForMotion_ = toggleable_ && toggled_;
    if (latchedForMotion_ != wasLatched) motion_.kick(); // a latch flipping bounces once
    const bool wasMoving = motion_.animating();
    motion_.update(static_cast<float>(deltaTime), hovered, isEnabled() && pressed_);
    if (wasMoving || motion_.animating()) setDirty();
    if (progress_.update(static_cast<float>(deltaTime))) setDirty();
}

bool NUIButton::onMouseEvent(const NUIMouseEvent& event) {
    // A hidden button must not act on input, and it has to say so itself (#672).
    //
    // NUIComponent::onMouseEvent already refuses events for invisible components,
    // but that is not enough here: this override calls the base for its side
    // effects and DISCARDS the result (below), then proceeds to hit-test and fire
    // onClick_ regardless. Hidden components keep their bounds, so containsPoint
    // still succeeds — a press forwarded to a hidden button used to invoke its
    // callback.
    //
    // Only #674's parent-side visibility filter stands between that and a live
    // defect, and it is bypassed by the ~12 places that forward directly to a
    // named child instead of relying on the generic child walk (SettingsDialog's
    // footer buttons, PianoRollToolbar's tool strip, TrackUIComponent's
    // mute/solo/record routing). None of those buttons is hidden today, so this
    // is a trap rather than a bug — but it is the exact shape of #671, and the
    // sibling base widgets (NUISlider, NUIDropdown, NUITextInput, NUIContextMenu,
    // NUIScrollbar, NUIToggle, NUICheckbox) all already self-guard. NUIButton was
    // the only one that did not.
    // Refusing the event is not enough on its own: every release used to clear
    // pressed_, via either the out-of-bounds branch below or the in-bounds one, and
    // returning early here skips both. A press accepted while visible would stay
    // latched when its release arrived hidden — the button reappeared looking
    // pressed, and the next release landing inside it completed a click whose press
    // had been cancelled. Hiding or disabling mid-gesture must CANCEL the gesture,
    // not suspend it.
    if (!isVisible() || !isEnabled()) {
        if (pressed_) {
            pressed_ = false;
            setDirty();
        }
        return false;
    }

    // CRITICAL: Call base class to handle hover state and callbacks (onMouseMove, etc.)
    // This allows parents to use onMouseMove for forced repaints when buttons are hovered.
    NUIComponent::onMouseEvent(event);
    
    if (!containsPoint(event.position)) {
        if (pressed_) {
            pressed_ = false;
            setDirty();
        }
        return false;
    }
    
    if (event.pressed && event.button == NUIMouseButton::Left) {
        pressed_ = true;
        setFocused(true);
        setDirty();
        return true;
    }
    
    if (event.released && event.button == NUIMouseButton::Left) {
        if (pressed_) {
            pressed_ = false;
            setDirty();
            
            if (toggleable_) {
                toggled_ = !toggled_;
                if (onToggle_) onToggle_(toggled_);
            } else {
                if (onClick_) onClick_();
            }
        }
        return true;
    }
    
    return false;
}

// ============================================================================
// Private Helpers
// ============================================================================

NUIColor NUIButton::getCurrentBackgroundColor() const {
    auto theme = getTheme();
    const auto& themeProps = NUIThemeManager::getInstance().getCurrentTheme();
    const bool active = isEnabled() && (pressed_ || (toggleable_ && toggled_));
    const bool hovered = isEnabled() && isHovered();
    
    if (active && hasCustomPressed_) return pressedColor_;
    if (hovered && hasCustomHover_) return hoverColor_;
    if (hasCustomBg_) return backgroundColor_;
    
    // Default Style Behavior
    // Text and Icon styles are transparent at rest unless hovered/pressed. Secondary is a tonal pill: a quiet surface
    // fill at rest and one step lighter on hover, with no outline (it was transparent with a 1px border).
    if (style_ == Style::Secondary && !active) return hovered ? themeProps.surfaceRaised : themeProps.surfaceTertiary;
    if (style_ == Style::Text || style_ == Style::Icon) {
       if (!active && !hovered) {
           return NUIColor::transparent();
       }
    }

    if (!theme) {
        const NUIControlVisualState state{isEnabled(), hovered, pressed_, toggleable_ && toggled_, isFocused()};
        auto colors = resolveControlColors(themeProps, state);
        if (style_ == Style::Primary) {
            if (!isEnabled()) return themeProps.buttonBgDefault.withAlpha(0.55f);
            if (active) return themeProps.primaryPressed;
            if (hovered) return themeProps.primaryHover;
            return themeProps.primary;
        }
        if ((style_ == Style::Text || style_ == Style::Icon) && !active && !hovered) {
            return NUIColor::transparent();
        }
        return colors.background;
    }
    
    if (!isEnabled()) return theme->getDisabled();
    
    // Style-specific colors
    if (style_ == Style::Primary) {
        if (active) return theme->getColor("primaryPressed", theme->getPrimary().darkened(0.1f));
        if (hovered) return theme->getColor("primaryHover", theme->getPrimary().lightened(0.1f));
        return theme->getPrimary();
    }
    
    // Default / Secondary Styles
    if (active) return theme->getActive();
    if (hovered) return theme->getHover();
    return theme->getSurface();
}

NUIColor NUIButton::getCurrentTextColor() const {
    auto theme = getTheme();
    
    if (hasCustomText_) return textColor_;
    
    if (!theme) {
        const auto& props = NUIThemeManager::getInstance().getCurrentTheme();
        if (!isEnabled()) return props.textDisabled;
        return style_ == Style::Primary ? props.textOnPrimary : props.buttonTextDefault;
    }
    if (!isEnabled()) return theme->getColor("textDisabled", NUIColor::fromHex(0x888888));
    
    // For primary style, text should verify contrast against surface
    if (style_ == Style::Primary) {
        // usually white works best on primary colors
        return NUIColor::white(); 
    }
    
    return theme->getText();
}

} // namespace AestraUI

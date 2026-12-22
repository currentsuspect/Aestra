// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once
#include "../Graphics/NUIDepth.h"
#include "NUIComponent.h"
#include "NUISlidingIndicator.h"
#include "NUIRenderer.h"
#include "NUITypes.h"
#include "NUIThemeSystem.h"
#include <algorithm>
#include <functional>
#include <string>
#include <vector>

namespace AestraUI {

/**
 * NUISegmentedControl - A modern segmented toggle control with sliding indicator
 * 
 * Creates a pill-shaped container with multiple segments. Click to switch between them.
 * Features a smooth sliding indicator that moves to the selected segment.
 */
class NUISegmentedControl : public NUIComponent {
public:
    enum class VisualStyle {
        Pill,
        UnderlineTabs
    };

    NUISegmentedControl(const std::vector<std::string>& segments)
        : segments_(segments)
        , selectedIndex_(0)
        , cornerRadius_(-1.0f)
        , accentColor_(NUIThemeManager::getInstance().getColor("accentPrimary"))
        , hoveredIndex_(-1)
        , visualStyle_(VisualStyle::Pill)
    {
        setId("SegmentedControl");
    }
    
    /** @brief Select a segment and fire the selection callback, as a click does. */
    void setSelectedIndex(size_t index, bool animate = true) { select(index, animate, true); }

    /**
     * @brief Mirror a selection made elsewhere without firing the callback. The callback is the user's choice;
     *        a control that only reflects state (the workspace tabs following setViewFocus) must not re-run it.
     */
    void syncSelectedIndex(size_t index, bool animate = true) { select(index, animate, false); }

private:
    void select(size_t index, bool animate, bool notify) {
        if (index >= segments_.size()) return;
        if (index == selectedIndex_) {
            if (!animate) {
                indicator_.snapTo(static_cast<float>(index));
                setDirty(true);
            }
            return;
        }
        selectedIndex_ = index;
        if (!animate) {
            indicator_.snapTo(static_cast<float>(index));
        }
        if (notify && onSelectionChanged_) {
            onSelectionChanged_(selectedIndex_);
        }
        setDirty(true);
    }

public:
    /// Exponential-approach speed (1/s) for the sliding thumb; shared by every segmented switch.
    static constexpr float kIndicatorSpeed = 12.0f;

    size_t getSelectedIndex() const { return selectedIndex_; }
    
    void setOnSelectionChanged(std::function<void(size_t)> callback) {
        onSelectionChanged_ = callback;
    }
    
    void setCornerRadius(float radius) { cornerRadius_ = radius; }
    void setAccentColor(const NUIColor& color) { accentColor_ = color; setDirty(true); }
    void setVisualStyle(VisualStyle style) { visualStyle_ = style; setDirty(true); }
    
    /// The one look of every "pick one of a few" (the title-bar views, the browser's Sounds | Patterns | Plugins, Fit |
    /// Scroll). Design Spec, Segment switch (locked 12 Nov 2026): the track is sunk; the chosen option sits on a lit thumb
    /// that slides to a new choice (@p position, in segment-index space); unchosen labels are textMuted and the chosen or
    /// hovered one textPrimary. No outline, no underline tabs, quiet hover. Anything that draws such a switch calls this
    /// rather than keeping a copy of the look.
    /// The thumb's footprint for segment position @p position in a pill of @p count segments: also the shape a hover over that
    /// segment takes (a capsule inset by the pad), so a hover never pokes out of the pill.
    static NUIRect segmentThumb(const NUIRect& bounds, size_t count, float position) {
        constexpr float kPad = 3.0f;
        const float segmentWidth = (bounds.width - kPad * 2.0f) / static_cast<float>(std::max<size_t>(1, count));
        const float clamped = std::clamp(position, 0.0f, static_cast<float>(std::max<size_t>(1, count) - 1));
        return NUIRect(bounds.x + kPad + clamped * segmentWidth, bounds.y + kPad, segmentWidth, bounds.height - kPad * 2.0f);
    }

    static void paintPill(NUIRenderer& renderer, const NUIRect& bounds, const std::vector<std::string>& labels,
                          float position, size_t selected, int hovered = -1, bool enabled = true) {
        auto& theme = NUIThemeManager::getInstance();
        const auto& props = theme.getCurrentTheme();
        const float fontSize = props.fontSizeS;
        const float radius = buttonRadius(bounds.height);

        Depth::bed(renderer, bounds, radius, Depth::Cut::Shallow);
        if (labels.empty()) return;

        constexpr float kPad = 3.0f;
        const float segmentWidth = (bounds.width - kPad * 2.0f) / static_cast<float>(labels.size());
        // The thumb can never leave the track, whatever position it is handed.
        const NUIRect thumb = segmentThumb(bounds, labels.size(), position);
        Depth::ObjectLook look;
        look.base = enabled ? props.surfaceRaised : props.surfaceTertiary;
        look.lightTop = 0.12f;
        look.shadeBottom = 0.14f;
        if (selected < labels.size()) // a menu's choice row before anything is chosen lights none (menu rule 2)
            Depth::object(renderer, thumb, buttonRadius(thumb.height), look);

        for (size_t i = 0; i < labels.size(); ++i) {
            const NUIRect segmentBounds(bounds.x + kPad + static_cast<float>(i) * segmentWidth, bounds.y, segmentWidth,
                                        bounds.height);
            const bool isSelected = i == selected;
            const bool isHovered = enabled && static_cast<int>(i) == hovered;
            const NUIColor textColor = !enabled ? props.textDisabled
                                       : (isSelected || isHovered) ? props.textPrimary
                                                                   : props.textMuted;
            renderer.drawTextCentered(labels[i], segmentBounds, fontSize, textColor);
        }
    }

    void onRender(NUIRenderer& renderer) override {
        paintPill(renderer, getBounds(), segments_, indicator_.position(), selectedIndex_, hoveredIndex_, isEnabled());
        NUIComponent::onRender(renderer);
    }
    
    void onUpdate(double deltaTime) override {
        // selectedIndex_ remains the single authority; the indicator chases it.
        // The first sync snaps (nothing to animate from), later ones animate,
        // and an unchanged target does nothing — so layout, resize or segment
        // changes never replay a selection animation.
        if (indicator_.sync(static_cast<float>(selectedIndex_), deltaTime, kIndicatorSpeed)) {
            setDirty(true);
        }

        NUIComponent::onUpdate(deltaTime);
    }
    
    bool onMouseEvent(const NUIMouseEvent& event) override {
        if (!isVisible() || !isEnabled()) return false;
        if (segments_.empty()) return false;

        auto bounds = getBounds();

        if (event.button == NUIMouseButton::None) {
            int newHover = -1;
            if (bounds.contains(event.position)) {
                float relativeX = event.position.x - bounds.x;
                float segmentWidth = bounds.width / static_cast<float>(segments_.size());
                size_t hoverIndex = static_cast<size_t>(relativeX / segmentWidth);
                if (hoverIndex < segments_.size()) {
                    newHover = static_cast<int>(hoverIndex);
                }
            }
            if (newHover != hoveredIndex_ && !event.cursorCaptured) {
                hoveredIndex_ = newHover;
                setDirty(true);
            }
        }
        
        if (event.pressed && event.button == NUIMouseButton::Left) {
            if (bounds.contains(event.position)) {
                setFocused(true);
                // Determine which segment was clicked
                float relativeX = event.position.x - bounds.x;
                float segmentWidth = bounds.width / static_cast<float>(segments_.size());
                size_t clickedIndex = static_cast<size_t>(relativeX / segmentWidth);
                
                if (clickedIndex < segments_.size()) {
                    // A press on the segment already chosen is still the user picking it: the selection does not
                    // move, so nothing would fire, and a handler that also acts on the tab (the workspace tabs open
                    // the Arsenal rack) would never run. The callback is idempotent for every other switch here.
                    if (clickedIndex != selectedIndex_) {
                        setSelectedIndex(clickedIndex, true);
                    } else if (onSelectionChanged_) {
                        onSelectionChanged_(clickedIndex);
                    }
                }
                return true;
            }
        }
        
        return NUIComponent::onMouseEvent(event);
    }

    void onMouseLeave() override
    {
        if (hoveredIndex_ != -1) {
            hoveredIndex_ = -1;
            setDirty(true);
        }
        NUIComponent::onMouseLeave();
    }
    
private:
    std::vector<std::string> segments_;
    size_t selectedIndex_;
    // Indicator position + whether it has ever been synchronised (#653 follow-up).
    // Initialisation is explicit state, not inferred from the position value:
    // 0.0f is a valid position, so it cannot distinguish "never initialised"
    // from "correctly on segment zero".
    NUISlidingIndicator indicator_;
    float cornerRadius_;
    NUIColor accentColor_;
    int hoveredIndex_;
    VisualStyle visualStyle_;
    std::function<void(size_t)> onSelectionChanged_;
};

} // namespace AestraUI

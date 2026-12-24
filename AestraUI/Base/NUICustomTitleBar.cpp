// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "NUICustomTitleBar.h"
#include "../Graphics/ButtonShape.h"
#include "NUIMenuBar.h"
#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "../../AestraCore/include/AestraLog.h"
#include "../../AestraCore/include/AestraUnifiedProfiler.h"

#include <cmath>
#include <string>

namespace AestraUI {

NUICustomTitleBar::NUICustomTitleBar()
    : NUIComponent()
    , title_("Aestra")
    , membershipTier_("Core")
    , membershipStatus_("Signed out")
    , membershipVerified_(false)
    , height_(32.0f)
    , isMaximized_(false)
    , hoveredButton_(HoverButton::None)
    , isDragging_(false)
    , dragStartPos_(0, 0)
    , windowStartPos_(0, 0)
{
    setId("titleBar"); // Set ID for debugging
    setSize(800, height_); // Default width, will be updated by parent
    createIcons();
    updateButtonRects();
}

void NUICustomTitleBar::createIcons() {
    const char* minimizeSvg = R"(
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round">
            <path d="M6 12h12"/>
        </svg>
    )";
    const char* maximizeSvg = R"(
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.0" stroke-linecap="round" stroke-linejoin="round">
            <rect x="6.5" y="6.5" width="11" height="11" rx="1.5"/>
        </svg>
    )";
    const char* restoreSvg = R"(
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">
            <rect x="8" y="8" width="10" height="10" rx="1.5"/>
            <path d="M6 14V7.5A1.5 1.5 0 0 1 7.5 6H14"/>
        </svg>
    )";
    const char* closeSvg = R"(
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round">
            <path d="M7 7l10 10"/>
            <path d="M17 7L7 17"/>
        </svg>
    )";
    minimizeIcon_ = std::make_shared<NUIIcon>(minimizeSvg);
    minimizeIcon_->setIconSize(NUIIconSize::Small);
    maximizeIcon_ = std::make_shared<NUIIcon>(maximizeSvg);
    maximizeIcon_->setIconSize(NUIIconSize::Small);
    restoreIcon_ = std::make_shared<NUIIcon>(restoreSvg);
    restoreIcon_->setIconSize(NUIIconSize::Small);
    restoreIcon_->setColorFromTheme("textPrimary");
    closeIcon_ = std::make_shared<NUIIcon>(closeSvg);
    closeIcon_->setIconSize(NUIIconSize::Small);

    // App icon removed for minimal header (Ableton-style)
    appIcon_.reset();

    // Export button rect (will be positioned in updateButtonRects)
    exportButtonRect_ = NUIRect(0, 0, 28.0f, 28.0f);
}

// Setters invalidate only on a real change: the window manager re-applies window state
// every frame, and one unconditional setDirty here kept the idle app redrawing (SPEC 3 §4).
void NUICustomTitleBar::setMaximized(bool maximized) {
    if (isMaximized_ == maximized) return;
    isMaximized_ = maximized;
    setDirty(true);
}

void NUICustomTitleBar::setTitle(const std::string& title) {
    if (title_ == title) return;
    title_ = title;
    setDirty(true);
}

void NUICustomTitleBar::setMembershipBadge(const std::string& tier, const std::string& status, bool verified) {
    if (membershipTier_ == tier && membershipStatus_ == status && membershipVerified_ == verified) {
        return;
    }
    membershipTier_ = tier.empty() ? "Core" : tier;
    membershipStatus_ = status.empty() ? "Unknown" : status;
    membershipVerified_ = verified;
    setDirty(true);
}

void NUICustomTitleBar::setProjectStatus(const std::string& name, bool modified, const std::string& note) {
    if (projectName_ == name && projectModified_ == modified && projectNote_ == note) {
        return;
    }
    projectName_ = name;
    projectModified_ = modified;
    projectNote_ = note;
    setDirty(true);
}

void NUICustomTitleBar::setVersionChip(const std::string& branch, const NUIColor& branchColor, const std::string& version) {
    if (chipBranch_ == branch && chipVersion_ == version && chipColor_ == branchColor) return;
    chipBranch_ = branch;
    chipVersion_ = version;
    chipColor_ = branchColor;
    setDirty(true);
}

void NUICustomTitleBar::setMuseConnected(bool connected) {
    if (museConnected_ == connected) return;
    museConnected_ = connected;
    if (!connected) {
        museHovered_ = false;
        museSignRect_ = NUIRect();
        hideRemoteTooltip(&museSignRect_);
    }
    setDirty(true);
}

void NUICustomTitleBar::drawMuseSign(NUIRenderer& renderer, float right, float textY) {
    auto& theme = NUIThemeManager::getInstance();
    const float font = theme.getCurrentTheme().fontSizeXS;
    const float w = museSignRect_.width, h = 22.0f;
    museSignRect_ = NUIRect(std::round(right - w), getBounds().y + std::round((height_ - h) * 0.5f), w, h);
    renderer.fillRoundedRect(museSignRect_, 7.0f, theme.getColor(museHovered_ ? "surfaceRaised" : "surfaceTertiary"));
    renderer.fillCircle({museSignRect_.x + 12.0f, museSignRect_.y + h * 0.5f}, 3.0f, theme.getColor("primary"));
    renderer.drawText("Muse", {museSignRect_.x + 20.0f, textY}, font, theme.getColor("textPrimary"));
}

void NUICustomTitleBar::setHeight(float height) {
    if (height_ == height) return;
    height_ = height;
    setSize(getBounds().width, height);
    updateButtonRects();
    setDirty(true);
}

void NUICustomTitleBar::setExportProgress(float progress) {
    if (exportProgress_ == progress && exportAnimating_ == (progress < 0.0f)) return;
    exportProgress_ = progress;
    exportAnimating_ = (progress < 0.0f);
    setDirty(true);
}

void NUICustomTitleBar::setExporting(bool exporting) {
    if (isExporting_ == exporting) return;
    isExporting_ = exporting;
    if (!exporting) {
        exportProgress_ = 0.0f;
        exportAnimating_ = false;
    }
    setDirty(true);
}

void NUICustomTitleBar::onUpdate(double deltaTime) {
    NUIComponent::onUpdate(deltaTime);
    if (isExporting_ && exportAnimating_) {
        exportAnimPhase_ += static_cast<float>(deltaTime) * 3.0f;
        if (exportAnimPhase_ > 6.28318f) exportAnimPhase_ -= 6.28318f;
        setDirty(true);
    }
}

void NUICustomTitleBar::onRender(NUIRenderer& renderer) {
    AESTRA_ZONE("TitleBar_Render");
    NUIRect bounds = getBounds();
    
    // Get theme colors
    auto& themeManager = NUIThemeManager::getInstance();
    const auto& props = themeManager.getCurrentTheme();

    // Draw title bar background - flat and minimal, slightly raised over canvas.
    // The title bar is the outer bed (darkest), not a card: the panels sit on it (owner pick S, 21 Nov).
    const NUIColor bgColor = themeManager.getColor("timelineBed");
    renderer.fillRect(bounds, bgColor);
    renderer.drawLine({bounds.x, bounds.bottom() - 1.0f},
                      {bounds.right(), bounds.bottom() - 1.0f},
                      1.0f,
                      themeManager.getColor("borderSubtle").withAlpha(0.42f));

    // Draw window controls
    drawWindowControls(renderer);

    const auto text = themeManager.getColor("textPrimary").withAlpha(0.90f);
    // A tier colour, not an alpha: textSecondary x 0.58 was 3.2:1 on light, below the 4.5 floor.
    const auto muted = themeManager.getColor("textSecondary");
    const auto verifiedAccent = themeManager.getColor("success");
    const float userFont = props.fontSizeXS; // 12.0
    const std::string status = membershipStatus_;
    const NUISize statusSize = renderer.measureText(status, userFont);
    // Right-hand cluster, read right to left: window controls, the account
    // line ("Signed out · Core", plain text, one click to the membership
    // page), then the open project and whether it is saved. No pills: these
    // are statements, and a box around a statement makes it look like a mode.
    constexpr float kGapToControls = 14.0f;
    constexpr float kSeparatorW = 14.0f;
    const NUIRect textRow(bounds.x, bounds.y, 1.0f, height_);
    const float textY = renderer.calculateTextY(textRow, userFont);
    const float tierW = renderer.measureText(membershipTier_, userFont).width;
    const float tierX = minimizeButtonRect_.x - kGapToControls - tierW;
    const float statusX = tierX - kSeparatorW - statusSize.width;

    // Progressive collapse for narrow windows. The view toggle is centred on
    // the whole title bar, so on a small window it would collide with this
    // cluster. Hide the least-critical text first: project state, then the
    // project name, then "Signed out", then the tier. Primary controls never hide.
    const float toggleRightEdge = bounds.x + bounds.width * 0.5f
                                  + props.layout.viewToggleWidth * 0.5f;
    // The Muse sign's place is kept first; the project and the account make do with what is left.
    constexpr float kMuseGap = 18.0f;
    museSignRect_.width = museConnected_ ? renderer.measureText("Muse", userFont).width + 30.0f : 0.0f;
    const float kClusterGuard = 16.0f + (museConnected_ ? museSignRect_.width + kMuseGap : 0.0f);
    float clusterEdge = minimizeButtonRect_.x - kGapToControls; // the left edge of what is drawn so far
    const bool showBadge = tierX > toggleRightEdge + kClusterGuard;
    const bool showStatus = showBadge && statusX > toggleRightEdge + kClusterGuard;

    // Hit area for the account line: it opens the membership page, so it must
    // behave like a control, not a drag surface.
    constexpr float kClusterH = 22.0f;
    m_statusClusterRect = NUIRect{};
    if (showBadge) {
        const float clusterX = showStatus ? statusX : tierX;
        m_statusClusterRect = NUIRect(clusterX, bounds.y + std::round((height_ - kClusterH) * 0.5f),
                                      tierX + tierW - clusterX, kClusterH);
        clusterEdge = clusterX;
    }

    const NUIColor accountInk = m_statusHovered ? text : muted;
    if (showStatus) {
        renderer.drawText(status, {statusX, textY}, userFont, accountInk);
        // Centred in the gap by its measured width (a fixed 0.62 of the gap sat ~1.5 px right of centre).
        const float dotW = renderer.measureText("·", userFont).width;
        renderer.drawText("·", {std::round(tierX - (kSeparatorW + dotW) * 0.5f), textY}, userFont,
                          themeManager.getColor("textDisabled"));
    }
    if (showBadge) {
        if (membershipVerified_) {
            renderer.fillCircle({tierX - 8.0f, bounds.y + height_ * 0.5f}, 3.0f, verifiedAccent);
        }
        renderer.drawText(membershipTier_, {tierX, textY}, userFont,
                          membershipVerified_ ? text : accountInk);
    }

    versionChipRect_ = NUIRect();
    if (!projectName_.empty()) {
        const float clusterLeft = showBadge ? m_statusClusterRect.x : minimizeButtonRect_.x - kGapToControls;
        constexpr float kLamp = 6.0f;
        constexpr float kInnerGap = 8.0f;
        constexpr float kGapToAccount = 22.0f;
        const std::string state = projectNote_.empty() ? (projectModified_ ? "Unsaved" : "Saved") : projectNote_;
        const float nameW = renderer.measureText(projectName_, userFont).width;
        const float stateW = renderer.measureText(state, userFont).width;
        const float right = clusterLeft - (showBadge ? kGapToAccount : 0.0f);
        const float fullX = right - (nameW + kInnerGap + kLamp + 5.0f + stateW);
        const float nameOnlyX = right - nameW;
        const bool showState = fullX > toggleRightEdge + kClusterGuard;
        const bool showName = showState || nameOnlyX > toggleRightEdge + kClusterGuard;
        if (showName) {
            const float nameX = showState ? fullX : nameOnlyX;
            clusterEdge = nameX;
            renderer.drawText(projectName_, {nameX, textY}, userFont, text);
            if (showState) {
                const NUIColor lamp = (!projectNote_.empty() || projectModified_)
                                          ? themeManager.getColor("warning")
                                          : themeManager.getColor("success");
                const float lampX = nameX + nameW + kInnerGap;
                renderer.fillCircle({lampX + kLamp * 0.5f, bounds.y + height_ * 0.5f}, kLamp * 0.5f, lamp);
                renderer.drawText(state, {lampX + kLamp + 5.0f, textY}, userFont, muted);
            }
            versionChipRect_ = NUIRect();
            if (!chipBranch_.empty()) {  // which branch and version this is: a click opens the picker
                const std::string label = chipVersion_.empty() ? chipBranch_ : chipBranch_ + " \xc2\xb7 " + chipVersion_;
                const float labelW = renderer.measureText(label, userFont).width;
                const float chipW = labelW + 14.0f + 8.0f + 14.0f + 12.0f;
                const float chipX = nameX - 14.0f - chipW;
                if (chipX > toggleRightEdge + kClusterGuard) {
                    const float chipH = 24.0f;
                    clusterEdge = chipX;
                    versionChipRect_ = NUIRect(chipX, bounds.y + std::round((height_ - chipH) * 0.5f), chipW, chipH);
                    renderer.fillRect(versionChipRect_, chipHovered_ ? themeManager.getColor("surfaceRaised") : themeManager.getColor("surfaceTertiary"));
                    renderer.strokeRect(versionChipRect_, 1.0f, themeManager.getColor(chipHovered_ ? "hoverSelected" : "selectionEdge"));
                    renderer.fillCircle({versionChipRect_.x + 13.0f, versionChipRect_.y + chipH * 0.5f}, 3.5f, chipColor_);
                    renderer.drawText(label, {versionChipRect_.x + 22.0f, textY}, userFont, text);
                    const float cx = versionChipRect_.right() - 14.0f, cy = versionChipRect_.y + chipH * 0.5f;
                    renderer.drawLine({cx - 3.5f, cy - 1.5f}, {cx, cy + 2.0f}, 1.3f, muted);
                    renderer.drawLine({cx, cy + 2.0f}, {cx + 3.5f, cy - 1.5f}, 1.3f, muted);
                }
            }
            if (showBadge) {
                const float divX = std::round(right + kGapToAccount * 0.5f) + 0.5f;
                renderer.drawLine({divX, bounds.y + 10.0f}, {divX, bounds.bottom() - 10.0f}, 1.0f,
                                  themeManager.getColor("divider"));
            }
        }
    }

    if (museConnected_) drawMuseSign(renderer, clusterEdge - kMuseGap, textY);

    // Render grouped view toggle background so the segmented control reads as
    // a single unit.
    {
        const auto& props = themeManager.getCurrentTheme();
        const float viewW = static_cast<float>(props.layout.viewToggleWidth);
        const float viewH = static_cast<float>(props.layout.viewToggleHeight);
        const float centerX = bounds.x + bounds.width * 0.5f;
        const float rectW = viewW + 4.0f; // 2px internal padding each side
        const float rectH = viewH + 4.0f;
        const float rectX = std::round(centerX - rectW * 0.5f);
        const float rectY = bounds.y + std::round((height_ - rectH) * 0.5f);
        NUIRect toggleBg(rectX, rectY, rectW, rectH);
        // No plate behind the switch: it is its own sunk pill track (NUISegmentedControl::paintPill), flush with the
        // bar like every other well. A 6 px-radius filled + outlined rectangle here showed as a ring around the round
        // track in every theme (owner, 19 Dec 2026). The hairline to its right still sets it apart.
        renderer.drawLine({toggleBg.right() + 16.0f, toggleBg.y}, {toggleBg.right() + 16.0f, toggleBg.bottom()},
                          1.0f, themeManager.getColor("border").withAlpha(0.24f));
    }

    // The menu bar collapses to one "Menu" button before its items would reach the view switcher (owner, 21 Nov 2026: at 660 px "Help" ran
    // into it). The switcher is centred, so its left edge is a function of the width alone (NUICustomTitleBar menu rule).
    for (const auto& child : getChildren()) {
        if (auto menu = std::dynamic_pointer_cast<NUIMenuBar>(child)) {
            const auto mb = menu->getBounds();
            const float toggleLeft = std::round(bounds.x + bounds.width * 0.5f - (static_cast<float>(themeManager.getCurrentTheme().layout.viewToggleWidth) + 4.0f) * 0.5f);
            menu->setCollapsed(mb.x + mb.width + 12.0f > toggleLeft);
        }
    }

    // Render custom children (NUIMenuBar, view toggle, etc.)
    renderChildren(renderer);
}

void NUICustomTitleBar::drawWindowControls(NUIRenderer& renderer) {
    auto& themeManager = NUIThemeManager::getInstance();
    // Use config colors for hover states
    NUIColor hoverBgColor = themeManager.getColor("selectionTint");
    NUIColor closeHoverBg = themeManager.getColor("error");
    NUIColor exportColor = themeManager.getColor("selected");
    const NUIColor exportTrack = themeManager.getColor("selectionTint");
    NUIColor iconColor = themeManager.getColor("textPrimary").withAlpha(0.94f);

    // Draw export button (left of window controls)
    if (isExporting_) {
        // Animated progress bar inside export button
        if (exportAnimating_) {
            // Indeterminate: sliding bar animation
            float phase = std::sin(exportAnimPhase_) * 0.5f + 0.5f;
            float barWidth = exportButtonRect_.width * 0.4f;
            float barX = exportButtonRect_.x + (exportButtonRect_.width - barWidth) * phase;
            renderer.fillRoundedRect(exportButtonRect_, buttonRadius(exportButtonRect_.height), exportTrack);
            renderer.fillRoundedRect(NUIRect(barX, exportButtonRect_.y + 4.0f, barWidth, exportButtonRect_.height - 8.0f), 3.0f, exportColor);
        } else if (exportProgress_ >= 0.0f) {
            // Determinate progress
            renderer.fillRoundedRect(exportButtonRect_, buttonRadius(exportButtonRect_.height), exportTrack);
            float filledWidth = std::max(2.0f, exportButtonRect_.width * exportProgress_);
            renderer.fillRoundedRect(NUIRect(exportButtonRect_.x + 2.0f, exportButtonRect_.y + 4.0f,
                                             filledWidth - 4.0f, exportButtonRect_.height - 8.0f), 3.0f, exportColor);
        }
        // Show percentage text
        int pct = static_cast<int>(exportProgress_ * 100.0f);
        std::string pctText = std::to_string(pct) + "%";
        auto textSize = renderer.measureText(pctText, 9.0f);
        float textX = exportButtonRect_.x + (exportButtonRect_.width - textSize.width) * 0.5f;
        float textY = exportButtonRect_.y + (exportButtonRect_.height - 9.0f) * 0.5f;
        renderer.drawText(pctText, NUIPoint(textX, textY), 9.0f, themeManager.getColor("textPrimary").withAlpha(0.96f));
    }
    
    // Draw minimize button
    if (hoveredButton_ == HoverButton::Minimize) {
        // Rounded hover effect
        renderer.fillRoundedRect(minimizeButtonRect_, buttonRadius(minimizeButtonRect_.height), hoverBgColor);
    }
    minimizeIcon_->setColor(iconColor);
    NUIPoint minCenter(minimizeButtonRect_.x + minimizeButtonRect_.width * 0.5f,
                       minimizeButtonRect_.y + minimizeButtonRect_.height * 0.5f);
    float iconOffset = 8.0f; // Center the 16px icon
    minimizeIcon_->setPosition(minCenter.x - iconOffset, minCenter.y - iconOffset);
    minimizeIcon_->onRender(renderer);
    
    // Draw maximize/restore button
    if (hoveredButton_ == HoverButton::Maximize) {
        // Rounded hover effect
        renderer.fillRoundedRect(maximizeButtonRect_, buttonRadius(maximizeButtonRect_.height), hoverBgColor);
    }
    NUIPoint maxCenter(maximizeButtonRect_.x + maximizeButtonRect_.width * 0.5f,
                       maximizeButtonRect_.y + maximizeButtonRect_.height * 0.5f);
    
    // Use appropriate icon based on maximized state and set to white
    auto& maxIcon = isMaximized_ ? restoreIcon_ : maximizeIcon_;
    maxIcon->setColor(iconColor);
    maxIcon->setPosition(maxCenter.x - iconOffset, maxCenter.y - iconOffset);
    maxIcon->onRender(renderer);
    
    // Draw close button with red hover
    if (hoveredButton_ == HoverButton::Close) {
        // Rounded hover effect
        renderer.fillRoundedRect(closeButtonRect_, buttonRadius(closeButtonRect_.height), closeHoverBg.withAlpha(0.88f));
    }
    closeIcon_->setColor(themeManager.getColor("textPrimary").withAlpha(hoveredButton_ == HoverButton::Close ? 1.0f : 0.94f));
    NUIPoint closeCenter(closeButtonRect_.x + closeButtonRect_.width * 0.5f,
                         closeButtonRect_.y + closeButtonRect_.height * 0.5f);
    closeIcon_->setPosition(closeCenter.x - iconOffset, closeCenter.y - iconOffset);
    closeIcon_->onRender(renderer);
}

bool NUICustomTitleBar::onMouseEvent(const NUIMouseEvent& event) {
    NUIPoint mousePos = event.position;
    
    // Let children handle events first (NUIMenuBar, view toggle, etc.)
    if (NUIComponent::onMouseEvent(event)) {
        return true;
    }
    
    // Update hover state for window controls
    HoverButton previousHover = hoveredButton_;
    hoveredButton_ = HoverButton::None;
    
    bool previousExportHover = exportHovered_;
    exportHovered_ = false;

    const bool statusClusterHit = !m_statusClusterRect.isEmpty()
                                  && m_statusClusterRect.contains(mousePos);
    const bool chipHit = !versionChipRect_.isEmpty() && versionChipRect_.contains(mousePos);
    const bool museHit = museConnected_ && museSignRect_.contains(mousePos);
    if (museHit != museHovered_) {
        museHovered_ = museHit;
        if (museHit) showRemoteTooltip("Muse is connected to this song", museSignRect_, &museSignRect_);
        else hideRemoteTooltip(&museSignRect_);
        setDirty(true);
    }
    if (chipHit != chipHovered_) { chipHovered_ = chipHit; setDirty(true); }
    if (statusClusterHit != m_statusHovered) {
        m_statusHovered = statusClusterHit;
        setDirty(true);
    }

    if (false && isPointInButton(mousePos, exportButtonRect_) && !isExporting_) {
        exportHovered_ = true;
    } else if (isPointInButton(mousePos, minimizeButtonRect_)) {
        hoveredButton_ = HoverButton::Minimize;
    } else if (isPointInButton(mousePos, maximizeButtonRect_)) {
        hoveredButton_ = HoverButton::Maximize;
    } else if (isPointInButton(mousePos, closeButtonRect_)) {
        hoveredButton_ = HoverButton::Close;
    }
    
    // Mark dirty if hover state changed
    if (previousHover != hoveredButton_ || previousExportHover != exportHovered_) {
        setDirty(true);
    }
    
    if (event.pressed && event.button == NUIMouseButton::Left) {
        if (museHit) {
            if (onMuseSign_) onMuseSign_(museSignRect_.x);
            return true;
        }
        if (chipHit) {
            if (onVersionChip_) onVersionChip_(versionChipRect_.x);
            return true;
        }
        // Membership status cluster opens the account page
        if (statusClusterHit) {
            if (onMembershipClicked_) onMembershipClicked_();
            return true;
        }
        // Check export button first
        if (false && isPointInButton(mousePos, exportButtonRect_) && !isExporting_) {
            if (onExportRequested_) onExportRequested_();
            return true;
        }
        // Check if clicking on window controls
        if (isPointInButton(mousePos, minimizeButtonRect_)) {
            handleButtonClick(minimizeButtonRect_);
            if (onMinimize_) onMinimize_();
            return true;
        }
        else if (isPointInButton(mousePos, maximizeButtonRect_)) {
            handleButtonClick(maximizeButtonRect_);
            if (onMaximize_) onMaximize_();
            return true;
        }
        else if (isPointInButton(mousePos, closeButtonRect_)) {
            handleButtonClick(closeButtonRect_);
            if (onClose_) onClose_();
            return true;
        }
        // Window dragging is now handled by Windows via WM_NCHITTEST
    }
    
    return false;
}

void NUICustomTitleBar::onResize(int width, int height) {
    // Update our size
    setSize(width, height_);
    
    // Update button positions
    updateButtonRects();
    
    // Call parent resize
    NUIComponent::onResize(width, height);
}

void NUICustomTitleBar::updateButtonRects() {
    NUIRect bounds = getBounds();

    // Button dimensions - Smaller, more spaced out (Ableton/FL style)
    float buttonWidth = 34.0f;
    float buttonHeight = 24.0f;
    float buttonY = bounds.y + (height_ - buttonHeight) * 0.5f; // Vertically centered
    float spacing = 4.0f;

    // Position buttons from right edge with padding
    float currentX = bounds.x + bounds.width - buttonWidth - 8.0f;

    closeButtonRect_ = NUIRect(currentX, buttonY, buttonWidth, buttonHeight);
    currentX -= (buttonWidth + spacing);

    maximizeButtonRect_ = NUIRect(currentX, buttonY, buttonWidth, buttonHeight);
    currentX -= (buttonWidth + spacing);

    minimizeButtonRect_ = NUIRect(currentX, buttonY, buttonWidth, buttonHeight);
    currentX -= (buttonWidth + spacing + 10.0f);

    // Export button (left of minimize)
    exportButtonRect_ = NUIRect(currentX, buttonY, 24.0f, buttonHeight);
}

bool NUICustomTitleBar::isPointInButton(const NUIPoint& point, const NUIRect& buttonRect) {
    return point.x >= buttonRect.x && point.x <= buttonRect.x + buttonRect.width &&
           point.y >= buttonRect.y && point.y <= buttonRect.y + buttonRect.height;
}

void NUICustomTitleBar::handleButtonClick(const NUIRect& buttonRect) {
    // Visual feedback for button click
    setDirty(true);
}

Aestra::HitTestResult NUICustomTitleBar::hitTest(const NUIPoint& point) {
    // 1. Check Window Controls
    // We return Client because NUICustomTitleBar handles the clicks/hover itself in onMouseEvent.
    // Returning Caption or HTCLOSE would trigger Windows default handling which we don't want for custom drawn buttons.
    if (isPointInButton(point, minimizeButtonRect_)) return Aestra::HitTestResult::Client;
    if (isPointInButton(point, maximizeButtonRect_)) return Aestra::HitTestResult::Client;
    if (isPointInButton(point, closeButtonRect_)) return Aestra::HitTestResult::Client;

    // 2. Membership status cluster is a control (opens the account page), not
    //    caption drag surface. Without this, Windows would treat a click here
    //    as a window drag and swallow the press.
    if (!m_statusClusterRect.isEmpty() && m_statusClusterRect.contains(point)) {
        return Aestra::HitTestResult::Client;
    }

    if (!versionChipRect_.isEmpty() && versionChipRect_.contains(point)) return Aestra::HitTestResult::Client;

    if (museConnected_ && museSignRect_.contains(point)) return Aestra::HitTestResult::Client;

    // 3. Check Child Components (Menu Bar, Mode Toggle, etc.)
    // Recursively check if point hits any interactive child
    const auto& children = getChildren();
    for (auto it = children.rbegin(); it != children.rend(); ++it) {
        auto& child = *it;
        if (child->isVisible() && child->getBounds().contains(point)) {
            return Aestra::HitTestResult::Client;
        }
    }

    // 4. Fallback to Caption (Drag area)
    return Aestra::HitTestResult::Caption;
}

} // namespace AestraUI

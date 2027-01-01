// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "NUIIcon.h"
#include "../Core/NUIAppIcons.h"
#include "NUIThemeSystem.h"
#include "NUIRenderer.h"

namespace AestraUI {

// ============================================================================
// NUIIcon Implementation
// ============================================================================

NUIIcon::NUIIcon()
    : NUIComponent()
{
    updateBounds();
}

NUIIcon::NUIIcon(const std::string& svgContent)
    : NUIComponent()
{
    loadSVG(svgContent);
    updateBounds();
}

void NUIIcon::onRender(NUIRenderer& renderer) {
    if (!svgDoc_) return;
    
    NUIRect bounds = getBounds();
    
    if (hasCustomColor_) {
        NUISVGRenderer::render(renderer, *svgDoc_, bounds, color_);
    } else {
        NUISVGRenderer::render(renderer, *svgDoc_, bounds);
    }
}

void NUIIcon::renderAt(NUIRenderer& renderer, const NUIRect& rect, const NUIColor& color) {
    if (!svgDoc_) return;
    NUISVGRenderer::render(renderer, *svgDoc_, rect, color);
}

void NUIIcon::loadSVG(const std::string& svgContent) {
    // Re-loading the same artwork (a widget re-applying its icon every frame) must neither
    // re-parse nor invalidate (SPEC 3 §4).
    if (svgDoc_ && svgContent == loadedSvgContent_) return;
    loadedSvgContent_ = svgContent;
    svgDoc_ = NUISVGParser::parse(svgContent);
    updateBounds();
    setDirty(true);
}

void NUIIcon::loadSVGFile(const std::string& filePath) {
    loadedSvgContent_.clear(); // a later loadSVG() of the old inline content must reload, not skip
    svgDoc_ = NUISVGParser::parseFile(filePath);
    updateBounds();
    setDirty(true);
}

void NUIIcon::setIconSize(NUIIconSize size) {
    float s = static_cast<float>(size);
    setIconSize(s, s);
}

// Setters invalidate only on a real change. Widgets re-apply icon colours and sizes from
// their render/update paths every frame; an unconditional setDirty there re-dirtied the
// root during render, so the app never went idle: ~4,100 icon invalidations a second
// with nothing changing (SPEC 3 §4).
void NUIIcon::setIconSize(float width, float height) {
    if (iconWidth_ == width && iconHeight_ == height) return;
    iconWidth_ = width;
    iconHeight_ = height;
    updateBounds();
    setDirty(true);
}

void NUIIcon::setColor(const NUIColor& color) {
    // Setters invalidate only on a real change (SPEC 3 §4). The old guard
    // required themeColorName_ to be empty, so an icon that had been given a
    // theme colour re-dirtied every time a surface re-applied the same
    // resolved colour explicitly — the pixels were identical and nothing
    // changed, yet the component claimed otherwise.
    const bool changed = !(hasCustomColor_ && color_ == color);
    color_ = color;
    hasCustomColor_ = true;
    themeColorName_.clear();
    if (changed) {
        setDirty(true);
    }
}

void NUIIcon::setColorFromTheme(const std::string& colorName) {
    auto& themeManager = NUIThemeManager::getInstance();
    const NUIColor resolved = themeManager.getColor(colorName);
    if (hasCustomColor_ && themeColorName_ == colorName && color_ == resolved) return;
    color_ = resolved;
    hasCustomColor_ = true;
    themeColorName_ = colorName;
    setDirty(true);
}

void NUIIcon::onThemeChanged(const NUIThemeProperties& theme) {
    (void)theme;
    if (!themeColorName_.empty())
        color_ = NUIThemeManager::getInstance().getColor(themeColorName_);
    NUIComponent::onThemeChanged(theme);
}

void NUIIcon::updateBounds() {
    setSize(iconWidth_, iconHeight_);
}

// ============================================================================
// Predefined Icons
// ============================================================================

std::shared_ptr<NUIIcon> NUIIcon::createCopyIcon() {
    const char* svg = R"(
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2">
            <rect x="9" y="9" width="13" height="13" rx="2" ry="2"/>
            <path d="M5 15H4a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2h9a2 2 0 0 1 2 2v1"/>
        </svg>
    )";
    
    auto icon = std::make_shared<NUIIcon>(svg);
    icon->setColorFromTheme("textPrimary");
    return icon;
}

std::shared_ptr<NUIIcon> NUIIcon::createCheckIcon() {
    const char* svg = R"(
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2">
            <polyline points="20 6 9 17 4 12"/>
        </svg>
    )";
    
    auto icon = std::make_shared<NUIIcon>(svg);
    icon->setColorFromTheme("success");
    return icon;
}

std::shared_ptr<NUIIcon> NUIIcon::createChevronRightIcon() {
    const char* svg = Icons::kChevronRight;
    
    auto icon = std::make_shared<NUIIcon>(svg);
    icon->setColorFromTheme("textSecondary");
    return icon;
}

std::shared_ptr<NUIIcon> NUIIcon::createChevronLeftIcon() {
    const char* svg = Icons::kChevronLeft;

    auto icon = std::make_shared<NUIIcon>(svg);
    icon->setColorFromTheme("textSecondary");
    return icon;
}

std::shared_ptr<NUIIcon> NUIIcon::createTrashIcon() {
    const char* svg = R"(
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2">
            <polyline points="3 6 5 6 21 6"/>
            <rect x="5" y="6" width="14" height="15" rx="2" />
            <line x1="10" y1="11" x2="10" y2="17"/>
            <line x1="14" y1="11" x2="14" y2="17"/>
            <path d="M9 6V4a1 1 0 0 1 1-1h4a1 1 0 0 1 1 1v2"/>
        </svg>
    )";
    
    auto icon = std::make_shared<NUIIcon>(svg);
    icon->setColorFromTheme("textSecondary");
    return icon;
}

} // namespace AestraUI

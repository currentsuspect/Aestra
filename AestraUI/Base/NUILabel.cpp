// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "NUILabel.h"
#include "NUITheme.h"
#include "NUIThemeSystem.h"
#include "Graphics/NUIRenderer.h"
#include <algorithm>
#include <cmath>

namespace AestraUI {

NUILabel::NUILabel(const std::string& text)
    : text_(text)
{
    const auto& theme = NUIThemeManager::getInstance().getCurrentTheme();
    textColor_ = theme.textPrimary;
    backgroundColor_ = NUIColor::transparent();
    borderColor_ = theme.borderSubtle;
    fontSize_ = theme.fontSizeM;
    setSize(100, theme.layout.compactControlHeight);
}

void NUILabel::onRender(NUIRenderer& renderer)
{
    auto bounds = getBounds();
    if (bounds.isEmpty()) return;

    // Draw background if visible
    if (backgroundVisible_)
    {
        renderer.fillRect(bounds, backgroundColor_);
    }

    // Draw border if visible
    if (borderVisible_ && borderWidth_ > 0.0f)
    {
        renderer.strokeRect(bounds, borderWidth_, borderColor_);
    }

    // Draw text
    if (!text_.empty())
    {
        float fontSize = fontSize_;
        
        // OPTIMIZATION: Cache text measurements - only measure when text or size changes
        if (!textSizeValid_) {
            // Standard flush measurement - trust the renderer
            cachedTextSize_ = renderer.measureText(text_, fontSize);
            
            textSizeValid_ = true;
        }
        
        std::string displayText = text_;
        NUISize displaySize = cachedTextSize_;

        // Single-line ellipsis truncation to avoid text bleeding into adjacent UI.
        const float pad = kTextInset;
        const float availableWidth = std::max(0.0f, bounds.width - pad * 2.0f);
        if (ellipsize_ && !multiline_ && availableWidth > 0.0f && cachedTextSize_.width > availableWidth) {
            const std::string ellipsis = "...";
            const float ellipsisW = renderer.measureText(ellipsis, fontSize).width;

            if (ellipsisW >= availableWidth) {
                displayText = ellipsis;
            } else {
                size_t lo = 0;
                size_t hi = text_.size();

                while (lo < hi) {
                    const size_t mid = (lo + hi + 1) / 2;
                    const std::string candidate = text_.substr(0, mid);
                    const float candidateW = renderer.measureText(candidate, fontSize).width;
                    if (candidateW + ellipsisW <= availableWidth) {
                        lo = mid;
                    } else {
                        hi = mid - 1;
                    }
                }

                displayText = text_.substr(0, lo) + ellipsis;
            }

            displaySize = renderer.measureText(displayText, fontSize);
        }
        
        // Calculate text position based on alignment
        // Use actual measured text height for proper vertical centering
        float textX = bounds.x;
        float textY = renderer.labelTop(bounds.y + bounds.height * 0.5f, fontSize, bounds.y + (bounds.height - displaySize.height) * 0.5f);
        
        switch (alignment_)
        {
            case Alignment::Left:
                textX = bounds.x + pad; // Small padding from left edge
                break;
            case Alignment::Center:
                textX = bounds.x + (bounds.width - displaySize.width) / 2.0f;
                break;
            case Alignment::Right:
                textX = bounds.x + bounds.width - displaySize.width - pad; // Small padding from right edge
                break;
            case Alignment::Justified:
                textX = bounds.x + pad; // Fallback to left for now
                break;
        }
        
        // Sub-pixel positioning for smooth text rendering
        // We pass floating point coordinates directly to the renderer
        renderer.drawText(displayText, NUIPoint(textX, textY), fontSize, textColor_);
    }
}

void NUILabel::onThemeChanged(const NUIThemeProperties& theme)
{
    if (!customTextColor_)
        textColor_ = theme.textPrimary;
    if (!customBackgroundColor_)
        backgroundColor_ = NUIColor::transparent();
    if (!customBorderColor_)
        borderColor_ = theme.borderSubtle;
    textSizeValid_ = false;
    NUIComponent::onThemeChanged(theme);
}

void NUILabel::setText(const std::string& text)
{
    if (text_ != text) {
        text_ = text;
        textSizeValid_ = false; // Invalidate cache when text changes
        repaint();
    }
}

// Setters invalidate only on a real change (like setText): re-applying the same value
// from a render/update path every frame kept the UI redrawing at idle (SPEC 3 §4).
void NUILabel::setFont(std::shared_ptr<NUIFont> font)
{
    if (m_font == font) return;
    m_font = font;
    repaint();
}

void NUILabel::setTextColor(const NUIColor& color)
{
    if (customTextColor_ && textColor_ == color) return;
    textColor_ = color;
    customTextColor_ = true;
    repaint();
}

void NUILabel::setFontSize(float size)
{
    if (fontSize_ == size) return;
    fontSize_ = size;
    textSizeValid_ = false;
    repaint();
}

void NUILabel::setAlignment(Alignment alignment)
{
    if (alignment_ == alignment) return;
    alignment_ = alignment;
    repaint();
}

void NUILabel::setMultiline(bool multiline)
{
    if (multiline_ == multiline) return;
    multiline_ = multiline;
    repaint();
}

void NUILabel::setWordWrap(bool wordWrap)
{
    if (wordWrap_ == wordWrap) return;
    wordWrap_ = wordWrap;
    repaint();
}

void NUILabel::setEllipsize(bool ellipsize)
{
    if (ellipsize_ != ellipsize) {
        ellipsize_ = ellipsize;
        repaint();
    }
}

void NUILabel::setBackgroundColor(const NUIColor& color)
{
    if (customBackgroundColor_ && backgroundColor_ == color) return;
    backgroundColor_ = color;
    customBackgroundColor_ = true;
    repaint();
}

void NUILabel::setBackgroundVisible(bool visible)
{
    if (backgroundVisible_ == visible) return;
    backgroundVisible_ = visible;
    repaint();
}

void NUILabel::setBorderColor(const NUIColor& color)
{
    if (customBorderColor_ && borderColor_ == color) return;
    borderColor_ = color;
    customBorderColor_ = true;
    repaint();
}

void NUILabel::setBorderWidth(float width)
{
    if (borderWidth_ == width) return;
    borderWidth_ = width;
    repaint();
}

void NUILabel::setBorderVisible(bool visible)
{
    if (borderVisible_ == visible) return;
    borderVisible_ = visible;
    repaint();
}

void NUILabel::setEditable(bool editable)
{
    editable_ = editable;
}

} // namespace AestraUI

// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIComponent.h"
#include "NUITypes.h"
#include <memory>
#include <string>

namespace AestraUI {

class NUIFont;

/**
 * NUILabel - A text display component
 * Replaces juce::Label with AestraUI styling and theming
 */
class NUILabel : public NUIComponent
{
public:
    /// Where left-aligned text starts inside the label's bounds. Anything lined up under a label adds this.
    static constexpr float kTextInset = 4.0f;

    // Text alignment options
    enum class Alignment
    {
        Left,
        Center,
        Right,
        Justified
    };

    NUILabel(const std::string& text = "");
    ~NUILabel() override = default;

    // Component interface
    void onRender(NUIRenderer& renderer) override;
    void onThemeChanged(const NUIThemeProperties& theme) override;

    // Text properties
    void setText(const std::string& text);
    const std::string& getText() const { return text_; }

    void setFont(std::shared_ptr<NUIFont> font);
    std::shared_ptr<NUIFont> getFont() const { return m_font; }

    void setTextColor(const NUIColor& color);
    NUIColor getTextColor() const { return textColor_; }
    void setFontSize(float size);
    float getFontSize() const { return fontSize_; }

    void setAlignment(Alignment alignment);
    Alignment getAlignment() const { return alignment_; }

    void setMultiline(bool multiline);
    bool isMultiline() const { return multiline_; }

    void setWordWrap(bool wordWrap);
    bool isWordWrap() const { return wordWrap_; }

    // Single-line truncation
    void setEllipsize(bool ellipsize);
    bool isEllipsize() const { return ellipsize_; }

    // Background
    void setBackgroundColor(const NUIColor& color);
    NUIColor getBackgroundColor() const { return backgroundColor_; }

    void setBackgroundVisible(bool visible);
    bool isBackgroundVisible() const { return backgroundVisible_; }

    // Border
    void setBorderColor(const NUIColor& color);
    NUIColor getBorderColor() const { return borderColor_; }

    void setBorderWidth(float width);
    float getBorderWidth() const { return borderWidth_; }

    void setBorderVisible(bool visible);
    bool isBorderVisible() const { return borderVisible_; }

    // Utility
    void setEditable(bool editable);
    bool isEditable() const { return editable_; }

private:
    std::string text_;
    std::shared_ptr<NUIFont> m_font { nullptr };  // Stored for future NUIFont integration
    NUIColor textColor_ = NUIColor::fromHex(0xffffffff);
    float fontSize_ = 14.0f;
    Alignment alignment_ = Alignment::Left;
    bool multiline_ = false;
    bool wordWrap_ = true;
    bool ellipsize_ = false;
    
    // Background
    NUIColor backgroundColor_ = NUIColor::fromHex(0x00000000); // Transparent
    bool backgroundVisible_ = false;
    
    // Border
    NUIColor borderColor_ = NUIColor::fromHex(0xff666666);
    float borderWidth_ = 1.0f;
    bool borderVisible_ = false;
    
    // Editable state
    bool editable_ = false;
    bool customTextColor_ = false;
    bool customBackgroundColor_ = false;
    bool customBorderColor_ = false;
    
    // OPTIMIZATION: Cache text measurements
    mutable NUISize cachedTextSize_{0, 0};
    mutable bool textSizeValid_ = false;
};

} // namespace AestraUI

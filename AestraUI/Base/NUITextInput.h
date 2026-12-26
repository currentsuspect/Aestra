// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "../Graphics/ButtonShape.h"
#include "NUIComponent.h"
#include "NUITypes.h"
#include <chrono>
#include <functional>
#include <utility>
#include <string>

namespace AestraUI {

/**
 * Text layout line — canonical navigation structure
 * INVARIANT: charX.size() >= 1 (always contains at least position 0.0f)
 */
struct TextLine {
    int startIndex = 0;      // inclusive char index in full text
    int endIndex = 0;        // exclusive char index (excludes newline)
    float y = 0.0f;          // baseline Y position (local text-space, offset from top)
    float height = 0.0f;     // line height

    std::vector<float> charX;  // x position per char relative to line start
};

/**
 * NUITextInput - A text input field component
 * Supports single-line and multi-line text input with cursor and selection
 * Replaces juce::TextEditor with AestraUI styling and theming
 */
class NUITextInput : public NUIComponent
{
public:
    // Input types
    enum class InputType
    {
        Text,           // General text input
        Password,       // Password input (masked)
        Number,         // Numeric input only
        Email,          // Email input
        URL             // URL input
    };

    // Text justification
    enum class Justification
    {
        Left,
        Center,
        Right
    };

    NUITextInput(const std::string& text = "");
    ~NUITextInput() override = default;

    // Component interface
    void onRender(NUIRenderer& renderer) override;
    void onThemeChanged(const NUIThemeProperties& theme) override;
    bool onMouseEvent(const NUIMouseEvent& event) override;
    bool onKeyEvent(const NUIKeyEvent& event) override;
    void onFocusGained() override;
    void onFocusLost() override;
    void onMouseEnter() override;
    void onMouseLeave() override;

    // Text properties
    void setText(const std::string& text);
    const std::string& getText() const { return text_; }

    void setPlaceholderText(const std::string& placeholder);
    const std::string& getPlaceholderText() const { return placeholderText_; }

    void setShowPlaceholderWhenFocused(bool show);
    bool isShowPlaceholderWhenFocused() const { return showPlaceholderWhenFocused_; }

    void setInputType(InputType type);
    InputType getInputType() const { return inputType_; }

    void setJustification(Justification justification);
    Justification getJustification() const { return justification_; }

    void setMultiline(bool multiline);
    bool isMultiline() const { return multiline_; }

    void setWordWrap(bool wordWrap);
    bool isWordWrap() const { return wordWrap_; }

    void setReadOnly(bool readOnly);
    bool isReadOnly() const { return readOnly_; }

    void setPasswordCharacter(char character);
    char getPasswordCharacter() const { return passwordCharacter_; }

    // Selection and cursor
    void setSelection(int start, int end);
    int getSelectionStart() const { return selectionStart_; }
    int getSelectionEnd() const { return selectionEnd_; }
    int getSelectionLength() const { return selectionEnd_ - selectionStart_; }

    void setCaretPosition(int position);
    int getCaretPosition() const { return caretPosition_; }

    void selectAll();
    void clearSelection();

    // Text limits
    void setMaxLength(int maxLength);
    int getMaxLength() const { return maxLength_; }

    void setMinLength(int minLength);
    int getMinLength() const { return minLength_; }

    // Visual properties
    void setTextColor(const NUIColor& color);
    NUIColor getTextColor() const { return textColor_; }

    void setBackgroundColor(const NUIColor& color);
    NUIColor getBackgroundColor() const { return backgroundColor_; }

    void setBackgroundVisible(bool visible);
    bool isBackgroundVisible() const { return backgroundVisible_; }

    void setBorderColor(const NUIColor& color);
    NUIColor getBorderColor() const { return borderColor_; }

    void setFocusedBorderColor(const NUIColor& color);
    NUIColor getFocusedBorderColor() const { return focusedBorderColor_; }

    void setPlaceholderColor(const NUIColor& color);
    NUIColor getPlaceholderColor() const { return placeholderColor_; }

    void setSelectionColor(const NUIColor& color);
    NUIColor getSelectionColor() const { return selectionColor_; }

    void setCaretColor(const NUIColor& color);
    NUIColor getCaretColor() const { return caretColor_; }
    
    // Validation properties
    void setValidationError(bool hasError);
    bool hasValidationError() const { return hasValidationError_; }
    
    void setValidationSuccess(bool hasSuccess);
    bool hasValidationSuccess() const { return hasValidationSuccess_; }

    void setBorderWidth(float width);
    float getBorderWidth() const { return borderWidth_; }

    void setBorderRadius(float radius);
    float getBorderRadius() const { return borderRadius_; }

    void setPadding(float padding);
    float getPadding() const { return padding_; }

    /// How big the text is drawn: a page's title is typed at the size it will be read. 0 = the theme's text size.
    void setTextSize(float size) { textSize_ = size; needsStructuralLayoutUpdate_ = needsMeasurementUpdate_ = true; setDirty(true); }
    float textSize() const;


    // Scrolling
    void setScrollBarVisible(bool visible);
    bool isScrollBarVisible() const { return scrollBarVisible_; }

    void setScrollPosition(float position);
    float getScrollPosition() const { return scrollPosition_; }

    // Event callbacks
    void setOnTextChange(std::function<void(const std::string&)> callback);
    void setOnReturnKey(std::function<void()> callback);
    void setOnEscapeKey(std::function<void()> callback);
    // Fired for Up (-1) / Down (+1) in single-line inputs only (multiline
    // keeps caret behavior). Null by default: unwired inputs behave exactly
    // as before. Lets popup lists with an embedded search field (mixer
    // insert dropdown) move selection without stealing focus from typing.
    void setOnArrowKey(std::function<void(int direction)> callback);
    // Fired for Tab. Null by default, and an unwired input ignores Tab as it always has. Lets the plugin finder's
    // search field open the full list without leaving the field.
    void setOnTabKey(std::function<void()> callback) { m_onTabKeyCallback = std::move(callback); }
    void setOnFocusGained(std::function<void()> callback);
    void setOnFocusLost(std::function<void()> callback);

    // Utility
    void clear();
    void insertText(const std::string& text);
    void deleteSelectedText();
    void deleteText(int start, int end);
    std::string getSelectedText() const;
    void setTextToShowWhenEmpty(const std::string& text);

protected:
    // Override these for custom text input behavior
    virtual void drawBackground(NUIRenderer& renderer);
    virtual void drawText(NUIRenderer& renderer);
    virtual void drawSelection(NUIRenderer& renderer);
    virtual void drawCaret(NUIRenderer& renderer);
    virtual void drawPlaceholder(NUIRenderer& renderer);

    // Text layout
    virtual void updateTextLayout();
    virtual NUIPoint getTextPosition(int characterIndex) const;
    virtual int getCharacterIndexAtPosition(const NUIPoint& position) const;

    /**
     * @brief Horizontal offset a line's glyphs receive from the justification.
     *
     * Text drawing applies this offset, but the caret and selection rects were
     * computed from raw charX values, so on a centred or right-aligned field
     * both were drawn against the left edge while the text sat elsewhere.
     * Left-aligned fields (the default) get 0 and are unaffected.
     *
     * Protected, not public: TextLine is a layout internal, and exposing it
     * would pin the layout model to the widget's API. Tests reach it through a
     * subclass.
     */
    float justificationOffsetForLine(const TextLine& line, float availableWidth) const;

    // Layout helpers (overridable / testable)
    void invalidateLayout();
    int findLineForCaret(int caretPos) const;
    int getColumnInLine(int caretPos, int lineIndex) const;
    static bool isWordChar(char c);

    // A page of text (setMultiline), in NUITextInputPage.cpp: lines break at the box's width and the page scrolls.
    bool isSingleLine() const { return !multiline_ || layoutLines_.empty(); }
    void wrapLines();                         ///< breaks the measured lines at the box's width, between words
    int lastPlaceIn(const TextLine& line) const; ///< where a click past the line's end puts the caret
    void keepCaretInView();
    bool scrollPage(float wheel);
    float pageScroll() const { return scrollY_; }

    // Coordinate-space helpers: convert local text-space -> widget-space
    float getLineRenderY(const TextLine& line) const;
    NUIPoint getCaretRenderPosition() const;

    // Input validation
    virtual bool isValidCharacter(char character) const;
    virtual bool isValidText(const std::string& text) const;

private:
    struct EditSnapshot {
        std::string text;
        int caret{0};
        int selectionStart{0};
        int selectionEnd{0};
        bool hasSelection{false};
    };
    bool undoTextEdit();
    bool redoTextEdit();
    void restoreEditSnapshot(const EditSnapshot& snapshot);
    void updateCaretPosition();
    void updateSelection();
    void handleTextInput(const std::string& text);
    void handleKeyInput(const NUIKeyEvent& event);
    void moveCaret(int direction, bool extendSelection = false);
    void moveCaretToLine(int line, bool extendSelection = false);
    void moveCaretToWord(int direction, bool extendSelection = false);
    void deleteCharacter(int direction);
    void insertCharacter(char character);
    void triggerTextChange();
    void drawPagePlaceholder(NUIRenderer& renderer);

    // Enhanced drawing methods
    void drawEnhancedBackground(NUIRenderer& renderer);
    void drawAnimatedCaret(NUIRenderer& renderer);
    void triggerReturnKey();
    void triggerEscapeKey();

    // Text content
    std::string text_;
    std::vector<EditSnapshot> m_undoEdits;
    std::vector<EditSnapshot> m_redoEdits;
    std::string placeholderText_;
    bool showPlaceholderWhenFocused_ = false;
    InputType inputType_ = InputType::Text;
    Justification justification_ = Justification::Left;
    bool multiline_ = false;
    bool wordWrap_ = true;
    float wrapWidth_ = -1.0f; ///< the width the lines were last broken at
    float scrollY_ = 0.0f;    ///< how far a page of text is scrolled
    int seenCaret_ = -1;      ///< the caret the page last scrolled to
    bool readOnly_ = false;
    char passwordCharacter_ = '*';

    // Selection and cursor
    int selectionStart_ = 0;
    int selectionEnd_ = 0;
    int caretPosition_ = 0;
    bool hasSelection_ = false;

    // Text limits
    int maxLength_ = 0; // 0 = no limit
    int minLength_ = 0;

    // Visual properties
    NUIColor textColor_ = NUIColor::fromHex(0xffffffff);
    NUIColor backgroundColor_ = NUIColor::fromHex(0xff1a1d22);
    bool backgroundVisible_ = true;
    NUIColor borderColor_ = NUIColor::fromHex(0xff666666);
    NUIColor focusedBorderColor_ = NUIColor::fromHex(0xffa855f7);
    NUIColor placeholderColor_ = NUIColor::fromHex(0xff888888);
    NUIColor selectionColor_ = NUIColor::fromHex(0xffa855f7);
    NUIColor caretColor_ = NUIColor::fromHex(0xffffffff);
    bool customColors_ = false;
    bool pillShape_ = true; ///< Design Spec: a field is a pill well until a caller sets its own radius
    float borderWidth_ = 1.0f;
    float borderRadius_ = 4.0f;
    float padding_ = 8.0f;
    float textSize_ = 0.0f;

    // Scrolling
    bool scrollBarVisible_ = true;
    float scrollPosition_ = 0.0f;
    float hScrollX_ = 0.0f;  ///< single-line horizontal scroll (px): keeps the caret in view in a narrow field

    // Interaction state
    bool isHovered_ = false;
    bool isPressed_ = false;
    bool showCaret_ = true;
    std::chrono::steady_clock::time_point blinkStartTime_;
    
    // Validation state
    bool hasValidationError_ = false;
    bool hasValidationSuccess_ = false;

protected:
    // Text layout model — canonical navigation structure
    // INVARIANT: Every TextLine must have charX.size() >= 1 (at least position 0.0f)
    std::vector<TextLine> layoutLines_;
    mutable bool needsStructuralLayoutUpdate_ = true;  // text content changed
    mutable bool needsMeasurementUpdate_ = true;      // renderer/font changed
    float totalTextHeight_ = 0.0f;

    // Preferred column for vertical movement (maintains column on uneven lines)
    // Updated only during horizontal navigation, not document mutation
    int preferredColumn_ = 0;

private:
    // Callbacks
    std::function<void(const std::string&)> m_onTextChangeCallback;
    std::function<void()> m_onReturnKeyCallback;
    std::function<void(int direction)> m_onArrowKeyCallback;
    std::function<void()> m_onEscapeKeyCallback;
    std::function<void()> m_onTabKeyCallback;
    std::function<void()> m_onFocusGainedCallback;
    std::function<void()> m_onFocusLostCallback;
};

} // namespace AestraUI

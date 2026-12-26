// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// NUITextInput as a page of text: notes, lyrics. Lines break between words at the box's width, the page scrolls
// with the wheel, and it follows the caret while typing.
#include "NUITextInput.h"
#include "NUIRenderer.h"
#include "../Core/NUIWheel.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace AestraUI {

namespace {

constexpr float kLeading = 1.5f; ///< of the text size: a page is read, a field is glanced at

bool startsLetter(char c) { return (static_cast<unsigned char>(c) & 0xC0u) != 0x80u; } // not the middle of a UTF-8 one

/// Where to break text[from, to), measured by @p x (one place per byte, and one more), to fit @p width: [start, end) pairs.
std::vector<std::pair<int, int>> breakLine(const std::string& text, int from, int to, const std::vector<float>& x, float width) {
    std::vector<std::pair<int, int>> out;
    const auto at = [&](int i) { return x[static_cast<size_t>(i - from)]; };
    int start = from;
    while (static_cast<int>(x.size()) > to - from && at(to) - at(start) > width) {
        int fits = start + 1;
        while (fits < to && at(fits + 1) - at(start) <= width) ++fits;
        while (fits < to && text[static_cast<size_t>(fits)] == ' ') ++fits; // spaces hang over the edge
        if (fits >= to) break;
        int cut = fits;
        while (cut > start && text[static_cast<size_t>(cut - 1)] != ' ') --cut;
        if (cut == start) { // one word wider than the page: broken where it must be
            cut = fits;
            while (cut > start + 1 && !startsLetter(text[static_cast<size_t>(cut)])) --cut;
            while (cut < to && !startsLetter(text[static_cast<size_t>(cut)])) ++cut;
        }
        if (cut >= to) break;
        out.push_back({start, cut});
        start = cut;
    }
    out.push_back({start, to});
    return out;
}

} // namespace

void NUITextInput::wrapLines() {
    wrapWidth_ = getBounds().width;
    const float width = wordWrap_ ? std::max(1.0f, wrapWidth_ - padding_ * 2.0f) : 1.0e9f;
    std::vector<TextLine> lines;
    totalTextHeight_ = 0.0f;
    for (const auto& line : layoutLines_) {
        for (const auto& [start, end] : breakLine(text_, line.startIndex, line.endIndex, line.charX, width)) {
            TextLine part;
            part.startIndex = start;
            part.endIndex = end;
            part.height = std::max(line.height, std::round(textSize() * kLeading));
            part.y = totalTextHeight_;
            const auto first = line.charX.begin() + (start - line.startIndex);
            part.charX.assign(first, first + std::min<std::ptrdiff_t>(end - start + 1, line.charX.end() - first));
            for (float& x : part.charX) x -= *first;
            if (part.charX.empty()) part.charX.push_back(0.0f);
            totalTextHeight_ += part.height;
            lines.push_back(std::move(part));
        }
    }
    layoutLines_ = std::move(lines);
    seenCaret_ = -1; // the caret's line may have moved
}

float NUITextInput::getLineRenderY(const TextLine& line) const
{
    NUIRect bounds = getBounds();
    NUIRect textRect(bounds.x + padding_, bounds.y,
                     bounds.width - padding_ * 2, bounds.height);

    // For single-line, vertically center within textRect (same as drawText)
    if (isSingleLine())
    {
        float fontSize = textSize();
        
        // Inline calculateTextY logic since we don't have renderer access here
        // Standard fallback metrics: lineHeight = fontSize
        float lineHeight = fontSize;
        return std::round(textRect.y + (textRect.height - lineHeight) * 0.5f);
    }

    // For multiline, use the accumulated line offset
    return bounds.y + padding_ + line.y - scrollY_;
}

int NUITextInput::lastPlaceIn(const TextLine& line) const {
    const bool wrapped = line.endIndex < static_cast<int>(text_.size()) && text_[static_cast<size_t>(line.endIndex)] != '\n';
    return wrapped && multiline_ ? std::max(line.startIndex, line.endIndex - 1) : line.endIndex;
}

void NUITextInput::keepCaretInView() {
    const float page = std::max(1.0f, getBounds().height - padding_ * 2.0f);
    if (caretPosition_ != seenCaret_ && !layoutLines_.empty()) {
        if (isFocused()) {
            const auto& line = layoutLines_[static_cast<size_t>(findLineForCaret(caretPosition_))];
            scrollY_ = std::clamp(scrollY_, line.y + line.height - page, std::max(line.y, line.y + line.height - page));
        }
        seenCaret_ = caretPosition_;
    }
    scrollY_ = std::clamp(scrollY_, 0.0f, std::max(0.0f, totalTextHeight_ - page));
}

bool NUITextInput::scrollPage(float wheel) {
    const float most = std::max(0.0f, totalTextHeight_ - std::max(1.0f, getBounds().height - padding_ * 2.0f));
    if (most <= 0.0f) return false; // all of it shows: the wheel belongs to what is underneath
    scrollY_ = std::clamp(scrollY_ - wheel * kWheelNotchPx, 0.0f, most);
    setDirty(true);
    return true;
}

void NUITextInput::drawPagePlaceholder(NUIRenderer& renderer) {
    const NUIRect b = getBounds();
    std::vector<float> x{0.0f};
    for (char c : placeholderText_) x.push_back(x.back() + renderer.measureText(std::string(1, c), textSize()).width);
    float y = b.y + padding_;
    for (const auto& [start, end] : breakLine(placeholderText_, 0, static_cast<int>(placeholderText_.size()), x, std::max(1.0f, b.width - padding_ * 2.0f))) {
        renderer.drawText(placeholderText_.substr(static_cast<size_t>(start), static_cast<size_t>(end - start)),
                          NUIPoint(std::round(b.x + padding_), std::round(y)), textSize(), placeholderColor_);
        y += std::round(textSize() * kLeading);
    }
}

} // namespace AestraUI

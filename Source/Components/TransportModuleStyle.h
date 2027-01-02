// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
/**
 * @file TransportModuleStyle.h
 * @brief One visual grammar for every module in the transport row.
 *
 * The transport reads as a row of labelled modules, like the front panel of a
 * piece of hardware: a small caps label names each module, its content sits on
 * one shared line below, and hairline dividers set the modules apart. Position,
 * tempo, record, panels, keys and output all use these numbers, so a module
 * never drifts a pixel from its neighbours.
 */

#pragma once

#include "../AestraUI/Core/NUISkin.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Graphics/NUIDepth.h"
#include "../AestraUI/Graphics/NUIRenderer.h"

#include <cmath>

namespace Aestra::TransportModule {

// Vertical rhythm inside the 56 px transport row: label, then content.
constexpr float kLabelFontSize = 9.0f;
constexpr float kLabelTop = 8.0f;
constexpr float kLabelHeight = 12.0f;
constexpr float kContentTop = 22.0f;
constexpr float kContentHeight = 28.0f;

// Horizontal rhythm: every module pads its content by the same amount.
constexpr float kPadX = 14.0f;
constexpr float kDividerInset = 10.0f;

// Every value in the row stands on one baseline: the baseline of the position reading (the largest, 21 px),
// centred in the module's content rect. Centring each size on its own line box put 18 px tempo and 13 px metre
// 1 px above the position's baseline.
constexpr float kReadingSize = 21.0f;

/** @brief The shared value baseline for a module whose content rect is @p content. */
inline float readingBaseline(const AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& content) {
    // Whole pixel, as drawText() lands the position reading's own baseline (it rounds top + ascent once).
    return std::round(renderer.calculateTextY(content, kReadingSize) + renderer.getFontMetrics(kReadingSize).ascent);
}

/** @brief drawText() top for a value of @p fontSize standing on the shared baseline. */
inline float readingTop(const AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& content, float fontSize) {
    // Unrounded: drawText() adds the ascent back and rounds once, landing exactly on the baseline.
    return readingBaseline(renderer, content) - renderer.getFontMetrics(fontSize).ascent;
}

/** @brief The top for a small value: centred in its own well in the new look, on the shared baseline otherwise. */
inline float smallTop(const AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& content, float fontSize) {
    return AestraUI::Skin::dark() ? std::round(renderer.calculateOpticalTextY(content.y + content.height * 0.5f + 0.5f, fontSize))
                                  : readingTop(renderer, content, fontSize);
}

/** @brief Draw a module's caps label at the module's content x. */
inline void drawLabel(AestraUI::NUIRenderer& renderer, const char* text, float x, float barTop) {
    auto& theme = AestraUI::NUIThemeManager::getInstance();
    const AestraUI::NUIRect labelRect(x, barTop + kLabelTop, 240.0f, kLabelHeight);
    const float size = AestraUI::Skin::on() ? 11.5f : kLabelFontSize; // small letters are smaller than capitals
    renderer.drawText(AestraUI::Skin::label(text), {x, renderer.calculateTextY(labelRect, size) - (AestraUI::Skin::on() ? 1.0f : 0.0f)}, size,
                      AestraUI::Skin::dark() ? AestraUI::NUIColor::fromHex(0xa4a19f) : theme.getColor("textMuted"));
}

/** @brief Hairline between two modules, inset from the row's top and bottom. */
inline void drawDivider(AestraUI::NUIRenderer& renderer, float x, float barTop, float barHeight) {
    if (AestraUI::Skin::dark()) return; // the wells set the modules apart
    auto& theme = AestraUI::NUIThemeManager::getInstance();
    const float px = std::round(x) + 0.5f;
    renderer.drawLine({px, barTop + kDividerInset}, {px, barTop + barHeight - kDividerInset}, 1.0f,
                      theme.getColor("divider"));
}

/** @brief The shared content line of a module that starts at x. */
inline AestraUI::NUIRect contentRect(float x, float width, float barTop) {
    return AestraUI::NUIRect(x, barTop + kContentTop, width, kContentHeight);
}

/// The well a reading sits in (new look only).
inline void drawReadingWell(AestraUI::NUIRenderer& renderer, float x, float width, float barTop) {
    if (AestraUI::Skin::dark()) AestraUI::Depth::bed(renderer, {x, barTop + 24.0f, width, 25.0f}, 6.0f, AestraUI::Depth::Cut::Shallow);
}

} // namespace Aestra::TransportModule

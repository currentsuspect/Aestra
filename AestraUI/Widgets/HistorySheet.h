// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// One world for the history surfaces (owner, 13 Dec 2026; canvas 9DiuPEuniZKskvFKSMqJQJ): the close prompt, the
// recovery card and the Versions panel draw the same sheet, the same action row and the same history line.
//
//   saved version  = a filled dot          autosave      = a small filled dot
//   unsaved steps  = dashed warning line   you are here  = a filled accent dot
//
// Rules: every mark is filled (no rings); dashes run 6 on / 6 off counted back from the line's end, so whatever ends
// the line (now, a crash) sits centred in a gap; copy wraps inside its box (no bleed); every sheet has a close
// cross at the top right, like every panel; buttons have no outlines.

#include "../Core/NUISkin.h"
#include "../Core/NUIThemeSystem.h"
#include "../Graphics/NUIDepth.h"
#include "../Graphics/NUIRenderer.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace AestraUI::HistorySheet {

/// The dash rhythm. Exposed so tests can check the end mark lands in a gap.
inline constexpr float kDash = 6.0f;
inline constexpr float kGap = 6.0f;

/// A UTF-8 continuation byte (10xxxxxx): never the first byte of a character, so never a place to cut.
inline bool isContinuationByte(char c) { return (static_cast<unsigned char>(c) & 0xC0) == 0x80; }

/// Drops one whole character from the end of @p text. Byte-at-a-time truncation splits a multi-byte sequence,
/// and a renderer stops decoding at the split, so the shrunken label measures short and loses its ellipsis.
/// Trailing continuation bytes go first, then the lead byte they belonged to (or the ASCII character).
inline void dropLastCharacter(std::string& text) {
    while (!text.empty() && isContinuationByte(text.back())) text.pop_back();
    if (!text.empty()) text.pop_back();
}

/// Dashes from @p start to @p end (same y), counted back from @p end: the end sits half a gap past the last dash.
inline void dash(NUIRenderer& r, NUIPoint start, NUIPoint end, const NUIColor& color, float thickness = 2.0f) {
    const float len = end.x - start.x;
    for (float e = len - kGap * 0.5f; e > 0.0f; e -= kDash + kGap) {
        const float b = std::max(0.0f, e - kDash);
        r.drawLine({start.x + b, start.y}, {start.x + e, start.y}, thickness, color);
    }
}

/// Splits one paragraph (@p text, no line breaks) into lines no wider than @p width at @p size.
inline std::vector<std::string> wrapParagraph(NUIRenderer& r, const std::string& text, float width, float size) {
    std::vector<std::string> lines;
    if (text.empty()) return lines;
    std::string line;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t end = text.find(' ', pos);
        if (end == std::string::npos) end = text.size();
        std::string word = text.substr(pos, end - pos);
        const std::string tryLine = line.empty() ? word : line + " " + word;
        if (!line.empty() && r.measureText(tryLine, size).width > width) {
            lines.push_back(line);
            line = word;
        } else {
            line = tryLine;
        }
        // A single word wider than the box (a long name): cut it at the box, never past it — and never
        // inside a character. The renderer stops decoding at a cut character, so a prefix ending
        // mid-sequence measures short, gets accepted, and the rest draws past the box.
        while (!line.empty() && r.measureText(line, size).width > width && line.size() > 1) {
            size_t cut = line.size() - 1;
            while (cut > 1 && r.measureText(line.substr(0, cut), size).width > width) --cut;
            while (cut > 1 && isContinuationByte(line[cut])) --cut; // back off to a character boundary
            if (cut <= 1) {                                        // one character wider than the box: take it whole
                cut = 1;
                while (cut < line.size() && isContinuationByte(line[cut])) ++cut;
            }
            lines.push_back(line.substr(0, cut));
            line = line.substr(cut);
        }
        pos = end + 1;
    }
    if (!line.empty()) lines.push_back(line);
    return lines;
}

/// Splits @p text into lines no wider than @p width at @p size, measured by the renderer (no bleed). Explicit
/// line breaks are honoured and a blank paragraph keeps its empty line: the plugin approval prompt puts the
/// name, the path and the trust warning in separate paragraphs, and wrapping them as one run of words ran the
/// warning into the path.
inline std::vector<std::string> wrap(NUIRenderer& r, const std::string& text, float width, float size) {
    std::vector<std::string> lines;
    size_t start = 0;
    while (true) {
        const size_t nl = text.find('\n', start);
        const std::string paragraph = text.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
        if (paragraph.empty()) {
            lines.emplace_back();
        } else {
            for (auto& l : wrapParagraph(r, paragraph, width, size)) lines.push_back(std::move(l));
        }
        if (nl == std::string::npos) break;
        start = nl + 1;
    }
    return lines;
}

inline float lineHeight(float size) { return std::round(size * 1.45f); }

/// The sheet: the dimmed app behind, a flat surface with a floating shadow. Sharp corners in Classic, round in the new look.
inline void drawSheet(NUIRenderer& r, const NUIRect& window, const NUIRect& sheet) {
    const auto& t = NUIThemeManager::getInstance().getCurrentTheme();
    r.fillRect(window, t.overlay);
    if (Skin::dark()) return Depth::floatingCard(r, sheet, 11.0f, t.backgroundSecondary, 2.0f);
    r.drawShadow(sheet, 0.0f, 16.0f, 32.0f, NUIColor::black().withAlpha(0.3f));
    r.fillRect(sheet, t.backgroundSecondary);
}

/// The close cross at the top right of a sheet (32x32 slot, 8 px in from the corner).
inline NUIRect closeRect(const NUIRect& sheet) { return {sheet.right() - 40.0f, sheet.y + 8.0f, 32.0f, 32.0f}; }

inline void drawClose(NUIRenderer& r, const NUIRect& slot, bool hovered) {
    const auto& t = NUIThemeManager::getInstance().getCurrentTheme();
    if (hovered) r.fillRoundedRect(slot, 5.0f, t.hover);
    const float cx = std::round(slot.x + slot.width * 0.5f), cy = std::round(slot.y + slot.height * 0.5f), a = 5.0f;
    const NUIColor ink = hovered ? t.textPrimary : t.textMuted;
    r.drawLine({cx - a, cy - a}, {cx + a, cy + a}, 1.5f, ink);
    r.drawLine({cx + a, cy - a}, {cx - a, cy + a}, 1.5f, ink);
}

enum class ButtonKind { Primary, Secondary, Quiet, Danger };

/// Estimated width of a button for its label (layout runs before a renderer is at hand).
inline float buttonWidth(const std::string& label, ButtonKind kind) {
    const float text = static_cast<float>(label.size()) * 6.6f;
    return std::round(text + (kind == ButtonKind::Quiet || kind == ButtonKind::Danger ? 24.0f : 36.0f));
}

/// A sheet button: filled, never outlined. Quiet and Danger are text only until hovered.
inline void drawButton(NUIRenderer& r, const NUIRect& rect, const std::string& label, ButtonKind kind, bool hovered,
                       bool pressed, bool focused = false) {
    const auto& t = NUIThemeManager::getInstance().getCurrentTheme();
    NUIColor fill = NUIColor(0.0f, 0.0f, 0.0f, 0.0f);
    NUIColor ink = t.textPrimary;
    switch (kind) {
        case ButtonKind::Primary:
            fill = pressed ? t.primaryPressed : hovered ? t.primaryHover : t.primary;
            ink = t.textOnPrimary;
            break;
        case ButtonKind::Secondary:
            fill = pressed ? t.surfaceRaised : hovered ? t.surfaceRaised : t.surfaceTertiary;
            break;
        case ButtonKind::Quiet:
            fill = pressed ? t.pressed : hovered ? t.hover : fill;
            ink = hovered ? t.textPrimary : t.textSecondary;
            break;
        case ButtonKind::Danger:
            fill = pressed ? t.pressed : hovered ? t.hover : fill;
            ink = t.error;
            break;
    }
    const bool keyed = Skin::dark() && (kind == ButtonKind::Primary || kind == ButtonKind::Secondary);
    const float radius = Skin::dark() ? Depth::Radius::button(rect.height) : 5.0f;
    if (keyed && pressed) Depth::bed(r, rect, radius);
    else if (keyed && kind == ButtonKind::Primary) Depth::lightKey(r, rect, radius, hovered);
    else if (keyed) Depth::key(r, rect, radius, hovered);
    else if (fill.a > 0.0f) r.fillRoundedRect(rect, radius, fill);
    if (keyed && pressed) ink = t.textPrimary;
    // Keyboard focus only (Left/Right moved it): a 2 px ring 2 px outside, never a resting outline.
    if (focused) {
        const NUIRect ring{rect.x - 2.0f, rect.y - 2.0f, rect.width + 4.0f, rect.height + 4.0f};
        r.strokeRoundedRect(ring, radius + 2.0f, 2.0f, t.focusRing);
    }
    r.drawTextCentered(label, rect, 12.0f, ink);
}

/// One answer on a sheet's action row.
struct Answer {
    std::string label;
    ButtonKind kind{ButtonKind::Secondary};
};

/// Lays out a sheet's answers, given most important first (primary, then secondaries, then the quiet one). In a row:
/// the quiet answer alone on the left, the others right-aligned with the first rightmost. When the row would not fit
/// the sheet (a narrow window), they stack full width, most important on top, so no button hides another.
/// Returns the rects in the order given; @p outHeight is the height the answers take.
inline std::vector<NUIRect> layoutAnswers(const NUIRect& sheet, float bottomY, const std::vector<Answer>& answers,
                                          float& outHeight, float padX = 24.0f) {
    constexpr float kH = 36.0f, kGap = 8.0f;
    std::vector<NUIRect> rects(answers.size());
    const float room = sheet.width - padX * 2.0f;
    float need = 0.0f;
    for (const auto& a : answers) need += buttonWidth(a.label, a.kind) + kGap;
    const bool hasQuiet = !answers.empty() && (answers.back().kind == ButtonKind::Quiet || answers.back().kind == ButtonKind::Danger);
    need += hasQuiet ? 16.0f : 0.0f;
    if (need <= room) {
        outHeight = kH;
        float right = sheet.right() - padX;
        for (size_t i = 0; i < answers.size(); ++i) {
            const float w = buttonWidth(answers[i].label, answers[i].kind);
            if (hasQuiet && i + 1 == answers.size()) { rects[i] = {sheet.x + padX - 12.0f, bottomY - kH, w, kH}; break; }
            rects[i] = {right - w, bottomY - kH, w, kH};
            right -= w + kGap;
        }
        return rects;
    }
    outHeight = static_cast<float>(answers.size()) * (kH + kGap) - kGap;
    float y = bottomY - outHeight;
    for (size_t i = 0; i < answers.size(); ++i) {
        rects[i] = {sheet.x + padX, y, room, kH};
        y += kH + kGap;
    }
    return rects;
}

/// The height layoutAnswers will take, before the sheet is placed (it depends only on the width).
inline float answersHeight(float sheetWidth, const std::vector<Answer>& answers, float padX = 24.0f) {
    float h = 0.0f;
    layoutAnswers({0.0f, 0.0f, sheetWidth, 0.0f}, 0.0f, answers, h, padX);
    return h;
}

/// One point on a history line, at @p at (0 = start, 1 = end).
struct Point {
    float at{0.0f};
    std::string label;      ///< under the point; empty for none
    bool selected{false};   ///< drawn as "you are here"
};

/// A history line as a sheet shows it: started at the left, unsaved steps as dashes with a tick each, ending in a
/// mark at the right (now = the accent dot; closed = a cross).
struct Line {
    std::string startLabel;          ///< "Started 20:44"
    std::string endLabel;            ///< "Now", "Closed 20:49"
    bool endIsCrash{false};
    std::vector<float> ticks;        ///< step positions, 0..1
    std::vector<Point> points;       ///< autosaves (recovery): clickable dots
};

inline constexpr float kLineBandH = 62.0f;  ///< the bed the line sits on: line, labels, padding

/// x of position @p at on the line inside @p band.
inline float lineX(const NUIRect& band, float at) {
    const float x0 = band.x + 22.0f, x1 = band.right() - 22.0f;
    return std::round(x0 + (x1 - x0) * std::clamp(at, 0.0f, 1.0f));
}
inline float lineY(const NUIRect& band) { return std::round(band.y + 24.0f); }

inline void drawLine(NUIRenderer& r, const NUIRect& band, const Line& line) {
    const auto& t = NUIThemeManager::getInstance().getCurrentTheme();
    if (Skin::dark()) Depth::bed(r, band, 7.0f);
    else r.fillRect(band, t.timelineBed);
    const float y = lineY(band), x0 = lineX(band, 0.0f), x1 = lineX(band, 1.0f);
    dash(r, {x0 + 6.0f, y}, {x1, y}, t.warning.withAlpha(0.85f));
    for (float tk : line.ticks) r.fillRect({lineX(band, tk) - 1.0f, y - 5.0f, 2.0f, 10.0f}, t.warning);
    r.fillCircle({x0, y}, 6.0f, t.textSecondary);
    for (const auto& p : line.points) r.fillCircle({lineX(band, p.at), y}, p.selected ? 8.0f : 5.0f, p.selected ? t.primary : t.textSecondary);
    if (line.endIsCrash) {  // the cross sits on the line's centre, in the gap the dashes leave (dash() counts back from x1)
        const float a = 4.5f;
        r.drawLine({x1 - a, y - a}, {x1 + a, y + a}, 1.6f, t.textMuted);
        r.drawLine({x1 + a, y - a}, {x1 - a, y + a}, 1.6f, t.textMuted);
    } else {
        r.fillCircle({x1, y}, 7.0f, t.primary);
    }

    // Labels under the line never touch (no bleed): the ends first, then the chosen point, then the others; one that
    // would overlap a label already placed is left out (its dot stays).
    const float labelY = y + 14.0f;
    std::vector<std::pair<float, float>> taken;
    const auto place = [&](const std::string& text, float left, const NUIColor& color) {
        if (text.empty()) return;
        const float w = r.measureText(text, 10.0f).width;
        // A label wider than the band cannot be placed without running off it, and clamping it would hand
        // std::clamp an upper bound below its lower bound. Leave it out; the marker for it is already drawn.
        if (w > band.width - 12.0f) return;
        left = std::clamp(left, band.x + 6.0f, band.right() - 6.0f - w);
        for (const auto& [a, b] : taken)
            if (left < b + 8.0f && left + w + 8.0f > a) return;
        taken.push_back({left, left + w});
        r.drawText(text, {std::round(left), labelY}, 10.0f, color);
    };
    place(line.startLabel, x0 - 6.0f, t.textMuted);
    if (!line.endLabel.empty()) place(line.endLabel, x1 + 6.0f - r.measureText(line.endLabel, 10.0f).width, line.endIsCrash ? t.textMuted : t.accentText);
    for (int pass = 0; pass < 2; ++pass)
        for (auto it = line.points.rbegin(); it != line.points.rend(); ++it)
            if (it->selected == (pass == 0))
                place(it->label, lineX(band, it->at) - r.measureText(it->label, 10.0f).width * 0.5f, it->selected ? t.accentText : t.textMuted);
}

/// Hit slot of point @p i (32 px square around the dot), for clickable autosaves.
inline NUIRect pointRect(const NUIRect& band, const Point& p) {
    return {lineX(band, p.at) - 16.0f, lineY(band) - 16.0f, 32.0f, 32.0f};
}

}  // namespace AestraUI::HistorySheet

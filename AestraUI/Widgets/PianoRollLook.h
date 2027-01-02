// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// The piano roll in the v0.8.1 look (FD-48, board 6): flat and opaque like the timeline's clips, so the notes, the keys and
// the grid stop reading as noise. The decisions live here as small pure functions so they can be pinned by a test:
//
//   notes   one flat colour, the unit's; lighter when selected, hovered or sounding. No alpha, no shadow, no gradient.
//   keys    ivory naturals and near-black accidentals, every C named
//   rows    in-scale rows lifted and out-of-scale rows recessed (a chromatic roll recesses the accidentals instead);
//           a stronger line on every C
//
// Colours come from the unit (Arsenal colour); the rest are fixed here because they describe a physical keyboard.

#include "../Common/MusicHelpers.h"
#include "../Core/NUICanvasBed.h"
#include "../Core/NUIOklch.h"
#include "../Core/NUIThemeSystem.h"
#include "../Core/NUITypes.h"
#include "TrackColorPalette.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace AestraUI {
namespace PianoRollLook {

// ---- Keys ----
inline NUIColor ivoryKey() { return NUIColor::fromHex(0xd9d3c9); } // FD-63 board A + C
inline NUIColor ivoryKeyHover() { return NUIColor::fromHex(0xe8e3da); }
inline NUIColor blackKey() { return NUIColor::fromHex(0x1c1a17); }
inline NUIColor blackKeyHover() { return NUIColor::fromHex(0x2e2a26); }
inline NUIColor keyEdge() { return NUIColor(0.0f, 0.0f, 0.0f, 0.35f); }
/// The label on an ivory key: dark, so every C reads.
inline NUIColor ivoryKeyLabel() { return NUIColor::fromHex(0x0c0b0a); }
/// A scale degree's ink (board A + C): the root in burnt amber on any key, the rest grey on a natural, light on an
/// accidental so it reads on the dark key.
inline NUIColor degreeInk(bool root, bool accidental) {
    if (root) return NUIColor::fromHex(0xb45309);
    return accidental ? NUIColor::fromHex(0xaca397) : NUIColor::fromHex(0x57514a);
}

// ---- Rows ----
enum class RowShade {
    Plain,       ///< nothing added: the bed shows through
    Lifted,      ///< a row of the scale, lifted off the bed
    Recessed,    ///< a row outside the scale, or an accidental on a chromatic roll
};

inline bool isAccidental(int pitch) {
    switch (((pitch % 12) + 12) % 12) {
    case 1: case 3: case 6: case 8: case 10: return true;
    default: return false;
    }
}

/// How a row of the grid is shaded. With a scale set, membership decides (in-scale lifted, out-of-scale recessed);
/// chromatic means no scale, so the accidentals recess the way a keyboard's black keys do.
inline RowShade rowShade(int pitch, int rootKey, ScaleType scale) {
    if (scale == ScaleType::Chromatic) return isAccidental(pitch) ? RowShade::Recessed : RowShade::Plain;
    return MusicTheory::isNoteInScale(pitch, rootKey, scale) ? RowShade::Lifted : RowShade::Recessed;
}

inline NUIColor rowShadeFill(RowShade shade) {
    switch (shade) {
    case RowShade::Lifted: return NUIColor(1.0f, 1.0f, 1.0f, 0.032f);
    case RowShade::Recessed: return NUIColor(0.0f, 0.0f, 0.0f, 0.24f);
    case RowShade::Plain: break;
    }
    return NUIColor(0.0f, 0.0f, 0.0f, 0.0f);
}

/// The scale degree a key plays (FD-63): "1", "2", "b3"… for a key in the scale, empty off it or with no scale set.
/// Degrees are named against the major scale, so D minor reads 1 2 b3 4 5 b6 b7. The tritone is b5 in the scales built
/// on it (Locrian, Blues) and ♯4 elsewhere (Lydian).
inline std::string scaleDegreeLabel(int pitch, int rootKey, ScaleType scale) {
    if (scale == ScaleType::Chromatic || !MusicTheory::isNoteInScale(pitch, rootKey, scale)) return {};
    static const char* const kNames[12] = {"1",  "b2", "2", "b3", "3", "4", "",
                                           "5",  "b6", "6", "b7", "7"};
    const int interval = (((pitch - rootKey) % 12) + 12) % 12;
    if (interval == 6)
        return (scale == ScaleType::Locrian || scale == ScaleType::Blues) ? "b5" : "#4";
    return kNames[interval];
}

inline bool lightTheme() { return NUIThemeManager::getInstance().getCurrentTheme().mode == 1; }

/// The unit's colour as the roll paints it. On a light theme that is the clip's rich mid-tone, so a note and its clip
/// match and both read: the raw colour stood only 1.9:1 off the paper (owner, 22 Dec 2026: "very washed out").
inline NUIColor noteBody(const NUIColor& unit) { return lightTheme() ? lightClipBody(unit) : unit.withAlpha(1.0f); }

/// The keyboard (FD-63 D, "In the bed"): naturals and accidentals far enough apart to read as a keyboard at a glance.
inline NUIColor naturalKey() {
    const auto& t = NUIThemeManager::getInstance().getCurrentTheme();
    if (Skin::dark()) return NUIColor::fromHex(0xa8a5a2);
    return lightTheme() ? t.backgroundSecondary : NUIColor::lerp(t.surfaceRaised, t.textPrimary, 0.15f).withAlpha(1.0f);
}
inline NUIColor accidentalKey() {
    const auto& t = NUIThemeManager::getInstance().getCurrentTheme();
    return lightTheme() ? NUIColor::lerp(t.backgroundPrimary, t.textPrimary, 0.80f).withAlpha(1.0f) : t.backgroundPrimary;
}

/// A row the harmony suggests (owner, 27 Dec 2026: "I don't like the brown at all"): the theme's row, moved a little in
/// lightness, with a breath of the brand's violet in it. Quiet enough that the notes stay the brightest thing here.
inline NUIColor hintRow(const NUIColor& step, bool root) {
    constexpr float kVioletHue = 5.10f; // radians, 292 degrees
    const float l = toOklch(step).l, strength = root ? 1.7f : 1.0f;
    if (lightTheme()) return fromOklch({l - (root ? 0.065f : 0.030f), 0.022f * strength, kVioletHue});
    return fromOklch({l + (root ? 0.085f : 0.045f), 0.036f * strength, kVioletHue});
}
/// Another sound's note: grey with a trace of its own hue, close to the bed, so it reads as somewhere else.
inline NUIColor ghostFill(const NUIColor& unit, bool otherPattern) {
    if (Skin::dark()) return NUIColor::fromHex(otherPattern ? 0x565453 : 0x6b6967);
    auto c = toOklch(unit);
    // A violet sound would melt into the violet rows, so it keeps more lightness between itself and them.
    const float nearRows = std::max(0.0f, std::cos(c.h - 5.10f));
    c.c *= 0.38f;
    c.l = lightTheme() ? (otherPattern ? 0.85f : 0.79f) - 0.05f * nearRows : (otherPattern ? 0.40f : 0.46f) + 0.06f * nearRows;
    return fromOklch(c);
}

/// A row's fill (FD-63, board A + C): the root's row violet, the scale's rows a step off the rest. With no scale set, the
/// naturals take the scale's step, like a keyboard's white keys. Mixed from theme tokens, so the look follows every
/// theme. On light the step is up to the card's paper with the rest shaded, on dark it is up from the bed.
inline NUIColor rowFill(int pitch, int rootKey, ScaleType scale) {
    const auto& t = NUIThemeManager::getInstance().getCurrentTheme();
    const NUIColor bed = canvasBed(); // the timeline's canvas, so the two editors sit in the same light
    const bool light = lightTheme();
    const NUIColor step = light ? t.backgroundSecondary : NUIColor::lerp(bed, t.textPrimary, 0.085f).withAlpha(1.0f);
    const NUIColor rest = light ? t.surfaceTertiary : bed; // the theme's own deeper paper: ink mixed into it went grey
    const int pc = ((pitch % 12) + 12) % 12;
    if (Skin::dark()) { // judged on the owner's TV, 29 Dec 2026: greys only, the notes are the only colour on the grid
        const NUIColor plain = NUIColor::fromHex(0x151514), hint = NUIColor::fromHex(0x2d2c2b), home = NUIColor::fromHex(0x454443);
        if (scale == ScaleType::Chromatic) return isAccidental(pitch) ? bed : plain;
        const int degree = (((pitch - rootKey) % 12) + 12) % 12;
        if (degree == 0) return home;
        if (!MusicTheory::isNoteInScale(pitch, rootKey, scale)) return NUIColor::fromHex(0x0b0b0a);
        return degree == 3 || degree == 4 || degree == 7 ? hint : plain;
    }
    if (scale == ScaleType::Chromatic) return isAccidental(pitch) ? rest : step;
    if (pc == ((rootKey % 12) + 12) % 12) {
        return hintRow(step, true);
    }
    return MusicTheory::isNoteInScale(pitch, rootKey, scale) ? step : rest;
}

/// The line under a row: brighter under every C so the octaves can be counted (from tokens, as rowFill).
inline NUIColor rowLine(int pitch) {
    const auto& t = NUIThemeManager::getInstance().getCurrentTheme();
    return NUIColor::lerp(canvasBed(), t.textPrimary, pitch % 12 == 0 ? 0.17f : 0.07f).withAlpha(1.0f);
}

/// The line under a row: every C is stronger than the rest, so the octaves can be counted at a glance.
inline float rowLineAlpha(int pitch) { return pitch % 12 == 0 ? 0.13f : 0.035f; }

// ---- Notes ----
struct NoteState {
    bool selected = false;
    bool hovered = false;
    bool sounding = false;
};

/// The note's one flat colour: the unit's, lifted by state. Always fully opaque.
inline NUIColor noteFill(const NUIColor& unit, const NoteState& state) {
    NUIColor c = unit;
    c.a = 1.0f;
    if (lightTheme()) { // on paper, standing out means going deeper
        const float deeper = state.sounding ? 0.45f : state.selected ? 0.28f : state.hovered ? 0.12f : 0.0f;
        return NUIColor(c.r * (1.0f - deeper), c.g * (1.0f - deeper), c.b * (1.0f - deeper), 1.0f);
    }
    if (state.sounding) return c.lightened(0.34f);
    if (state.selected) return c.lightened(0.20f);
    if (state.hovered) return c.lightened(0.09f);
    return c;
}

// ---- Note expression (FD-63, board "A + C") ----
// FD-63 supersedes FD-48's "no shading by velocity": a note is the unit's colour mixed toward black by its velocity,
// still opaque, so a soft note reads quieter at a glance. A note that may not play (chance < 100%) is striped, and a
// ratchet is drawn as ticks where its hits split the note.

/// The unit's colour at a velocity: 45% of it at velocity 0, all of it at full velocity. Always opaque.
/// A quiet note recedes: toward black on dark, toward the paper on light, where darker would mean louder.
inline NUIColor velocityFill(const NUIColor& unit, float velocity) {
    const float under = 1.0f - std::clamp(velocity, 0.0f, 1.0f);
    const float k = 1.0f - 0.55f * under * under; // an ordinary note (0.8) keeps 98% of its colour, a soft one drops away
    if (lightTheme()) return NUIColor::lerp(canvasBed(), noteBody(unit), k).withAlpha(1.0f);
    return NUIColor(unit.r * k, unit.g * k, unit.b * k, 1.0f);
}

/// The dark stripe of a chance note: the fill at 45%, as dark as the softest note can be.
inline NUIColor chanceStripe(const NUIColor& fill) { return NUIColor(fill.r * 0.45f, fill.g * 0.45f, fill.b * 0.45f, 1.0f); }

struct Segment {
    NUIPoint a;
    NUIPoint b;
};

/// The dark stripes of a chance note: lines running up to the right (x + y = c), one every @p period px along x, each
/// already cut to the note so it can be drawn with plain lines (the renderer has one clip rect, which the grid holds).
inline std::vector<Segment> chanceStripes(const NUIRect& r, float period = 7.0f) {
    std::vector<Segment> out;
    if (r.width <= 0.0f || r.height <= 0.0f || period <= 0.0f) return out;
    const float x0 = r.x, x1 = r.right(), y0 = r.y, y1 = r.bottom();
    // Stripes are anchored to whole multiples of the period so they don't crawl when the note scrolls by a pixel.
    for (float c = std::floor((x0 + y0) / period) * period; c <= x1 + y1; c += period) {
        const float xa = std::max(x0, c - y1);
        const float xb = std::min(x1, c - y0);
        if (xb - xa < 0.5f) continue;
        out.push_back({NUIPoint(xa, c - xa), NUIPoint(xb, c - xb)});
    }
    return out;
}

/// Where a ratchet's hits split the note: x of each boundary between hits (none for a single hit).
inline std::vector<float> ratchetTicks(const NUIRect& r, int ratchet) {
    std::vector<float> xs;
    const int hits = std::clamp(ratchet, 1, 4);
    for (int k = 1; k < hits; ++k) xs.push_back(r.x + r.width * static_cast<float>(k) / static_cast<float>(hits));
    return xs;
}

/// The note's tag: its chance and ratchet when they are not the default ("60%", "×3", "60% ×3"), else empty.
inline std::string expressionTag(float chance, int ratchet) {
    std::string tag;
    if (chance < 0.995f) tag = std::to_string(static_cast<int>(std::lround(std::clamp(chance, 0.0f, 1.0f) * 100.0f))) + "%";
    if (ratchet > 1) {
        if (!tag.empty()) tag += " ";
        tag += "\xC3\x97" + std::to_string(std::clamp(ratchet, 1, 4)); // ×
    }
    return tag;
}

/// Black or white text on a note, whichever reads against its fill.
inline NUIColor noteLabelColor(const NUIColor& fill) {
    // By contrast, not brightness: against 0.18 relative luminance the two inks are level; above it the dark one wins.
    return clipRelativeLuminance(fill) > 0.18f ? NUIColor(0.06f, 0.06f, 0.08f, 0.92f) : NUIColor(1.0f, 1.0f, 1.0f, 0.92f);
}

/// The status line's shortcuts, most useful first: as many as fit in `room`, none if not even the first does.
template <typename Measure>
std::string hintsThatFit(float room, const Measure& width) {
    std::string shown;
    for (const char* hint : {"Drag places and moves", "Ctrl+Drag selects", "Right-drag on the ruler loops", "Ctrl+D duplicates"}) {
        const std::string longer = shown.empty() ? std::string(hint) : shown + " \xC2\xB7 " + hint;
        if (width(longer) > room) break;
        shown = longer;
    }
    return shown;
}

} // namespace PianoRollLook
} // namespace AestraUI

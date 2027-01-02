// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// The Arsenal's colour decisions in one headless place (Ink theme, variant B, 21 Nov 2026). UnitRow.cpp is pinned at
// its size baseline, so what a row, a pad and a scene tile are painted with lives here: theme + state in, opaque
// colours out. Nothing here draws, so UnitRowLookTest checks every label and part against the contrast floors for
// every theme.
//
// The rule: violet (the theme's primary) means "selected" and "the playhead", nothing else. A selected row is a solid
// lit primary with textOnPrimary on top of it. Pads are neutral: white when active, the playhead fills one with the
// primary. The unit's own colour stays in its strip and its route dot, and the unit palette avoids the violet hues.

#include "NUIThemeSystem.h"

#include <algorithm>
#include <cmath>

namespace AestraUI::UnitRowLook {

namespace detail {
inline float lin(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }
inline float lum(const NUIColor& c) { return 0.2126f * lin(c.r) + 0.7152f * lin(c.g) + 0.0722f * lin(c.b); }
inline float ratio(const NUIColor& a, const NUIColor& b) {
    const float x = lum(a), y = lum(b);
    return (std::max(x, y) + 0.05f) / (std::min(x, y) + 0.05f);
}
/// @p c brighter or darker, the same hue and as strong, so that it reads at exactly @p want : 1 on @p on.
inline NUIColor atRatio(NUIColor c, const NUIColor& on, float want, bool brighter = false) {
    const float base = lum(on);
    const float goal = base > 0.4f && !brighter ? (base + 0.05f) / want - 0.05f : (base + 0.05f) * want - 0.05f;
    const auto enc = [](float v) { return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f; };
    for (int i = 0; i < 12 && std::fabs(lum(c) - goal) > 0.001f; ++i) { // a channel that is full stops; the others carry on
        const float k = goal / std::max(lum(c), 0.001f);
        c = NUIColor(enc(std::min(1.0f, lin(c.r) * k)), enc(std::min(1.0f, lin(c.g) * k)), enc(std::min(1.0f, lin(c.b) * k)), 1.0f);
    }
    return c;
}
/// An M or S key that is on. The board's colour stays where it already works; on a light card it is a deep tone made
/// for text, which reads as mud under a letter, so there it becomes the brightest one that still stands 3:1 off the card.
inline NUIColor keyOn(const NUIColor& c, const NUIColor& card) {
    return lum(card) > 0.4f || ratio(c, card) < 3.0f ? atRatio(c, card, 3.05f) : c;
}
/// The same on a lit card, where an off key is a chip at the far end of the range: the key must stand off both. The board's
/// colour stays where it does at 2:1; else it goes halfway between the two, the furthest it can get from both.
inline NUIColor keyOnLit(const NUIColor& c, const NUIColor& card, const NUIColor& off) {
    if (ratio(c, card) >= 2.0f && ratio(c, off) >= 2.0f) return c;
    const NUIColor& dark = lum(card) < lum(off) ? card : off;
    return atRatio(c, dark, std::sqrt(ratio(card, off)), true);
}
/// The letter on a key that is on: the theme's own dark or light where it reads at 4.5:1, else black or white (one always does).
inline NUIColor letterOn(const NUIColor& key, const NUIThemeProperties& t) {
    const bool darkText = lum(t.textPrimary) < lum(t.backgroundPrimary);
    for (const NUIColor& c : {darkText ? t.textPrimary : t.backgroundPrimary, NUIColor(0.0f, 0.0f, 0.0f, 1.0f)})
        if (ratio(c, key) >= 4.5f) return c;
    return NUIColor(1.0f, 1.0f, 1.0f, 1.0f);
}
} // namespace detail

struct RowState {
    bool selected = false;
    bool hovered = false;
    bool dropTarget = false;
    bool enabled = true;
};

/// What a unit row is painted with. Every colour is opaque except where it is documented as quiet.
struct Row {
    bool lit = false;                ///< selected: the whole card is the lit primary
    NUIColor fill;                   ///< the card
    NUIColor edge;                   ///< outline; alpha 0 means none
    float edgeWidth = 1.0f;
    NUIColor name;                   ///< unit name
    NUIColor kind;                   ///< the type line ("Sampler") and a role the user chose
    NUIColor kindGuess;              ///< a role read from the name: a step dimmer, still 4.5:1
    NUIColor grip;                   ///< the drag handle. Quiet at rest by design (it wakes on hover or selection)
    NUIColor dot;                    ///< the dot beside the name
    NUIColor keyFill;                ///< an M or S key that is off
    NUIColor keyLabel;               ///< its letter
    NUIColor muteFill;               ///< M when on
    NUIColor soloFill;               ///< S when on
    NUIColor muteLabel, soloLabel;   ///< their letters when on
    NUIColor stripRing;              ///< a ring around the colour strip, only on a lit row
    float stripRingWidth = 0.0f;
};

inline Row row(const NUIThemeProperties& t, const RowState& s, const NUIColor& identity) {
    Row r;
    // Monolith's primary is bone, not a colour: a whole row of it was the brightest thing on screen (owner, 29 Dec 2026:
    // "its whites are too white, like on the selections"). There a selected row is a raised grey with a bone outline.
    const bool bone = t.mode == 0 && std::max({t.primary.r, t.primary.g, t.primary.b}) - std::min({t.primary.r, t.primary.g, t.primary.b}) < 0.08f;
    r.lit = s.selected && !s.dropTarget && !bone;
    r.fill = t.backgroundSecondary;
    r.edge = NUIColor(0.0f, 0.0f, 0.0f, 0.0f);
    r.name = t.textPrimary;
    r.kind = t.textSecondary;
    r.kindGuess = (s.hovered || s.dropTarget) ? t.textSecondary : t.textMuted;
    r.grip = t.textSecondary.withAlpha(s.hovered ? 0.70f : 0.28f);
    r.dot = s.enabled ? identity : t.textDisabled.withAlpha(0.45f);
    r.keyFill = t.surfaceTertiary;
    r.keyLabel = t.textSecondary;
    if (s.dropTarget) {
        r.fill = t.selectionTint;
        r.edge = t.selectionEdge;
        r.edgeWidth = 2.0f;
    } else if (s.selected && bone) {
        r.fill = t.controlSelected;
        r.edge = t.primary;
        r.edgeWidth = 2.0f;
        r.name = r.kind = r.kindGuess = r.grip = t.textPrimary;
        r.keyFill = t.backgroundPrimary;
    } else if (s.selected) {
        r.fill = t.primary;
        r.edge = t.primary;
        r.name = r.kind = r.kindGuess = r.grip = t.textOnPrimary;
        r.dot = s.enabled ? t.textOnPrimary : t.textOnPrimary.withAlpha(0.45f); // a disabled unit still reads off on the lit card
        r.keyFill = t.backgroundPrimary; // an off key is a dark chip on the lit card
        r.stripRing = t.textOnPrimary;
        r.stripRingWidth = 2.0f;
    } else if (s.hovered) {
        r.fill = t.surfaceRaised;
        r.edge = t.borderStrong;
    }
    if (!r.lit && detail::lum(r.fill) > 0.4f) { // a light card: surfaceTertiary is 1.3:1 on it and the keys wash out
        r.keyLabel = t.textPrimary;
        r.keyFill = detail::atRatio(t.surfaceRaised, r.fill, 1.7f);
    }
    r.muteFill = r.lit ? detail::keyOnLit(t.warning, r.fill, r.keyFill) : detail::keyOn(t.warning, r.fill);
    r.soloFill = r.lit ? detail::keyOnLit(t.success, r.fill, r.keyFill) : detail::keyOn(t.success, r.fill);
    r.muteLabel = detail::letterOn(r.muteFill, t);
    r.soloLabel = detail::letterOn(r.soloFill, t);
    return r;
}

/// The step pads. Neutral: the unit's colour is not spent here, so violet is the only thing that moves.
struct Pads {
    NUIColor restEven;     ///< beats 1 and 3
    NUIColor restOdd;      ///< beats 2 and 4
    NUIColor active;       ///< a note
    NUIColor playhead;     ///< the playhead's 1.5 px stroke
    NUIColor playheadFill; ///< an active pad under the playhead
};

inline Pads pads(const NUIThemeProperties& t) {
    // The playhead stroke is the hover accent; a theme whose hover accent is too close to its rest pads falls back to
    // the primary, then to the text colour, so the stroke always reads at 3:1 on both shades.
    NUIColor stroke = t.primaryHover;
    for (const NUIColor& c : {t.primaryHover, t.primary, t.textPrimary}) {
        stroke = c;
        if (detail::ratio(c, t.surfaceTertiary) >= 3.0f && detail::ratio(c, t.surfaceRaised) >= 3.0f) break;
    }
    // The fill under the playhead must read 2.5:1 on both rest pads. A deep-violet primary (Ink, option C) is 2.4:1 on
    // the control grey, so it falls back to the text colour rather than the floor being lowered.
    NUIColor fill = t.primary;
    for (const NUIColor& c : {t.primary, t.textPrimary}) {
        fill = c;
        if (detail::ratio(c, t.surfaceTertiary) >= 2.5f && detail::ratio(c, t.surfaceRaised) >= 2.5f) break;
    }
    return {t.surfaceTertiary, t.surfaceRaised, t.textPrimary, stroke, fill};
}

/// The part of an active pad above its velocity bar: opaque, so it never depends on what is behind the pad.
inline NUIColor velocityBase(const Pads& p, const NUIColor& rest) { return NUIColor::lerp(rest, p.active, 0.40f); }

/// The output chip on a row ("[] Channel 1 v"): a colour dot, the destination's name and a chevron. The three are one
/// group, centred in the chip: the same space to the chip's left and right edge, and the same gap between the parts
/// whatever the name's length (it used to be pinned to the left edge, so a short name left a hole before the chevron).
constexpr float kRouteDot = 6.0f;      ///< the colour square
constexpr float kRouteGap = 6.0f;      ///< dot to name, and name to chevron
constexpr float kRouteChevHalf = 3.0f; ///< the chevron is 2 * this wide
constexpr float kRouteMinPad = 8.0f;   ///< the least space the group keeps to either edge

/// Where the output chip sits in the right column of a row (owner, 21 Nov: "it's the component, not the inside"). Measured on
/// the screenshot the chip hugged the pad lane (2.6 px from it) and stood 16 px from the card's right edge. The chip keeps
/// its right edge at the card margin, which lines up with the Fit | Scroll button above, and the lane now stops the same
/// distance before it, so the gap to the lane equals the gap to the card edge.
constexpr float kRouteMargin = 16.0f;    ///< chip to card edge, and lane to chip
constexpr float kLaneInsetAdjust = 6.0f; ///< the lane well is cut 8 px after the head divider but measured from 2 px (UnitRow::draw)
inline float routeChipX(float rowRight, float routeW) { return rowRight - kRouteMargin - routeW; }
inline float routeColumnWidth(float routeW) { return routeW + 2.0f * kRouteMargin + kLaneInsetAdjust; }
/// The lane well's right edge for a row whose right edge is @p rowRight (UnitRow::drawContextBlock's rect).
inline float laneRight(float rowRight, float routeW) { return rowRight + kLaneInsetAdjust - routeColumnWidth(routeW); }

/// The widest name that fits a chip of this width.
inline float routeChipTextRoom(float chipWidth) {
    return std::max(0.0f, chipWidth - 2.0f * kRouteMinPad - kRouteDot - 2.0f * kRouteGap - 2.0f * kRouteChevHalf);
}

struct RouteChip {
    float dotX = 0.0f;   ///< left edge of the dot
    float textX = 0.0f;  ///< left edge of the name
    float chevX = 0.0f;  ///< centre of the chevron
    float leftPad = 0.0f, rightPad = 0.0f;
};

/// Places the group for a name of @p textWidth pixels (already cut to routeChipTextRoom) in a chip.
inline RouteChip routeChip(float chipX, float chipWidth, float textWidth) {
    const float group = kRouteDot + kRouteGap + textWidth + kRouteGap + 2.0f * kRouteChevHalf;
    RouteChip c;
    c.leftPad = std::max(0.0f, (chipWidth - group) * 0.5f);
    c.rightPad = c.leftPad;
    c.dotX = chipX + c.leftPad;
    c.textX = c.dotX + kRouteDot + kRouteGap;
    c.chevX = c.textX + textWidth + kRouteGap + kRouteChevHalf;
    return c;
}

/// A scene card in the strip above the rack.
struct SceneTile {
    NUIColor fill;
    NUIColor edge;
    NUIColor label;
    NUIColor thumbOn;  ///< a busy sixteenth in the thumbnail
    NUIColor thumbOff; ///< an empty one (decoration, not a part)
};

inline SceneTile sceneTile(const NUIThemeProperties& t, bool selected, bool hovered) {
    if (Skin::on() && t.mode == 0) // the tile itself is a well, or a key when it is the one open
        return {t.surfaceRaised, t.surfaceRaised, selected || hovered ? t.textPrimary : t.textSecondary, selected ? t.warning : t.controlGuide, t.textDisabled};
    if (selected)
        return {t.primary, t.primary, t.textOnPrimary, t.textOnPrimary, NUIColor::lerp(t.primary, t.textOnPrimary, 0.35f)};
    return {hovered ? t.surfaceRaised : t.backgroundSecondary, hovered ? t.border : t.borderSubtle, t.textPrimary,
            t.textSecondary, t.textDisabled};
}

} // namespace AestraUI::UnitRowLook

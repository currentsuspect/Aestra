#pragma once

#include "../Core/NUIOklch.h"
#include "../Core/NUISkin.h"
#include "../Core/NUITypes.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <cstddef>
#include <cstdint>
#include <climits>

namespace AestraUI {

// Ember palette (2026-09-29), re-hued for Ink (21 Nov 2026). Identity hues at one OKLCH lightness (L 0.73), each at
// the largest chroma (up to 0.18) sRGB can hold: the band and the notes carry them, the clip body only a tint.
//
// Violet now means "selected" and "the playhead" (the Ink theme's primary, hue ~295 in OKLCH), so no unit, track or
// route may be coloured from the violet family (hue 255-300). Purple (1) and Indigo (7) were that. A saved project
// names its colours by INDEX (the mixer channel's trackColorIndex) and by ARGB, so those two entries stay decodable
// as legacy slots and an old project loads exactly as it was; they are never offered or handed out again. Gold (8)
// and Cyan (9) take their places in the eight assignable colours.
static constexpr uint32_t TRACK_PALETTE[] = {
    0xFF06C49D, // 0 — Teal      oklch(0.73 0.18 172)
    0xFFB88EFC, // 1 — Purple    LEGACY (hue 300): decodes saved projects, never assigned
    0xFFFB8304, // 2 — Amber     oklch(0.73 0.18  55)
    0xFFFF7A66, // 3 — Coral     oklch(0.73 0.18  30)
    0xFF10B6F3, // 4 — Sky Blue  oklch(0.73 0.18 232)
    0xFF86BC23, // 5 — Sage      oklch(0.73 0.18 128)
    0xFFFB70AD, // 6 — Pink      oklch(0.73 0.18 355)
    0xFF8AA1FC, // 7 — Indigo    LEGACY (hue 272): decodes saved projects, never assigned
    0xFFC9A300, // 8 — Gold      oklch(0.73 0.15  92)
    0xFF00BECD, // 9 — Cyan      oklch(0.73 0.12 205)
};
/// Every entry a saved colour index may name (legacy slots included).
static constexpr int PALETTE_SIZE = 10;
/// The colours a new unit, track or channel can get, and the picker offers: PALETTE indices in the order they rotate.
static constexpr int ASSIGNABLE_COUNT = 8;
inline constexpr int ASSIGNABLE_ORDER[ASSIGNABLE_COUNT] = {0, 8, 3, 4, 5, 6, 2, 9};

static constexpr const char* PALETTE_NAMES[] = {
    "Teal",
    "Purple",
    "Amber",
    "Coral",
    "Sky Blue",
    "Sage",
    "Pink",
    "Indigo",
    "Gold",
    "Cyan",
};

/// The palette index the n-th new unit, track or channel takes.
inline int assignablePaletteIndex(size_t n) { return ASSIGNABLE_ORDER[n % ASSIGNABLE_COUNT]; }

inline uint32_t paletteIndexToARGB(int index) {
    if (index < 0 || index >= PALETTE_SIZE) return 0xFF808080;
    return TRACK_PALETTE[index];
}

/**
 * @brief The colour to PAINT for a stored track colour. The new look (NUISkin.h) draws the palette cleaner, as judged on the
 * owner's TV on 29 Dec 2026. Never store the result: a song keeps the palette's own value, so it opens the same in any look.
 */
inline uint32_t trackPaintARGB(uint32_t stored) {
    if (!Skin::on()) return stored;
    static constexpr uint32_t CLEAN[PALETTE_SIZE] = {0xFF0CC795, 0xFFB88EFC, 0xFFFF8300, 0xFFFF5A45, 0xFF0C9FF2,
                                                     0xFF82C21A, 0xFFF0469B, 0xFF8AA1FC, 0xFFE6AE00, 0xFF00B9CF};
    for (int i = 0; i < PALETTE_SIZE; ++i)
        if ((stored & 0xFFFFFFu) == (TRACK_PALETTE[i] & 0xFFFFFFu)) return CLEAN[i];
    return stored;
}

/**
 * @brief Pull a raw palette hue back to the timeline's restrained tone.
 *
 * TRACK_PALETTE stores identity hues at full strength. Nothing should paint
 * them raw: the timeline deliberately tones lane and clip colour down so the
 * musical content stays the brightest thing on screen. Any surface that shows
 * the *same* lane identity has to apply the same restraint, or one view reads
 * as a different colour system from the next.
 *
 * @param brightnessScale Multiplies final luma (below 1 darkens).
 * @param saturationScale Pulls channels toward luma (below 1 desaturates).
 * @param alpha Output alpha; negative keeps the input's.
 */
inline NUIColor restrainDawColor(const NUIColor& color, float brightnessScale, float saturationScale, float alpha) {
    const float luma = (0.2126f * color.r) + (0.7152f * color.g) + (0.0722f * color.b);
    const float tonedR = ((color.r - luma) * saturationScale + luma) * brightnessScale;
    const float tonedG = ((color.g - luma) * saturationScale + luma) * brightnessScale;
    const float tonedB = ((color.b - luma) * saturationScale + luma) * brightnessScale;
    return NUIColor(std::clamp(tonedR, 0.0f, 1.0f), std::clamp(tonedG, 0.0f, 1.0f), std::clamp(tonedB, 0.0f, 1.0f),
                    alpha >= 0.0f ? alpha : color.a);
}

/**
 * @brief Restraint applied to a lane-identity stripe.
 *
 * Shared by the timeline's lane strips and the minimap's per-lane lines so a
 * lane reads as one colour in both.
 */
inline NUIColor restrainLaneIdentityColor(const NUIColor& color, float alpha) {
    if (Skin::on()) return color.withAlpha(std::max(alpha, 0.9f)); // never a faded track colour
    return restrainDawColor(color, 0.84f, 0.62f, alpha);
}

// ---------------------------------------------------------------------------
// Track identity
//
// A lane is born white (no colour of its own) and its mixer channel is handed a palette entry. The timeline shows
// such a lane in its channel's colour, so the track, its strip and its Arsenal rows agree. It must never fall back to
// a theme colour: violet means "selected", and a whole track drawn in it looked selected and hid its clip names.
// ---------------------------------------------------------------------------

/** @brief True when @p argb carries no hue (white, black, grey): the track was never given a colour. */
inline bool isUnsetTrackColor(uint32_t argb) {
    const int r = static_cast<int>((argb >> 16) & 0xFF), g = static_cast<int>((argb >> 8) & 0xFF), b = static_cast<int>(argb & 0xFF);
    return std::max({r, g, b}) - std::min({r, g, b}) < 16;
}

// ---------------------------------------------------------------------------
// Clip colour contract
//
// Quiet clips (owner, 27 Dec 2026: "reduces the too much color issue"). The header band carries the track's full hue and
// the notes or waveform carry it again; the body between them is only a faint tint of it, just enough to show where the
// clip is. The big fills this replaces (deep tints on dark, rich mid-tones on light) turned gold to olive and orange to
// brown, and red and pink were loud on light.
//
// So in both modes the colour is in the content, never in the fill, and the content is far enough from the body in
// lightness to read: lighter than it on dark, deeper than it on light. Body and ink are worked out here together, by
// how they look (NUIOklch.h), because what matters is the gap between them; TimelineClipContrastTest guards it.
// ---------------------------------------------------------------------------

/** @brief WCAG relative luminance. */
inline float clipRelativeLuminance(const NUIColor& color) {
    const auto channel = [](float v) {
        v = std::clamp(v, 0.0f, 1.0f);
        return (v <= 0.03928f) ? (v / 12.92f) : std::pow((v + 0.055f) / 1.055f, 2.4f);
    };
    return 0.2126f * channel(color.r) + 0.7152f * channel(color.g) + 0.0722f * channel(color.b);
}

/** @brief The brightest a piano roll note may be on a light theme with near-white text still at 4.5:1 on it. */
inline constexpr float kClipBodyLuminanceCeilingLight = 0.165f;

/** @brief The hue of @p id at OKLCH lightness @p L, with as much of chroma @p C as sRGB can show there. */
inline NUIColor hueAt(const NUIColor& id, float L, float C) {
    const auto toLinear = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    const auto toGamma = [](float v) {
        v = std::clamp(v, 0.0f, 1.0f);
        return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
    };
    const float r = toLinear(id.r), g = toLinear(id.g), b = toLinear(id.b);
    const float l = std::cbrt(0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b);
    const float m = std::cbrt(0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b);
    const float s = std::cbrt(0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b);
    const float hueA = 1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s;
    const float hueB = 0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s;
    const float have = std::sqrt(hueA * hueA + hueB * hueB);
    for (float c = have > 1e-4f ? C : 0.0f;; c = std::max(0.0f, c - 0.001f)) {
        const float a = have > 1e-4f ? hueA / have * c : 0.0f, bb = have > 1e-4f ? hueB / have * c : 0.0f;
        const float l3 = std::pow(L + 0.3963377774f * a + 0.2158037573f * bb, 3.0f);
        const float m3 = std::pow(L - 0.1055613458f * a - 0.0638541728f * bb, 3.0f);
        const float s3 = std::pow(L - 0.0894841775f * a - 1.2914855480f * bb, 3.0f);
        const float red = 4.0767416621f * l3 - 3.3077115913f * m3 + 0.2309699292f * s3;
        const float green = -1.2684380046f * l3 + 2.6097574011f * m3 - 0.3413193965f * s3;
        const float blue = -0.0041960863f * l3 - 0.7034186147f * m3 + 1.7076147010f * s3;
        if (c <= 0.0f || (std::min({red, green, blue}) >= -0.0005f && std::max({red, green, blue}) <= 1.0005f))
            return NUIColor(toGamma(red), toGamma(green), toGamma(blue), 1.0f);
    }
}

/**
 * @brief A piano roll note on a light theme (owner pick "Strong", 22 Dec 2026): the track's colour in a rich mid-tone.
 *
 * The hue keeps all the colour the screen can show, at the lightest tone (never above 0.58) whose luminance stays under
 * kClipBodyLuminanceCeilingLight. Remembered per colour: the search is far too slow to repeat for every note.
 */
inline NUIColor lightClipBody(const NUIColor& identity) {
    static thread_local std::unordered_map<uint32_t, NUIColor> known;
    const auto byte = [](float v) { return static_cast<uint32_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
    const uint32_t key = (byte(identity.r) << 16) | (byte(identity.g) << 8) | byte(identity.b);
    if (const auto it = known.find(key); it != known.end()) return it->second;
    float L = 0.58f;
    NUIColor body = hueAt(identity, L, 0.20f);
    while (clipRelativeLuminance(body) > kClipBodyLuminanceCeilingLight && L > 0.30f) body = hueAt(identity, L -= 0.005f, 0.20f);
    if (known.size() > 512) known.clear(); // a colour picker being dragged must not grow it without end
    return known.emplace(key, body).first->second;
}

/** @brief @p identity's hue at a lightness and chroma of our choosing. Remembered: clips ask for the same few every frame. */
inline NUIColor clipTone(const NUIColor& identity, float lightness, float chroma) {
    static thread_local std::unordered_map<uint64_t, NUIColor> known;
    const auto step = [](float v) { return static_cast<uint64_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
    const uint64_t key = step(identity.r) << 32 | step(identity.g) << 24 | step(identity.b) << 16 | step(lightness) << 8 | step(chroma);
    if (const auto it = known.find(key); it != known.end()) return it->second;
    Oklch tone = toOklch(identity);
    if (tone.c < 0.02f) chroma = 0.0f; // a grey track stays grey
    // Yellow made deeper goes olive; a paint would turn toward orange, so this does.
    constexpr float kDeg = 3.14159265f / 180.0f;
    if (lightness < 0.6f && tone.h > 80.0f * kDeg && tone.h < 105.0f * kDeg) tone.h -= 12.0f * kDeg;
    if (known.size() > 512) known.clear(); // a colour picker being dragged must not grow it without end
    return known.emplace(key, fromOklch({lightness, chroma, tone.h})).first->second;
}

/** @brief The clip body: a faint tint of the track's colour. A selected one is a stronger tint of it. */
inline NUIColor clipBodyTone(const NUIColor& identity, bool selected, bool lightMode = false) {
    if (lightMode) return selected ? clipTone(identity, 0.87f, 0.075f) : clipTone(identity, 0.925f, 0.045f);
    return selected ? clipTone(identity, 0.33f, 0.05f) : clipTone(identity, 0.265f, 0.028f);
}

/** @brief The track's colour, opaque: what clip content is worked out from. */
inline NUIColor waveformTintTone(const NUIColor& identity) { return identity.withAlpha(1.0f); }

/** @brief The ink drawn over the body (waveform, notes, fades): the track's colour at full strength, light on dark
 *  themes and deep on light ones. */
inline NUIColor waveformInkTone(const NUIColor& identity, bool selected, bool lightMode = false) {
    if (lightMode) return clipTone(identity, selected ? 0.44f : 0.50f, 0.17f);
    return clipTone(identity, selected ? 0.85f : 0.78f, 0.18f);
}

inline int nearestPaletteIndex(uint32_t argb) {
    if (argb == 0) return -1;
    int best = 0;
    int bestDist = INT_MAX;
    auto parseARGB = [](uint32_t c, int& r, int& g, int& b) {
        r = (c >> 16) & 0xFF;
        g = (c >> 8) & 0xFF;
        b = c & 0xFF;
    };
    int r0, g0, b0;
    parseARGB(argb, r0, g0, b0);
    for (int i = 0; i < PALETTE_SIZE; ++i) {
        int r, g, b;
        parseARGB(TRACK_PALETTE[i], r, g, b);
        int dr = r - r0, dg = g - g0, db = b - b0;
        int dist = dr * dr + dg * dg + db * db;
        if (dist < bestDist) {
            bestDist = dist;
            best = i;
        }
    }
    return (bestDist < 5000) ? best : -1;
}

/// A channel's palette index as the mixer strip derives it: the saved index when set, else the palette entry nearest its
/// colour, else its position. A channel nobody has opened the mixer for yet still has no saved index, so anything that
/// reads the raw index (the Arsenal output chip) must go through this to agree with the strip.
inline int resolveTrackColorIndex(int savedIndex, uint32_t argb, size_t slot) {
    if (savedIndex >= 0 && savedIndex < PALETTE_SIZE) return savedIndex;
    const int nearest = nearestPaletteIndex(argb);
    return nearest >= 0 ? nearest : assignablePaletteIndex(slot);
}

/** @brief The colour a lane is drawn in: its own, else the colour its mixer channel resolves to. */
inline uint32_t laneIdentityARGB(uint32_t laneArgb, int channelIndex, uint32_t channelArgb, size_t position) {
    return isUnsetTrackColor(laneArgb) ? paletteIndexToARGB(resolveTrackColorIndex(channelIndex, channelArgb, position)) : laneArgb;
}

} // namespace AestraUI

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Guards the clip colour contract (owner, 27 Dec 2026, "quiet"): the header band and the notes or waveform carry the
// track's colour, the body between them is only a faint tint of it, and the content reads on the body: lighter than it on
// dark themes, deeper than it on light ones. For every colour a track can have, selected or not.
//
// The tones themselves are taste and are not restated here. What must not come back is the ordering turning round, the
// gap closing, or the fill growing loud again.

#include "Widgets/TrackColorPalette.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

namespace {
using AestraUI::clipBodyTone;
using AestraUI::NUIColor;
using AestraUI::paletteIndexToARGB;
using AestraUI::PALETTE_SIZE;
using AestraUI::waveformInkTone;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << '\n';
        ++failures;
    }
}

// Perceptual (WCAG) relative luminance, so the margin means something to an eye
// rather than to a raw channel sum. Computed here rather than reusing the
// header's helper: the test must be able to catch a wrong luminance formula in
// the production code, which it cannot do if both sides call the same function.
float relativeLuminance(const NUIColor& c) {
    const auto channel = [](float v) {
        return (v <= 0.03928f) ? (v / 12.92f) : std::pow((v + 0.055f) / 1.055f, 2.4f);
    };
    return 0.2126f * channel(c.r) + 0.7152f * channel(c.g) + 0.0722f * channel(c.b);
}

float contrastRatio(const NUIColor& a, const NUIColor& b) {
    const float la = relativeLuminance(a);
    const float lb = relativeLuminance(b);
    const float hi = (la > lb) ? la : lb;
    const float lo = (la > lb) ? lb : la;
    return (hi + 0.05f) / (lo + 0.05f);
}

// Below this the waveform stops reading as a distinct shape over its fill. Set
// under the current measured minimum so ordinary retuning does not trip it, but
// far enough above 1.0 that a collapse is caught.
constexpr float kMinInkBodyContrast = 4.5f;

float saturation(const NUIColor& c) {
    const float mx = std::max(c.r, std::max(c.g, c.b));
    const float mn = std::min(c.r, std::min(c.g, c.b));
    return (mx <= 0.0f) ? 0.0f : (mx - mn) / mx;
}

std::string describe(const NUIColor& c) {
    return "(" + std::to_string(static_cast<int>(c.r * 255.0f)) + "," +
           std::to_string(static_cast<int>(c.g * 255.0f)) + "," +
           std::to_string(static_cast<int>(c.b * 255.0f)) + ")";
}

// Every identity the timeline can hand the contract: the palette plus the
// out-of-range grey that paletteIndexToARGB() falls back to.
int identityCount() { return PALETTE_SIZE + 1; }

NUIColor identityAt(int i) { return NUIColor::fromARGB(paletteIndexToARGB(i)); }

// The core contract, over every identity, in both selection states.
void testInkStaysLighterThanBodyForEveryIdentity() {
    for (int i = 0; i < identityCount(); ++i) {
        const NUIColor identity = identityAt(i);

        for (const bool selected : {false, true}) {
            const NUIColor body = clipBodyTone(identity, selected);
            const NUIColor ink = waveformInkTone(identity, selected);
            const std::string where =
                "lane " + std::to_string(i) + (selected ? " (selected)" : " (unselected)");

            check(relativeLuminance(ink) > relativeLuminance(body),
                  where + ": waveform ink " + describe(ink) + " must be lighter than body " +
                      describe(body));

            const float ratio = contrastRatio(ink, body);
            check(ratio >= kMinInkBodyContrast,
                  where + ": ink-vs-body contrast " + std::to_string(ratio) + ":1 fell below the " +
                      std::to_string(kMinInkBodyContrast) + ":1 floor");
        }
    }
}

// Routing a clip to a different channel changes
// its hue and nothing else about how readable its foreground is. A per-channel
// special case, or a rule that flips polarity on light hues, shows up here as a
// spread between the best and worst identity.
void testForegroundLegibilityDoesNotDependOnRouting() {
    float worstInk = 1e9f;
    float bestInk = 0.0f;
    for (int i = 0; i < identityCount(); ++i) {
        const NUIColor body = clipBodyTone(identityAt(i), false);
        const float ratio = contrastRatio(waveformInkTone(identityAt(i), false), body);
        worstInk = std::min(worstInk, ratio);
        bestInk = std::max(bestInk, ratio);
    }
    // A modest spread is fine — hues differ. An order-of-magnitude spread means
    // some channel is getting a different treatment from the others.
    check(bestInk <= worstInk * 1.8f,
          "ink-vs-body contrast varies too much across routings: worst " + std::to_string(worstInk) +
              ":1, best " + std::to_string(bestInk) + ":1");
}

// The fill is quiet and the content is not: that is the whole design. The tint is still the track's own hue.
void testColourIsInTheContentNotTheFill() {
    for (const bool light : {false, true}) {
        for (int i = 0; i < PALETTE_SIZE; ++i) {
            const auto raw = AestraUI::toOklch(identityAt(i));
            const auto body = AestraUI::toOklch(clipBodyTone(identityAt(i), false, light));
            const auto ink = AestraUI::toOklch(waveformInkTone(identityAt(i), false, light));
            const std::string where = "lane " + std::to_string(i) + (light ? " (light)" : " (dark)");
            check(body.c > 0.01f && body.c < 0.06f, where + ": the body is a faint tint, chroma " + std::to_string(body.c));
            check(ink.c > body.c * 1.5f, where + ": the notes carry more colour than the fill");
            const float turned = std::remainder(body.h - raw.h, 6.2831853f);
            check(std::abs(turned) < 0.25f, where + ": the tint is the track's own hue (gold may lean to orange)");
        }
    }
}

// Selecting a clip must not darken it — the selected body carries state, and an
// inverted delta would make selection read as "disabled".
void testSelectionLiftsRatherThanDarkens() {
    for (int i = 0; i < PALETTE_SIZE; ++i) {
        const NUIColor identity = identityAt(i);
        const float plain = relativeLuminance(clipBodyTone(identity, false));
        const float selected = relativeLuminance(clipBodyTone(identity, true));
        check(selected > plain, "lane " + std::to_string(i) +
                                   ": selected body must be brighter than unselected");
    }
}

// Since FD-50 (2026-10-16) a clip is found by its header band, a solid strip of the track's full hue, and the
// body recedes to a deep tint of it. So the band must stand out from the timeline's black canvas, and the body
// must still be told apart from it (a body equal to the canvas would make an empty lane and a clip look alike).
// Before FD-50 the body alone carried this and had to reach 3:1.
void testClipStaysVisibleAgainstCanvas() {
    const NUIColor canvas(0.0f, 0.0f, 0.0f, 1.0f);
    for (int i = 0; i < identityCount(); ++i) {
        const NUIColor identity = identityAt(i);
        const float band = contrastRatio(NUIColor(identity.r, identity.g, identity.b, 1.0f), canvas);
        check(band >= 4.5f, "lane " + std::to_string(i) + ": header band-vs-canvas contrast " +
                                std::to_string(band) + ":1 is too low to find the clip");
        const float body = contrastRatio(clipBodyTone(identity, false), canvas);
        check(body >= 1.3f, "lane " + std::to_string(i) + ": body-vs-canvas contrast " + std::to_string(body) +
                                ":1 — the body has merged into the canvas");
    }
}

// Restraint has to actually restrain: a no-op would silently reintroduce the raw
// palette everywhere the helper is used.
void testLaneIdentityRestraintIsNotAnIdentityFunction() {
    for (int i = 0; i < PALETTE_SIZE; ++i) {
        const NUIColor raw = identityAt(i);
        const NUIColor restrained = AestraUI::restrainLaneIdentityColor(raw, 1.0f);
        check(relativeLuminance(restrained) < relativeLuminance(raw),
              "lane " + std::to_string(i) + ": restrained identity must be darker than the raw palette hue");

        check(saturation(restrained) < saturation(raw),
              "lane " + std::to_string(i) + ": restrained identity must be less saturated than raw");
    }
}

} // namespace

// A channel the mixer has not been opened for has no saved palette index; the Arsenal output chip and a unit's waveform
// must resolve the same colour the mixer strip will pick, not fall back to grey / the accent.
void testUnsetChannelColourResolvesLikeTheMixer() {
    check(AestraUI::resolveTrackColorIndex(3, 0, 0) == 3, "a saved index wins");
    check(AestraUI::resolveTrackColorIndex(-1, AestraUI::paletteIndexToARGB(5), 0) == 5, "else the entry nearest its colour");
    check(AestraUI::resolveTrackColorIndex(-1, 0, 2) == AestraUI::assignablePaletteIndex(2), "else its position in the assignable rotation");
    check(AestraUI::resolveTrackColorIndex(-1, 0, AestraUI::PALETTE_SIZE + 1) == AestraUI::assignablePaletteIndex(AestraUI::PALETTE_SIZE + 1), "position wraps the rotation");
    check(AestraUI::resolveTrackColorIndex(AestraUI::PALETTE_SIZE, 0, 4) == AestraUI::assignablePaletteIndex(4), "a stale out-of-range index is not used");
}

// A new track's lane is white until someone colours it. It takes its mixer channel's colour; it used to take the theme's
// selection violet, so the track looked selected and its clip names (dark ink) could not be read on it.
void testUncolouredLaneTakesItsChannelsColour() {
    constexpr uint32_t kWhite = 0xFFFFFFFFu, kTeal = 0xFF06C49Du;
    check(AestraUI::laneIdentityARGB(kTeal, 5, 0, 5) == kTeal, "a lane with its own colour keeps it");
    check(AestraUI::laneIdentityARGB(kWhite, 4, 0, 0) == AestraUI::paletteIndexToARGB(4), "a white lane takes its channel's saved colour");
    check(AestraUI::laneIdentityARGB(kWhite, -1, 0, 2) ==
              AestraUI::paletteIndexToARGB(AestraUI::resolveTrackColorIndex(-1, 0, 2)),
          "before the mixer has opened, it takes the colour the strip will pick");
    // The clip header writes near-black (#12100e) on the raw hue: every colour an uncoloured lane can get must carry it.
    const NUIColor ink(18.0f / 255.0f, 16.0f / 255.0f, 14.0f / 255.0f, 1.0f);
    for (size_t slot = 0; slot < static_cast<size_t>(AestraUI::ASSIGNABLE_COUNT); ++slot) {
        const NUIColor band = NUIColor::fromARGB(AestraUI::laneIdentityARGB(kWhite, -1, 0, slot));
        check(contrastRatio(ink, band) >= 4.5f, "slot " + std::to_string(slot) + ": the clip name reads on its header band");
    }
}

// On a light theme the ink is deeper than the body, and selecting a clip deepens the body.
void testLightBodiesStayLegible() {
    for (int i = 0; i < identityCount(); ++i) {
        const NUIColor identity = identityAt(i);
        for (const bool selected : {false, true}) {
            const NUIColor body = clipBodyTone(identity, selected, true);
            const NUIColor ink = waveformInkTone(identity, selected, true);
            const std::string where = "lane " + std::to_string(i) + (selected ? " (selected, light)" : " (unselected, light)");
            check(relativeLuminance(ink) < relativeLuminance(body), where + ": the ink must be deeper than the pale body");
            check(contrastRatio(ink, body) >= kMinInkBodyContrast,
                  where + ": ink-vs-body contrast " + std::to_string(contrastRatio(ink, body)) + ":1 fell below the floor");
        }
        check(relativeLuminance(clipBodyTone(identity, true, true)) < relativeLuminance(clipBodyTone(identity, false, true)),
              "lane " + std::to_string(i) + ": selecting a clip on light deepens it");
    }
}

int main() {
    testInkStaysLighterThanBodyForEveryIdentity();
    testForegroundLegibilityDoesNotDependOnRouting();
    testColourIsInTheContentNotTheFill();
    testSelectionLiftsRatherThanDarkens();
    testClipStaysVisibleAgainstCanvas();
    testLaneIdentityRestraintIsNotAnIdentityFunction();
    testUnsetChannelColourResolvesLikeTheMixer();
    testUncolouredLaneTakesItsChannelsColour();
    testLightBodiesStayLegible();

    if (failures > 0) {
        std::cerr << "[FAIL] TimelineClipContrastTest: " << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "[PASS] TimelineClipContrastTest\n";
    return 0;
}

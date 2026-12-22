// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Guards the timeline clip contrast contract: a clip is a flat surface in its
// identity hue with content drawn on it, so the waveform/note ink and the label
// must stay meaningfully LIGHTER than the clip body they sit on, for every lane
// identity and in both selection states.
//
// The direction of that gap is the part that changed (spec 2 §1, 2026-09-19).
// It used to point the other way — ink deepened toward black, label colour
// chosen per hue by luminance — which meant the same clip's foreground flipped
// between near-black and near-white depending on which channel it routed to,
// and on the dark hues the near-black ink sat on a near-black body. The tests
// below are deliberately asymmetric about that direction now: an accidental
// return to "deepen the ink" fails them rather than merely re-tuning them.
//
// Deliberately does NOT assert the brightness constants themselves. Those are
// taste values the owner is expected to retune; a test that restates 0.185f only
// duplicates the literal and turns every future tweak into a test edit. What
// must not regress is the *ordering and margin* between the two tones — that is
// what makes a waveform readable, and it is what silently breaks if someone
// brightens the body or dims the ink without looking at the other half.
//
// The pairing is only checkable because clipBodyTone() and waveformInkTone() are
// derived side by side in TrackColorPalette.h. If a later change moves one of
// them somewhere else, this test stops being able to see the contract.

#include "Widgets/TrackColorPalette.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

namespace {
using AestraUI::clipBodyTone;
using AestraUI::clipForegroundInk;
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
constexpr float kMinInkBodyContrast = 3.0f;

// WCAG AA for normal text. Clip labels are small, so this is the floor, not the
// target; the header's black wash pushes the real figure well past it.
constexpr float kMinLabelContrast = 4.5f;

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

// The whole point of spec 2 §1: routing a clip to a different channel changes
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

// Clip bodies carry the same hue the mixer strips paint. Desaturating them is
// what made clips read dull and out of place, so guard against it returning —
// the luminance cap is allowed to darken, never to drain colour.
void testBodyKeepsPaletteSaturation() {
    for (int i = 0; i < PALETTE_SIZE; ++i) {
        const NUIColor raw = identityAt(i);
        const float bodySat = saturation(clipBodyTone(raw, false));
        check(bodySat >= saturation(raw) * 0.95f,
              "lane " + std::to_string(i) + ": clip body saturation " + std::to_string(bodySat) +
                  " drifted below the palette hue's " + std::to_string(saturation(raw)));
    }
}

// The label rule has no branch any more: one light ink, on every clip, over any
// header wash the clip grammar cares to apply. Sweeping the wash instead of
// restating the production constant keeps this a property, not a copy of a
// literal — and proves the ink never comes out as the near-black it used to be
// on the light hues.
void testLabelInkIsAlwaysTheLightOne() {
    const NUIColor nearBlack(0.04f, 0.04f, 0.05f, 1.0f);
    for (int i = 0; i < identityCount(); ++i) {
        for (const bool selected : {false, true}) {
            const NUIColor body = clipBodyTone(identityAt(i), selected);
            for (int washStep = 0; washStep <= 8; ++washStep) {
                const float wash = static_cast<float>(washStep) * 0.05f; // 0% .. 40% black
                const NUIColor surface =
                    NUIColor::lerp(body, NUIColor(0.0f, 0.0f, 0.0f, 1.0f), wash);
                const NUIColor ink = clipForegroundInk(surface, 1.0f);
                const std::string where = "lane " + std::to_string(i) +
                                          (selected ? " (selected)" : " (unselected)") + " wash " +
                                          std::to_string(wash);

                check(relativeLuminance(ink) > relativeLuminance(surface),
                      where + ": label ink " + describe(ink) + " must be lighter than its surface " +
                          describe(surface));

                const float ratio = contrastRatio(ink, surface);
                check(ratio >= kMinLabelContrast,
                      where + ": label contrast " + std::to_string(ratio) + ":1 fell below " +
                          std::to_string(kMinLabelContrast) + ":1");

                check(ratio >= contrastRatio(nearBlack, surface),
                      where + ": near-black text would read better than the light ink — the "
                              "luminance cap has stopped capping");
            }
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

// The cap is the mechanism the light-foreground rule rests on. Prove it engages
// on a hue that needs it (a raw palette hue is brighter than the ceiling), and
// that engaging it is a pure brightness move.
void testLuminanceCapDarkensWithoutShiftingHue() {
    bool sawACappedHue = false;
    for (int i = 0; i < PALETTE_SIZE; ++i) {
        const NUIColor raw = identityAt(i);
        const NUIColor body = clipBodyTone(raw, false);
        if (relativeLuminance(raw) > relativeLuminance(body) + 1e-4f) {
            sawACappedHue = true;
        }
        check(relativeLuminance(body) <= AestraUI::kClipBodyLuminanceCeiling + 1e-3f,
              "lane " + std::to_string(i) + ": body luminance " +
                  std::to_string(relativeLuminance(body)) + " exceeded the ceiling");

        // Channel ratios are what carry hue. One scalar scaling all three leaves
        // them identical; anything else has moved the colour, not just its level.
        const float rawMax = std::max(raw.r, std::max(raw.g, raw.b));
        const float bodyMax = std::max(body.r, std::max(body.g, body.b));
        if (rawMax > 0.0f && bodyMax > 0.0f) {
            const float scale = bodyMax / rawMax;
            check(std::abs(body.r - raw.r * scale) < 0.01f && std::abs(body.g - raw.g * scale) < 0.01f &&
                      std::abs(body.b - raw.b * scale) < 0.01f,
                  "lane " + std::to_string(i) + ": capping shifted the hue — " + describe(raw) +
                      " became " + describe(body));
        }
    }
    check(sawACappedHue, "no palette hue was actually capped — the ceiling is inert and the test "
                         "above proves nothing");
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

// Light mode (owner pick "Strong", 22 Dec 2026): bodies are the track's colour in a rich mid-tone. Ink stays LIGHTER than
// the body at the same floors as dark mode, and the colour itself must not go dull: a body holds at least the spread
// between channels that plain scaling toward black would leave it, for every hue, and clearly more for the warm ones.
void testLightBodiesStayLegible() {
    for (int i = 0; i < identityCount(); ++i) {
        const NUIColor identity = identityAt(i);
        for (const bool selected : {false, true}) {
            const NUIColor body = clipBodyTone(identity, selected, true);
            const NUIColor ink = waveformInkTone(identity, selected, true);
            const std::string where =
                "lane " + std::to_string(i) + (selected ? " (selected, light)" : " (unselected, light)");
            check(relativeLuminance(ink) > relativeLuminance(body), where + ": waveform ink must stay lighter than the light body");
            check(contrastRatio(ink, body) >= kMinInkBodyContrast, where + ": ink-vs-body contrast fell below the floor");
            const NUIColor label = clipForegroundInk(body, 1.0f);
            check(contrastRatio(label, body) >= kMinLabelContrast, where + ": label contrast fell below the floor");
        }
        const NUIColor raw = identityAt(i);
        const auto spread = [](const NUIColor& c) { return std::max({c.r, c.g, c.b}) - std::min({c.r, c.g, c.b}); };
        const NUIColor body = clipBodyTone(raw, false, true);
        check(spread(body) >= spread(AestraUI::capClipLuminance(raw, relativeLuminance(body))) - 0.01f,
              "lane " + std::to_string(i) + ": the light body is duller than scaling the hue would make it");
        check(relativeLuminance(body) > 0.10f, "lane " + std::to_string(i) + ": the light body is a dark slab again");
        check(relativeLuminance(clipBodyTone(raw, true, true)) < relativeLuminance(body),
              "lane " + std::to_string(i) + ": selecting a clip on light deepens it");
    }
}

int main() {
    testInkStaysLighterThanBodyForEveryIdentity();
    testForegroundLegibilityDoesNotDependOnRouting();
    testBodyKeepsPaletteSaturation();
    testLabelInkIsAlwaysTheLightOne();
    testSelectionLiftsRatherThanDarkens();
    testClipStaysVisibleAgainstCanvas();
    testLuminanceCapDarkensWithoutShiftingHue();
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

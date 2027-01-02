// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Timeline clips in the FD-50 look (Unified Panels 2, boards 7 and 8): a flat, square body in the colour of
// the track the clip sits on, a solid header band in that track's full hue with a dark label, content (notes
// or waveform) in a light tint of the same hue, a 1 px white outline when selected, and the whole clip at
// 40 % when muted.
//
// The body and content tones still come from TrackColorPalette.h (clipBodyTone / waveformInkTone), so the
// contrast contract TimelineClipContrastTest guards is untouched; only the header band is new.
//
// Kept out of TrackUIComponent.cpp, which is at its size pin.
#pragma once

#include "../AestraUI/Graphics/NUIRenderer.h"
#include "TimelineClipGeometry.h"
#include "PatternSource.h"

#include <limits>
#include <cstdint>
#include <string>
#include <vector>

namespace Aestra {
namespace Audio {

class TrackManager;
struct PlaylistLane;

namespace ClipPaint {

/// A clip shows a header band (and a name) only when it is big enough to hold one.
inline bool showsHeaderBand(const AestraUI::NUIRect& clipBounds) {
    return showsHeaderBand(clipBounds.width, clipBounds.height);
}

/// The identity hue of a colour stored as ARGB. An unset colour (white or grey) is a neutral grey, never a theme
/// colour: violet means "selected".
AestraUI::NUIColor identityFromARGB(uint32_t argb);

/// The colour a lane and everything on it is drawn in (laneIdentityARGB has the rule).
AestraUI::NUIColor laneIdentity(TrackManager* trackManager, const PlaylistLane& lane);

/// The header band's fill: the track's hue at full strength.
AestraUI::NUIColor headerBandColor(const AestraUI::NUIColor& identity);

/// The label and glyph colour on the header band: near-black, so it reads on every palette hue.
AestraUI::NUIColor headerLabelInk(float alpha = 0.9f);

/// The part of a clip that takes colour: everything after the 1 px seam at its left edge. The bar and the body both use
/// it, so their edges line up.
AestraUI::NUIRect paintedRect(const AestraUI::NUIRect& visible);

void paintBody(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& visible, const AestraUI::NUIColor& identity,
               bool selected);

/// The clip menu's slot: a square at the header band's left end, exactly the band's height, so the glyph and its
/// hover shade never leave the band. Empty (zero width) when the clip is too small to carry one.
AestraUI::NUIRect menuSlot(const AestraUI::NUIRect& visible);

/// Fills the header band across the visible part of the clip and writes the label after the menu slot, shortened to
/// what fits: it never runs past the band, nor past @p labelRight, where a clip that overlaps this one begins.
/// @p chained puts the chain before the name: this clip shares its pattern with others.
void paintHeaderBand(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& visible,
                     const AestraUI::NUIColor& identity, const std::string& label, float fontSize,
                     float labelRight = std::numeric_limits<float>::max(), bool chained = false);

/// The number that says clips lie on top of each other: a dark pill at the strip's right end, or where the overlap
/// starts, ending at @p right. Empty when it would not fit after the menu slot.
constexpr float kStackNumberWidth = 14.0f;
AestraUI::NUIRect stackNumberSlot(const AestraUI::NUIRect& visible, float right);
void paintStackNumber(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& slot, size_t count);

/// A clip that changes when the selected one is edited: a thin light edge in its own hue, quieter than the selection.
void paintTwin(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& visible, const AestraUI::NUIColor& identity);

/// The ☰ glyph in its slot: three crisp 1 px lines in the band's dark ink, the slot shaded while pointed at.
void paintMenuGlyph(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& slot, bool hot, bool pointed);

/// A dashed vertical line where a clip starts its pattern again.
void paintRepeatLine(AestraUI::NUIRenderer& renderer, float x, float top, float bottom, const AestraUI::NUIColor& ink);

/// A pattern clip's mini piano roll in @p ink: each note where it sounds (noteBeatInClip), in every repeat of the
/// pattern the clip plays (V82-T3), and a dashed line where each repeat starts. @p full is the whole clip,
/// @p visible its on-screen part; content starts @p bandHeight below the top. Only on-screen repeats are walked.
void paintMiniPianoRoll(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& visible,
                        const AestraUI::NUIRect& full, float bandHeight, float pixelsPerBeat,
                        const std::vector<MidiNote>& notes, double patternLengthBeats, double sourceOffsetBeats,
                        double clipDurationBeats, const AestraUI::NUIColor& ink);

void paintSelection(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& visible);

void paintMuted(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& visible);

} // namespace ClipPaint
} // namespace Audio
} // namespace Aestra

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Where the pieces of a timeline row header go (FD-14 §10): the expansion chevron, the lane counter, the name label
// and the M/S/R cluster. Split out of TrackUIComponent::onResize because the geometry was a chain of literal offsets
// whose last step — "give the name at least 40 px" — drew it straight over the chevron at the shipped controls width.
//
// The rules, in the order they are won:
//   1. the name keeps at least kMinNameWidth — it is the only piece that says which row this is;
//   2. the chevron gets its own slot, left of the buttons, at the row's vertical centre;
//   3. the lane counter ("3 LANES") gets what is left, and is dropped rather than crowd the name.
// Every region is placed from those rules, so no slot can overlap another at any width, and the chevron's presence
// never moves the name vertically.
//
// Free of the theme and the renderer (only TrackManagerUIMath's indent and TrackHeaderText's two-line rule), so
// TrackHeaderLayoutTest pins the numbers in the headless build.

#pragma once

#include <algorithm>
#include <cmath>

#include "TrackHeaderText.h"
#include "TrackManagerUIMath.h"

namespace Aestra {
namespace Audio {
namespace TrackHeader {

namespace HeaderMetrics {
inline constexpr float kLeftPad = 10.0f;
inline constexpr float kRightPad = 6.0f;
inline constexpr float kTrackNumberWidth = 14.0f;
inline constexpr float kNumberNameGap = 5.0f;
// How far a lane's name steps in from its track's name.
inline constexpr float kNestedPrefixWidth = 14.0f;
inline constexpr float kButton = 24.0f;
inline constexpr float kButtonGap = 2.0f;
inline constexpr float kLaneCountWidth = 62.0f;
inline constexpr float kRegionGap = 6.0f;
inline constexpr float kChevronWidth = 20.0f;
inline constexpr float kChevronHeight = 24.0f;
// Air between a reserved slot and the name's right edge.
inline constexpr float kLabelGutter = 8.0f;
// The name never shrinks below this; a region that would eat into it is not placed.
inline constexpr float kMinNameWidth = 24.0f;
// Minimum controls width that keeps the name at kMinNameWidth even with no optional slot placed.
inline constexpr float kMinControlsWidth = 143.0f;
// The second line sits this far under the name, and is one 10 px line box tall.
inline constexpr float kSourceLineGap = 2.0f;
inline constexpr float kSourceLineHeight = 12.0f;
inline constexpr float kMinNameHeight = 14.0f;
// The new look's header (NUISkin.h): the name in a well with the record light and the volume knob, a meter, M and S. A wider
// column or a taller row shows more (owner, 30 Dec 2026): pan, then the inserts, then the exact values.
inline constexpr float kConsoleWidth = 246.0f; ///< narrower than this keeps the plain header; also what a new copy starts with
inline constexpr float kConsolePanWidth = 275.0f, kConsoleInsertWidth = 352.0f; ///< from here pan, and the inserts, stand beside the name
inline constexpr float kConsoleWellX = 28.0f, kConsoleWellW = 148.0f, kConsoleNameX = 54.0f;
inline constexpr float kConsoleVolumeR = 14.5f, kConsolePanR = 12.0f;
inline constexpr float kConsoleInsertW = 64.0f, kConsoleButton = 22.0f;
inline constexpr float kConsoleBlock = 39.0f;                              ///< the well's height
inline constexpr float kConsoleToolsLine = 29.0f, kConsoleValuesLine = 17.0f; ///< what each line under the well takes, gap included
} // namespace HeaderMetrics

struct HeaderRowInput
{
    float rowHeight = 46.0f;
    float controlsWidth = 236.0f;
    bool nested = false;      // owned non-primary lane row: two buttons, indented name
    bool showChevron = false; // multi-lane primary row, when the chevron fits
    bool showLaneCount = false;
    bool hasSourceText = true; // something to write under the name; without it the name has the row to itself
    float nameLineHeight = 26.0f; // theme trackLabelHeight - 2
    float laneCountWidth = HeaderMetrics::kLaneCountWidth;
    bool console = false; // the new look, when the column is wide enough
};

struct HeaderRowLayout
{
    float buttonsX = 0.0f;
    float buttonsY = 0.0f;

    bool chevronDrawn = false;
    float chevronX = 0.0f;
    float chevronY = 0.0f;
    float chevronW = 0.0f;
    float chevronH = 0.0f;

    bool laneCountDrawn = false;
    float laneCountX = 0.0f;
    float laneCountY = 0.0f;
    float laneCountW = 0.0f;
    float laneCountH = 0.0f;

    float labelX = 0.0f;
    float labelY = 0.0f;
    float labelW = 0.0f;
    float labelH = 0.0f;

    bool sourceLineDrawn = false;
    bool hasSourceText = true; // what the row was laid out for
    float sourceLineY = 0.0f;

    bool console = false; ///< laid out as the new look's header; the fields below are set
    float centreY = 0.0f; ///< what its knobs, keys and light stand on
    float recordX = 0.0f;
    float controls = 0.0f; ///< the column width it was laid out for
    float wellW = 0.0f, volumeX = 0.0f;
    float panX = 0.0f, panY = 0.0f;                    ///< the knob's middle; panX 0: no room for it
    float insertX = 0.0f, insertY = 0.0f, insertW = 0.0f; ///< its left edge and middle; insertW 0: no room for it
    float meterX = 0.0f, meterY = 0.0f, meterW = 0.0f, meterH = 0.0f;
    float valuesY = 0.0f; ///< the middle of the line with the exact volume and pan; 0: no room for it
    float button = HeaderMetrics::kButton;

    /// Optical centre of the name text: what the track-number marker aligns to (SPEC 3 §3.2).
    float nameCentreY = 0.0f;
};

inline HeaderRowLayout computeRow(const HeaderRowInput& in) {
    using namespace HeaderMetrics;

    HeaderRowLayout out;
    const float h = std::max(0.0f, in.rowHeight);
    const float controls = std::max(kMinControlsWidth, std::max(0.0f, in.controlsWidth));

    if (in.console && controls >= kConsoleWidth) {
        out.console = true;
        out.hasSourceText = in.hasSourceText;
        out.controls = controls;
        // Across: what fits stands beside the name, and what is left over goes to the name.
        const bool panBeside = controls >= kConsolePanWidth, insertBeside = controls >= kConsoleInsertWidth;
        const float spare = std::floor(controls - (insertBeside ? kConsoleInsertWidth : panBeside ? kConsolePanWidth : kConsoleWidth));
        out.wellW = kConsoleWellW + spare;
        out.volumeX = 158.0f + spare;
        const float wellRight = kConsoleWellX + out.wellW;
        out.meterW = insertBeside ? 11.0f : 7.0f;
        out.meterX = (insertBeside ? 285.0f : panBeside ? 212.0f : 181.0f) + spare;
        out.buttonsX = std::floor(controls) - 50.0f;
        // Down: a taller row gets what did not fit across, then the values. The whole block stays in the middle of the row.
        const float room = h - 7.0f - kConsoleBlock;
        const bool tools = !in.nested && !insertBeside && room >= kConsoleToolsLine;
        const bool values = !in.nested && room >= kConsoleValuesLine + (insertBeside ? 0.0f : kConsoleToolsLine);
        const float below = (tools ? kConsoleToolsLine : 0.0f) + (values ? kConsoleValuesLine : 0.0f);
        out.centreY = std::floor((h - 1.0f - below) * 0.5f);
        const float toolsY = out.centreY + kConsoleBlock * 0.5f + 17.0f;
        if (panBeside) {
            out.panX = 195.0f + spare;
            out.panY = out.centreY;
        } else if (tools) {
            out.panX = kConsoleWellX + 16.0f; // under the record light
            out.panY = toolsY;
        }
        if (insertBeside) {
            out.insertX = 214.0f + spare;
            out.insertY = out.centreY;
            out.insertW = kConsoleInsertW;
        } else if (tools) {
            out.insertX = panBeside ? kConsoleWellX : kConsoleNameX + 8.0f;
            out.insertY = toolsY;
            out.insertW = wellRight - out.insertX;
        }
        if (values) out.valuesY = out.centreY + kConsoleBlock * 0.5f + (tools ? kConsoleToolsLine : 0.0f) + 10.0f;
        out.meterH = std::min(35.0f, std::max(10.0f, h - 11.0f)) + below;
        out.meterY = out.centreY + below * 0.5f;
        out.button = kConsoleButton;
        out.buttonsY = out.centreY - kConsoleButton * 0.5f;
        out.recordX = kConsoleNameX - kConsoleButton; // its light is drawn at 44; the click area stops where the name starts
        out.labelX = kConsoleNameX + (in.nested ? kNestedPrefixWidth : 0.0f);
        float right = in.nested ? out.buttonsX - kLabelGutter : out.volumeX - 16.0f;
        if (in.showChevron) {
            out.chevronDrawn = true;
            out.chevronW = 16.0f;
            out.chevronH = std::min(kChevronHeight, h);
            out.chevronX = right - out.chevronW;
            out.chevronY = std::round(out.centreY - out.chevronH * 0.5f);
            right = out.chevronX;
        }
        out.labelW = std::max(0.0f, right - out.labelX);
        out.sourceLineDrawn = in.hasSourceText && showsSourceLine(h);
        out.labelH = 18.0f;
        out.nameCentreY = out.centreY - (out.sourceLineDrawn ? 7.0f : 0.0f);
        out.labelY = out.nameCentreY - out.labelH * 0.5f;
        out.sourceLineY = out.centreY + 2.0f;
        return out;
    }

    // --- right-hand cluster: M/S/R (nested rows carry M/S only) ---------------------------------------------
    const int numButtons = in.nested ? 2 : 3;
    const float buttonsTotal = static_cast<float>(numButtons) * kButton + static_cast<float>(numButtons - 1) * kButtonGap;
    const float chromeIndent = in.nested ? kNestedLaneIndent : 0.0f;
    out.buttonsX = controls - kRightPad - buttonsTotal - chromeIndent;
    out.buttonsY = std::round((h - kButton) * 0.5f);

    // --- label band -------------------------------------------------------------------------------------------
    out.labelX = kLeftPad + kTrackNumberWidth + kNumberNameGap + (in.nested ? kNestedPrefixWidth : 0.0f);

    // Slots are placed from the buttons leftwards, but only while the name keeps its floor. The counter is the
    // first to go: a 3-lane track already shows the chevron that reveals them.
    const float available = out.buttonsX - kLabelGutter - out.labelX;
    const float chevronSlot = kRegionGap + kChevronWidth;
    const float counterSlot = kRegionGap + in.laneCountWidth;

    if (in.showLaneCount) {
        const float needed = counterSlot + (in.showChevron ? chevronSlot : 0.0f);
        out.laneCountDrawn = available - needed >= kMinNameWidth;
    }
    if (in.showChevron) {
        const float needed = chevronSlot + (out.laneCountDrawn ? counterSlot : 0.0f);
        out.chevronDrawn = available - needed >= kMinNameWidth;
    }

    float cursor = out.buttonsX;
    if (out.laneCountDrawn) {
        out.laneCountW = in.laneCountWidth;
        out.laneCountX = cursor - kRegionGap - out.laneCountW;
        cursor = out.laneCountX;
    }
    if (out.chevronDrawn) {
        out.chevronW = kChevronWidth;
        out.chevronH = std::min(kChevronHeight, h);
        out.chevronX = cursor - kRegionGap - out.chevronW;
        out.chevronY = std::round((h - out.chevronH) * 0.5f);
        cursor = out.chevronX;
    }

    out.labelW = std::max(0.0f, cursor - kLabelGutter - out.labelX);

    // --- vertical: name (and the second line under it) as one block, centred in the row ------------------------
    const float nameLineHeight = std::min(in.nameLineHeight, std::max(kMinNameHeight, h));
    float nameH = nameLineHeight;
    out.hasSourceText = in.hasSourceText;
    // An empty track has no second line. Its room used to be kept anyway, which put the name 7 px above its own M S R.
    if (in.hasSourceText && showsSourceLine(h) && h >= kMinNameHeight + kSourceLineGap + kSourceLineHeight) {
        nameH = std::min(nameLineHeight, h - kSourceLineGap - kSourceLineHeight);
        out.sourceLineDrawn = true;
    }
    nameH = std::max(kMinNameHeight, nameH);
    const float block = nameH + (out.sourceLineDrawn ? kSourceLineGap + kSourceLineHeight : 0.0f);
    out.labelY = std::round((h - block) * 0.5f);
    out.labelH = nameH;
    out.nameCentreY = out.labelY + nameH * 0.5f;
    out.sourceLineY = out.labelY + nameH + kSourceLineGap;

    // The counter is chrome, not text: it sits on the row's centre next to M/S/R whatever the name is doing.
    out.laneCountH = nameH;
    out.laneCountY = std::round((h - nameH) * 0.5f);

    return out;
}

} // namespace TrackHeader
} // namespace Audio
} // namespace Aestra

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Where a timeline row header puts its pieces (TrackHeaderLayout.h). The regression: at the shipped controls width
// the name label was given a 40 px floor it did not have room for, so it was drawn across the expansion chevron,
// and on tall rows it was lifted by a hard-coded offset that put its text 11 px above the rest of the row.
//
// Pins the three rules the layout promises:
//   1. no two regions overlap, at any controls width or row height;
//   2. the chevron and the lane counter sit on the row's vertical centre;
//   3. the name's block (name, and the second line under it) is centred in the row and never leaves it.
// Logo-free and renderer-free on purpose: this is arithmetic, and it has to hold at sizes nobody screenshots.

#include "TrackHeaderLayout.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>

namespace {

using Aestra::Audio::TrackHeader::HeaderMetrics::kMinNameWidth;
using Aestra::Audio::TrackHeader::HeaderRowInput;
using Aestra::Audio::TrackHeader::HeaderRowLayout;
using Aestra::Audio::TrackHeader::computeRow;

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "  FAIL: " << message << "\n";
        ++failures;
    }
}

bool overlaps(float aX, float aW, float bX, float bW) {
    return aW > 0.0f && bW > 0.0f && aX < bX + bW && bX < aX + aW;
}

HeaderRowInput row(float height, float width, bool nested, bool chevron, bool counter) {
    HeaderRowInput in;
    in.rowHeight = height;
    in.controlsWidth = width;
    in.nested = nested;
    in.showChevron = chevron;
    in.showLaneCount = counter;
    in.nameLineHeight = 26.0f;
    return in;
}

void testRegionsNeverOverlap() {
    int checked = 0;
    for (float width = 160.0f; width <= 460.0f; width += 4.0f) {
        for (float height = 24.0f; height <= 160.0f; height += 2.0f) {
            for (int flags = 0; flags < 8; ++flags) {
                const bool nested = (flags & 1) != 0;
                const bool chevron = (flags & 2) != 0;
                const bool counter = (flags & 4) != 0;
                const HeaderRowLayout l = computeRow(row(height, width, nested, chevron, counter));
                ++checked;
                const std::string at = " (w=" + std::to_string(width) + " h=" + std::to_string(height) + " nested=" +
                                       std::to_string(nested) + " chevron=" + std::to_string(chevron) +
                                       " counter=" + std::to_string(counter) + ")";
                expect(!overlaps(l.labelX, l.labelW, l.chevronX, l.chevronDrawn ? l.chevronW : 0.0f),
                       "name overlaps the chevron" + at);
                expect(!overlaps(l.labelX, l.labelW, l.laneCountX, l.laneCountDrawn ? l.laneCountW : 0.0f),
                       "name overlaps the lane counter" + at);
                expect(!overlaps(l.chevronX, l.chevronW, l.laneCountX, l.laneCountDrawn ? l.laneCountW : 0.0f),
                       "chevron overlaps the lane counter" + at);
                expect(l.labelY >= 0.0f && l.labelY + l.labelH <= height + 0.001f,
                       "name block leaves the row" + at);
                if (l.sourceLineDrawn) {
                    expect(l.sourceLineY + 12.0f <= height + 0.001f, "second line leaves the row" + at);
                }
                if (l.chevronDrawn) {
                    const float centre = l.chevronY + l.chevronH * 0.5f;
                    expect(std::abs(centre - height * 0.5f) <= 0.5f, "chevron off the row centre" + at);
                }
                if (l.laneCountDrawn) {
                    const float centre = l.laneCountY + l.laneCountH * 0.5f;
                    expect(std::abs(centre - height * 0.5f) <= 0.5f, "lane counter off the row centre" + at);
                }
                expect(l.buttonsX + 3.0f * 24.0f <= width + 0.001f, "buttons leave the control area" + at);
            }
        }
    }
    std::cout << "  checked " << checked << " header geometries\n";
}

void testShippedWidthGivesTheNameRoom() {
    // The production header: 236 px of controls, a multi-lane track row at the default 46 px height.
    const HeaderRowLayout l = computeRow(row(46.0f, 236.0f, false, true, true));
    expect(l.chevronDrawn, "chevron is placed at the shipped width");
    // 236 px does not hold name + chevron + "N LANES" without starving the name, so the counter — the one piece the
    // chevron already implies — is the one that goes. This is the deliberate trade-off, not an accident.
    expect(!l.laneCountDrawn, "at the shipped width the counter yields to the name");
    expect(l.labelX + l.labelW <= l.chevronX, "name stops before the chevron slot");
    expect(l.labelW >= 60.0f, "name gets a readable width (was a 40 px floor drawn over the chevron)");
    expect(l.labelY + l.labelH <= 46.0f, "name stays inside the row");
    expect(l.chevronX > 110.0f, "chevron moved right of where the overlap was, not into it");

    const HeaderRowLayout wide = computeRow(row(46.0f, 320.0f, false, true, true));
    expect(wide.laneCountDrawn && wide.chevronDrawn, "both slots return on a wider header");
    expect(wide.labelW >= kMinNameWidth, "name keeps its floor on a wider header");
}

void testChevronsPresenceDoesNotMoveTheName() {
    for (float height = 28.0f; height <= 120.0f; height += 2.0f) {
        const HeaderRowLayout with = computeRow(row(height, 236.0f, false, true, false));
        const HeaderRowLayout without = computeRow(row(height, 236.0f, false, false, false));
        expect(with.labelY == without.labelY, "chevron changes the name's y at h=" + std::to_string(height));
        expect(with.nameCentreY == without.nameCentreY,
               "chevron changes the name's optical centre at h=" + std::to_string(height));
        expect(with.labelH == without.labelH, "chevron changes the name's height at h=" + std::to_string(height));
    }
}

void testNameIsCentred() {
    // A single-line row (too short for the second line) centres the name text on the row itself.
    for (float height = 28.0f; height < 34.0f; height += 1.0f) {
        const HeaderRowLayout l = computeRow(row(height, 236.0f, false, true, false));
        expect(!l.sourceLineDrawn, "no second line below 34 px at h=" + std::to_string(height));
        expect(std::abs(l.nameCentreY - height * 0.5f) <= 0.5f,
               "single-line name off centre at h=" + std::to_string(height));
    }

    // A two-line row centres name + second line as ONE block: the block's middle is the row's middle.
    for (float height = 34.0f; height <= 160.0f; height += 1.0f) {
        const HeaderRowLayout l = computeRow(row(height, 236.0f, false, true, false));
        expect(l.sourceLineDrawn, "second line drawn at h=" + std::to_string(height));
        const float blockTop = l.labelY;
        const float blockBottom = l.sourceLineY + 12.0f;
        expect(std::abs((blockTop + blockBottom) * 0.5f - height * 0.5f) <= 1.0f,
               "name block off centre at h=" + std::to_string(height));
        expect(l.nameCentreY > blockTop && l.nameCentreY < blockBottom, "name centre inside the block");
    }
}

void testCounterYieldsBeforeTheName() {
    // Narrowing the header must never buy the counter width the name needs; the counter is the piece that goes.
    const HeaderRowLayout wide = computeRow(row(46.0f, 320.0f, false, true, true));
    expect(wide.laneCountDrawn, "counter shown when there is room");
    expect(wide.chevronDrawn, "chevron shown when there is room");

    const HeaderRowLayout narrow = computeRow(row(46.0f, 220.0f, false, true, true));
    expect(!narrow.laneCountDrawn, "counter dropped when the name would starve");
    expect(narrow.chevronDrawn, "chevron kept: it is how the hidden lanes are reached");
    expect(narrow.labelW >= kMinNameWidth, "name keeps its floor when the counter goes");

    // Nested rows indent their name under the track's and carry two buttons; the chevron is never theirs.
    const HeaderRowLayout nested = computeRow(row(46.0f, 236.0f, true, false, false));
    expect(nested.labelX > wide.labelX, "nested name is indented");
    expect(!nested.chevronDrawn, "nested rows have no chevron slot");
    expect(nested.labelW >= kMinNameWidth, "nested name keeps its floor");
}

void testSymmetryIsOrdered() {
    // Slots sit right to left: buttons, counter, chevron, then the name. Nothing may cross the buttons' left edge.
    const HeaderRowLayout l = computeRow(row(46.0f, 360.0f, false, true, true));
    expect(l.laneCountX > l.chevronX, "counter right of the chevron");
    expect(l.chevronX > l.labelX + l.labelW, "chevron right of the name");
    expect(l.buttonsX > l.laneCountX + l.laneCountW, "buttons right of the counter");
}

// Owner, 2026-12-22: "the M and S are not centered". An empty track kept room for a second line it does not have.
void testALoneNameIsLevelWithItsButtons() {
    using Aestra::Audio::TrackHeader::HeaderMetrics::kButton;
    for (float height = 24.0f; height <= 160.0f; height += 2.0f) {
        HeaderRowInput in = row(height, 236.0f, false, false, false);
        in.hasSourceText = false;
        const HeaderRowLayout l = computeRow(in);
        expect(!l.sourceLineDrawn && std::fabs(l.nameCentreY - (l.buttonsY + kButton * 0.5f)) <= 1.0f,
               "a name with nothing under it is level with M S R at row height " + std::to_string(height));
    }
}

/// The new look's header: name, chevron, knobs, inserts, meter and buttons in that order, none over another, at every width
/// and height; more of them as the column gets wider or the row taller; and the plain header when the column is too narrow.
void testTheConsoleHeader() {
    namespace HM = Aestra::Audio::TrackHeader::HeaderMetrics;
    for (float width = HM::kConsoleWidth; width <= 480.0f; width += 1.0f) {
        for (float height = 30.0f; height <= 160.0f; height += 2.0f) {
            for (int flags = 0; flags < 8; ++flags) {
                HeaderRowInput in = row(height, width, (flags & 1) != 0, (flags & 2) != 0, false);
                in.console = true;
                in.hasSourceText = (flags & 4) != 0;
                const HeaderRowLayout l = computeRow(in);
                const std::string at = " at " + std::to_string(width) + " x " + std::to_string(height) + ", case " + std::to_string(flags);
                expect(l.console, "the wide column gets the new header" + at);
                expect(l.labelW >= kMinNameWidth, "the name keeps its room" + at);
                const float end = in.nested ? l.buttonsX : l.volumeX - HM::kConsoleVolumeR;
                expect(l.labelX + l.labelW <= end, "the name stops before the next control" + at);
                if (l.chevronDrawn) {
                    expect(!overlaps(l.labelX, l.labelW, l.chevronX, l.chevronW), "the chevron is clear of the name" + at);
                    expect(l.chevronX + l.chevronW <= end, "the chevron is clear of the next control" + at);
                }
                expect(l.buttonsX + 2.0f * l.button + 2.0f <= width - 3.0f, "S stays on the card" + at);
                expect(l.buttonsY >= 0.0f && l.buttonsY + l.button <= height, "the keys stay in the row" + at);
                if (in.nested) continue;
                expect(l.recordX + l.button <= l.labelX, "the record light is clear of the name" + at);
                const float well = HM::kConsoleWellX + l.wellW, foot = l.centreY + HM::kConsoleBlock * 0.5f;
                expect(l.volumeX + HM::kConsoleVolumeR < well, "volume is in the well" + at);
                expect(well < l.meterX && l.meterX + l.meterW < l.buttonsX, "the meter is between the well and M" + at);
                expect(l.meterY - l.meterH * 0.5f >= 0.0f && l.meterY + l.meterH * 0.5f <= height, "the meter stays in the row" + at);
                float line = foot; // what has been used, going down
                const bool panBeside = l.panX > well;
                if (panBeside) expect(l.panX - HM::kConsolePanR > well && l.panX + HM::kConsolePanR < l.meterX, "pan has its place" + at);
                if (l.insertW > 0.0f && l.insertX > well) {
                    expect(l.panX + HM::kConsolePanR < l.insertX && l.insertX + l.insertW < l.meterX, "the inserts have their place" + at);
                } else if (l.insertW > 0.0f) {
                    expect(l.insertW >= HM::kConsoleInsertW, "the inserts are no smaller under the name" + at);
                    expect(l.insertY - 11.5f >= line, "the inserts are clear of the name" + at);
                    if (!panBeside) expect(l.panY - HM::kConsolePanR >= line && l.panX + HM::kConsolePanR < l.insertX, "pan is clear of the name and the inserts" + at);
                    line = l.insertY + HM::kConsolePanR;
                }
                if (l.valuesY > 0.0f) {
                    expect(l.valuesY - 5.5f >= line, "the values are clear of the line above" + at);
                    line = l.valuesY + 5.5f;
                }
                if (height >= 46.0f) expect(line <= height - 2.0f, "nothing falls out of the row" + at);
            }
        }
    }
    const auto at = [](float width, float height) {
        HeaderRowInput in = row(height, width, false, false, false);
        in.console = true;
        return computeRow(in);
    };
    const auto shows = [](const HeaderRowLayout& l) { return (l.panX > 0.0f ? 1 : 0) + (l.insertW > 0.0f ? 1 : 0) + (l.valuesY > 0.0f ? 1 : 0); };
    expect(shows(at(HM::kConsoleWidth, 46.0f)) == 0, "the narrow header has the name, volume, meter, M and S");
    expect(at(HM::kConsolePanWidth, 46.0f).panX > 0.0f && shows(at(HM::kConsolePanWidth, 46.0f)) == 1, "wider brings pan");
    expect(at(HM::kConsoleInsertWidth, 46.0f).insertW > 0.0f, "wider still brings the inserts");
    expect(shows(at(HM::kConsoleWidth, 76.0f)) == 2, "taller brings pan and the inserts under the name");
    expect(shows(at(HM::kConsoleWidth, 94.0f)) == 3, "taller still brings the values");
    for (float height = 46.0f; height <= 160.0f; height += 1.0f)
        for (float width = HM::kConsoleWidth; width <= 480.0f; width += 1.0f)
            expect(shows(at(width + 1.0f, height)) >= shows(at(width, height)) && shows(at(width, height + 1.0f)) >= shows(at(width, height)),
                   "growing a header never hides anything");
    expect(!at(236.0f, 46.0f).console, "a narrow column keeps the plain header");
}

} // namespace

int main() {
    std::cout << "[0] the new look's header keeps its order\n";
    testTheConsoleHeader();
    testALoneNameIsLevelWithItsButtons();
    std::cout << "[1] no region ever overlaps another\n";
    testRegionsNeverOverlap();
    std::cout << "[2] the shipped width leaves the name room\n";
    testShippedWidthGivesTheNameRoom();
    std::cout << "[3] the chevron does not move the name vertically\n";
    testChevronsPresenceDoesNotMoveTheName();
    std::cout << "[4] the name (and its second line) is centred in the row\n";
    testNameIsCentred();
    std::cout << "[5] the counter yields before the name\n";
    testCounterYieldsBeforeTheName();
    std::cout << "[6] slot order is fixed\n";
    testSymmetryIsOrdered();

    if (failures == 0) {
        std::cout << "[PASS] TrackHeaderLayoutTest\n";
    } else {
        std::cout << "[FAIL] TrackHeaderLayoutTest (" << failures << " failures)\n";
    }
    return failures == 0 ? 0 : 1;
}

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// V8-A2: how an automation lane reads and draws several curves. Each target has
// its own value range (Pan is -1…+1, as the engine applies it), and a press can
// reach the points of every visible curve, the edited curve's first.

#include "AutomationLaneEditing.h"

#include <cmath>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

using namespace Aestra::Audio;

namespace {

int g_failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        std::cout << "[FAIL] " << message << '\n';
        ++g_failures;
    }
}

bool isClose(double a, double b) { return std::fabs(a - b) < 1e-6; } // float point values carry ~1e-7

void testValueRanges() {
    check(isClose(automationValueAtHeight(AutomationTarget::Volume, 0.0), 0.0), "volume: bottom is silence");
    check(isClose(automationValueAtHeight(AutomationTarget::Volume, 1.0), 1.0), "volume: top is unity");
    check(isClose(automationValueAtHeight(AutomationTarget::Pan, 0.0), -1.0), "pan: bottom is hard left");
    check(isClose(automationValueAtHeight(AutomationTarget::Pan, 0.5), 0.0), "pan: the middle is centre");
    check(isClose(automationValueAtHeight(AutomationTarget::Pan, 1.0), 1.0), "pan: top is hard right");
    check(isClose(automationHeightOfValue(AutomationTarget::Pan, -0.5), 0.25), "pan draws on its own range");
    check(isClose(automationHeightOfValue(AutomationTarget::Volume, 0.25), 0.25), "volume draws on 0…1");
    for (double f : {0.0, 0.2, 0.5, 0.9, 1.0}) {
        check(isClose(automationHeightOfValue(AutomationTarget::Pan, automationValueAtHeight(AutomationTarget::Pan, f)), f),
              "pan: height -> value -> height round-trips");
    }
    check(isClose(automationValueAtHeight(AutomationTarget::Pan, 1.7), 1.0) &&
              isClose(automationHeightOfValue(AutomationTarget::Volume, -3.0), 0.0),
          "outside the lane clamps to the range");
}

void testCurvesByTarget() {
    std::vector<AutomationCurve> curves;
    check(automationCurveIndexFor(curves, AutomationTarget::Volume) == -1, "an empty lane has no volume curve");
    curves.push_back(makeAutomationCurve(AutomationTarget::Pan));
    curves.push_back(makeAutomationCurve(AutomationTarget::Volume));
    check(automationCurveIndexFor(curves, AutomationTarget::Volume) == 1, "volume is found where it is, not at 0");
    check(automationCurveIndexFor(curves, AutomationTarget::Pan) == 0, "and pan likewise");
    check(curves[0].getDefaultValue() == 0.0f, "a new pan curve rests at centre");
    check(curves[1].getDefaultValue() == 1.0f, "a new volume curve rests at unity");
}

void testHitReachesEveryCurve() {
    std::vector<AutomationCurve> curves{makeAutomationCurve(AutomationTarget::Volume),
                                        makeAutomationCurve(AutomationTarget::Pan)};
    curves[0].addPoint(1.0, 1.0f, 24000.0); // volume point at the top
    curves[1].addPoint(1.0, 0.0f, 24000.0); // pan point at centre
    curves[1].addPoint(4.0, -1.0f, 24000.0); // pan point at the bottom
    // 100 px per beat, lane 0..100 px high.
    auto screenOf = [&](int c, const AutomationPoint& p) {
        const auto t = curves[static_cast<size_t>(c)].getAutomationTarget();
        return std::pair<float, float>{static_cast<float>(p.beat * 100.0),
                                       static_cast<float>((1.0 - automationHeightOfValue(t, p.value)) * 100.0)};
    };

    auto hit = hitAutomationPoint(curves, 0, 100.0f, 50.0f, 12.0f, screenOf);
    check(hit.curve == 1 && hit.point == 0, "a press on a pan point reaches pan while volume is edited");
    hit = hitAutomationPoint(curves, 0, 400.0f, 100.0f, 12.0f, screenOf);
    check(hit.curve == 1 && hit.point == 1, "pan's -1 is drawn at the bottom and hit there");
    hit = hitAutomationPoint(curves, 0, 100.0f, 0.0f, 12.0f, screenOf);
    check(hit.curve == 0 && hit.point == 0, "the volume point is still hit");
    check(!hitAutomationPoint(curves, 0, 250.0f, 50.0f, 12.0f, screenOf).found(), "empty space hits nothing");

    // Where two curves share a spot, the edited one wins.
    curves[0].addPoint(4.0, 0.0f, 24000.0); // volume 0 is also drawn at the bottom
    hit = hitAutomationPoint(curves, 1, 400.0f, 100.0f, 12.0f, screenOf);
    check(hit.curve == 1, "overlapping points: the edited curve (pan) wins");
    hit = hitAutomationPoint(curves, 0, 400.0f, 100.0f, 12.0f, screenOf);
    check(hit.curve == 0, "and with volume edited, volume wins");
}

void testSelection() {
    std::vector<AutomationCurve> curves{makeAutomationCurve(AutomationTarget::Volume),
                                        makeAutomationCurve(AutomationTarget::Pan)};
    curves[0].addPoint(0.0, 1.0f, 24000.0);
    curves[0].addPoint(4.0, 0.5f, 24000.0);
    curves[1].addPoint(2.0, 0.0f, 24000.0);
    selectAutomationPoint(curves, 0, 0, false);
    check(curves[0].getPoints()[0].selected && selectedAutomationPointCount(curves) == 1, "a press selects one point");
    selectAutomationPoint(curves, 1, 0, true);
    check(selectedAutomationPointCount(curves) == 2, "Shift adds a point, across curves");
    selectAutomationPoint(curves, 0, 0, true);
    check(!curves[0].getPoints()[0].selected && selectedAutomationPointCount(curves) == 1, "Shift again takes it out");
    selectAutomationPoint(curves, 0, 1, false);
    check(curves[0].getPoints()[1].selected && selectedAutomationPointCount(curves) == 1,
          "a plain press replaces the selection on every curve");
    selectAutomationPoint(curves, 0, 9, false);
    check(selectedAutomationPointCount(curves) == 1, "an index past the end changes nothing");
}

// V82-T1: what an automation row's header says.
void testHeaderLabels() {
    check(automationTargetLabel(AutomationTarget::Volume) == "Volume", "header names volume");
    check(automationTargetLabel(AutomationTarget::Pan) == "Pan", "header names pan");
    check(automationValueLabel(AutomationTarget::Volume, 1.0) == "0.0 dB", "unity volume reads 0.0 dB");
    check(automationValueLabel(AutomationTarget::Volume, 0.5) == "-6.0 dB", "half gain reads -6.0 dB");
    check(automationValueLabel(AutomationTarget::Volume, 0.7) == "-3.1 dB", "0.7 reads -3.1 dB (board 8)");
    check(automationValueLabel(AutomationTarget::Volume, 0.0) == "-\xE2\x88\x9E dB", "silence reads -inf dB");
    check(automationValueLabel(AutomationTarget::Pan, 0.0) == "C", "centre pan reads C");
    check(automationValueLabel(AutomationTarget::Pan, -0.4) == "L 40", "pan left in percent");
    check(automationValueLabel(AutomationTarget::Pan, 0.25) == "R 25", "pan right in percent");
}

// Prompt 1 (automation editing coherence): marquee select, Delete-key removal,
// group drag with neighbour clamping, select-all/clear, tension presets, and
// the selected-point size. Behavioural intent, expressed through the pure
// helpers in AutomationLaneEditing.h that the lane gestures are built on.
void testMarqueeSelect() {
    AutomationCurve curve = makeAutomationCurve(AutomationTarget::Volume);
    for (auto [b, v] : {std::pair{0.0, 0.2f}, {2.0, 0.4f}, {4.0, 0.6f}, {6.0, 0.8f}, {8.0, 1.0f}})
        curve.addPoint(b, v, 24000.0);

    const auto rect = makeAutomationMarqueeRect(1.0, 0.3, 5.0, 0.7);
    check(selectAutomationPointsInMarquee(curve, rect, false) == 2, "marquee selects exactly the two points inside");
    check(!curve.getPoints()[0].selected && curve.getPoints()[1].selected && curve.getPoints()[2].selected &&
              !curve.getPoints()[3].selected && !curve.getPoints()[4].selected,
          "marquee: beats 2 and 4 inside, 0/6/8 outside");

    // Edges are inclusive: a rect cornered exactly on two points takes both.
    const auto edges = makeAutomationMarqueeRect(4.0, 0.6, 2.0, 0.4); // reversed corners normalize
    check(selectAutomationPointsInMarquee(curve, edges, false) == 2 && curve.getPoints()[1].selected &&
              curve.getPoints()[2].selected,
          "marquee edges are inclusive and corner order does not matter");

    // Extend adds to a live selection; replace clears it first.
    curve.getPoints()[0].selected = true;
    check(selectAutomationPointsInMarquee(curve, rect, true) == 3, "Ctrl+Shift marquee adds to the selection");
    check(selectAutomationPointsInMarquee(curve, rect, false) == 2 && !curve.getPoints()[0].selected,
          "a plain marquee replaces the selection");
}

void testDeleteSelectedPoints() {
    std::vector<AutomationCurve> curves{makeAutomationCurve(AutomationTarget::Volume),
                                        makeAutomationCurve(AutomationTarget::Pan)};
    for (double b : {0.0, 2.0, 4.0, 6.0})
        curves[0].addPoint(b, 0.5f, 24000.0);
    curves[1].addPoint(1.0, 0.0f, 24000.0);
    curves[1].addPoint(3.0, 0.0f, 24000.0);
    curves[0].getPoints()[1].selected = curves[0].getPoints()[2].selected = true;
    curves[1].getPoints()[0].selected = true;

    check(deleteSelectedAutomationPoints(curves, 0) == 2, "delete on one curve removes its two selected points");
    check(curves[0].getPoints().size() == 2 && curves[0].getPoints()[0].beat == 0.0 &&
              curves[0].getPoints()[1].beat == 6.0,
          "only the unselected points remain, in order");
    check(deleteSelectedAutomationPoints(curves, -1) == 1, "lane-wide delete then takes the other curve's point");
    check(curves[1].getPoints().size() == 1 && curves[1].getPoints()[0].beat == 3.0, "the unselected pan point stays");
    check(deleteSelectedAutomationPoints(curves, -1) == 0, "deleting with nothing selected removes nothing");
}

void testSelectAllClearAndTension() {
    AutomationCurve curve = makeAutomationCurve(AutomationTarget::Volume);
    curve.addPoint(0.0, 0.2f, 24000.0, 0.9f);
    curve.addPoint(2.0, 0.4f, 24000.0, 0.9f);
    curve.addPoint(4.0, 0.6f, 24000.0, 0.9f);

    selectAllAutomationPoints(curve);
    check(selectedAutomationPointCount({curve}) == 3, "select-all selects every point on the curve");

    curve.getPoints()[1].selected = false;
    setSelectedAutomationTension(curve, kAutomationStraightTension);
    check(curve.getPoints()[0].curve == 0.0f && curve.getPoints()[2].curve == 0.0f &&
              curve.getPoints()[1].curve == 0.9f,
          "Straight zeroes the tension of selected points only");
    setSelectedAutomationTension(curve, kAutomationSmoothTension);
    check(curve.getPoints()[0].curve == kAutomationSmoothTension, "Smooth sets the smooth tension on selected points");
    check(kAutomationSmoothTension > kAutomationStraightTension, "Smooth bends where Straight does not");
    setSelectedAutomationTension(curve, 5.0f);
    check(curve.getPoints()[0].curve == 1.0f, "tension presets clamp to the curve's [-1, 1]");

    std::vector<AutomationCurve> curves{curve};
    clearAutomationPointSelection(curves);
    check(selectedAutomationPointCount(curves) == 0, "Escape's clear empties the point selection");

    check(kAutomationSelectedPointRadius == kAutomationPointRadius + 1.5f,
          "a selected point draws 1.5 px larger in radius than an unselected one");
}

// A point at either end of the range used to sit on the row's edge, half of it cut off.
void testRowPositionsLeaveRoomAndRoundTrip() {
    for (const float height : {46.0f, 120.0f, 12.0f}) {
        const float top = 200.0f;
        const float high = automationYOfValue(AutomationTarget::Volume, 1.0, top, height);
        const float low = automationYOfValue(AutomationTarget::Volume, 0.0, top, height);
        check(high > top && low < top + height && high < low, "both ends of the range sit inside the row");
        if (height >= 46.0f)
            check(high - top >= kAutomationSelectedPointRadius && top + height - low >= kAutomationSelectedPointRadius,
                  "with room for a whole selected point");
        for (const double v : {0.0, 0.25, 0.5, 1.0}) {
            const float y = automationYOfValue(AutomationTarget::Volume, v, top, height);
            check(isClose(automationFractionAtY(y, top, height), v), "a press on a drawn point reads that point's value");
        }
        check(isClose(automationFractionAtY(top - 50.0f, top, height), 1.0), "above the row is the top value");
        check(isClose(automationFractionAtY(top + height + 50.0f, top, height), 0.0), "below it the bottom value");
    }
}

void testGroupMove() {
    const auto fresh = []() {
        AutomationCurve curve = makeAutomationCurve(AutomationTarget::Volume);
        for (auto [b, v] : {std::pair{0.0, 0.2f}, {2.0, 0.4f}, {4.0, 0.6f}, {6.0, 0.8f}, {8.0, 1.0f}})
            curve.addPoint(b, v, 24000.0);
        curve.getPoints()[1].selected = curve.getPoints()[2].selected = true; // beats 2 and 4
        return curve;
    };

    AutomationCurve curve = fresh();
    moveSelectedAutomationPointsBy(curve, 1.0, 0.1f);
    check(isClose(curve.getPoints()[1].beat, 3.0) && isClose(curve.getPoints()[2].beat, 5.0),
          "group move: both selected points travel together, offsets kept");
    check(isClose(curve.getPoints()[1].value, 0.5) && isClose(curve.getPoints()[2].value, 0.7),
          "group move: values travel by the same delta");
    check(isClose(curve.getPoints()[0].beat, 0.0) && isClose(curve.getPoints()[3].beat, 6.0),
          "group move: unselected neighbours stay put");

    curve = fresh();
    moveSelectedAutomationPointsBy(curve, 10.0, 0.0f); // would cross the beat-6 neighbour
    check(isClose(curve.getPoints()[2].beat, 6.0) && isClose(curve.getPoints()[1].beat, 4.0),
          "group move clamps at the next outside neighbour instead of crossing it");
    moveSelectedAutomationPointsBy(curve, 1.0, 0.0f); // already touching it: must stay clamped
    check(isClose(curve.getPoints()[2].beat, 6.0) && isClose(curve.getPoints()[1].beat, 4.0),
          "a group touching its neighbour stays clamped on the next move");
    moveSelectedAutomationPointsBy(curve, -1.0, 0.0f);
    check(isClose(curve.getPoints()[2].beat, 5.0), "and moves away freely again");

    curve = fresh();
    moveSelectedAutomationPointsBy(curve, -10.0, -10.0f); // would cross beat 0 and silence
    check(isClose(curve.getPoints()[1].beat, 0.0) && isClose(curve.getPoints()[2].beat, 2.0),
          "group move clamps at the previous outside neighbour / beat 0");
    check(isClose(curve.getPoints()[1].value, 0.0) && isClose(curve.getPoints()[2].value, 0.2),
          "group move clamps values to the curve range, offsets kept");

    curve = fresh();
    curve.getPoints()[1].selected = curve.getPoints()[2].selected = false;
    moveSelectedAutomationPointsBy(curve, 2.0, 0.2f);
    check(isClose(curve.getPoints()[1].beat, 2.0) && isClose(curve.getPoints()[1].value, 0.4),
          "group move with no selection is a no-op");
}

} // namespace

// Screen maths is float; a thousandth of a pixel is far below anything drawn.
bool nearf(double a, double b) { return std::fabs(a - b) < 1e-4; }

void testVisibleSegmentSpan() {
    // Lane from x=100 to x=500.
    auto span = visibleSegmentSpan(150.0f, 450.0f, 100.0f, 500.0f);
    check(nearf(span.t0, 0.0) && nearf(span.t1, 1.0), "a segment inside the lane is all visible");
    span = visibleSegmentSpan(-300.0f, 700.0f, 100.0f, 500.0f);
    check(nearf(span.t0, 0.4) && nearf(span.t1, 0.8), "a segment that spans the lane shows only its middle: [0.4, 0.8]");
    check(nearf(-300.0f + (700.0f - -300.0f) * static_cast<float>(span.t0), 100.0) &&
              nearf(-300.0f + (700.0f - -300.0f) * static_cast<float>(span.t1), 500.0),
          "and that middle starts and ends exactly on the lane's edges");
    span = visibleSegmentSpan(-200.0f, 300.0f, 100.0f, 500.0f);
    check(nearf(span.t0, 0.6) && nearf(span.t1, 1.0), "a segment starting off-screen to the left is cut at the lane's left edge");
    span = visibleSegmentSpan(300.0f, 900.0f, 100.0f, 500.0f);
    check(nearf(span.t0, 0.0) && nearf(span.t1, 1.0 / 3.0), "a segment running off to the right is cut at the lane's right edge");
    check(visibleSegmentSpan(-400.0f, -50.0f, 100.0f, 500.0f).empty(), "a segment wholly left of the lane is empty");
    check(visibleSegmentSpan(600.0f, 900.0f, 100.0f, 500.0f).empty(), "a segment wholly right of the lane is empty");
    check(visibleSegmentSpan(300.0f, 300.0f, 100.0f, 500.0f).empty() == false, "a zero-length segment inside the lane is kept");
    check(visibleSegmentSpan(50.0f, 50.0f, 100.0f, 500.0f).empty(), "and one outside it is not");
    check(heldAfter(-900.0f, 100.0f, 500.0f).from == 100.0f, "a last point scrolled off holds its level from the lane's edge, not across the header");
    check(heldAfter(300.0f, 100.0f, 500.0f).from == 300.0f && heldAfter(300.0f, 100.0f, 500.0f).to == 500.0f, "one in view holds from itself");
    check(heldAfter(700.0f, 100.0f, 500.0f).empty(), "one beyond the lane holds nothing in it");
    check(heldBefore(900.0f, 100.0f, 500.0f).to == 500.0f && heldBefore(50.0f, 100.0f, 500.0f).empty(), "and the same before the first");
    // Zoomed in until the points are a million pixels apart: the lane still gets its slice.
    span = visibleSegmentSpan(-500000.0f, 500000.0f, 100.0f, 500.0f);
    check(!span.empty() && nearf(span.t1 - span.t0, 400.0 / 1000000.0), "zoomed far in, the visible slice is tiny but not empty");
}

void testDeltaLabel() {
    const auto V = AutomationTarget::Volume;
    check(automationDeltaLabel(V, 0.5, 0.25) == "+6.0 dB", "volume: twice the gain is +6.0 dB");
    check(automationDeltaLabel(V, 0.25, 0.5) == "-6.0 dB", "and half is -6.0 dB");
    check(automationDeltaLabel(V, 0.5, 0.5) == "0.0 dB", "equal levels read 0.0 dB, never -0.0");
    check(automationDeltaLabel(V, 0.7079, 0.7071) == "0.0 dB", "a hair apart (< 0.05 dB) reads 0.0 dB");
    check(automationDeltaLabel(V, 1.0, 0.0) == "+\xE2\x88\x9E dB", "a node above silence is +infinity dB");
    check(automationDeltaLabel(V, 0.0, 1.0) == "-\xE2\x88\x9E dB", "a silent node against a sounding one is -infinity dB");
    check(automationDeltaLabel(V, 0.0, 0.0) == "0.0 dB", "silence against silence is 0.0 dB");
    check(automationDeltaLabel(AutomationTarget::Pan, 0.4, -0.1) == "+50", "pan: percent points of full, signed");
    check(automationDeltaLabel(AutomationTarget::Pan, -0.8, 0.0) == "-80", "pan: toward the left is negative");
    check(automationDeltaLabel(AutomationTarget::Pan, 0.25, 0.25) == "0", "pan: no difference is 0");
}

void testHeaderReadout() {
    AutomationCurve curve = makeAutomationCurve(AutomationTarget::Volume);
    constexpr double kSamplesPerBeat = 24000.0; // 120 bpm at 48 kHz
    curve.addPoint(0.0, 1.0f, kSamplesPerBeat);
    curve.addPoint(4.0, 0.5f, kSamplesPerBeat);
    curve.addPoint(8.0, 0.25f, kSamplesPerBeat);

    auto r = automationHeaderReadout(&curve, 1.0, 2.0);
    check(!r.isNode && nearf(r.value, 0.75), "no node selected: the level at the playhead (halfway down the first slope)");
    auto& points = curve.getPoints();
    points[1].selected = true;
    r = automationHeaderReadout(&curve, 1.0, 2.0);
    check(r.isNode && nearf(r.value, 0.5), "one node selected: that node's level, wherever the playhead is");
    points[1].value = 0.3;
    r = automationHeaderReadout(&curve, 1.0, 2.0);
    check(r.isNode && nearf(r.value, 0.3), "and it follows the node as it is dragged");
    points[2].selected = true;
    r = automationHeaderReadout(&curve, 1.0, 6.0);
    check(!r.isNode, "two nodes selected: back to the playhead level, there is no single node to name");
    points[1].selected = points[2].selected = false;
    check(!automationHeaderReadout(&curve, 1.0, 0.0).isNode, "deselected: the playhead again");
    check(!automationHeaderReadout(nullptr, 0.7, 3.0).isNode && nearf(automationHeaderReadout(nullptr, 0.7, 3.0).value, 0.7),
          "no curve yet: the default level, not a node");
    // The delta: against the previous node, or the next when it is the first, nothing when it is the only one.
    points[0].selected = points[1].selected = points[2].selected = false;
    points[1].selected = true; // value 0.3 now (dragged above), previous node 1.0
    r = automationHeaderReadout(&curve, 1.0, 0.0);
    check(r.isNode && r.delta == "-10.5 dB vs prev", "a middle node compares with the previous one: 0.3 against 1.0 is -10.5 dB");
    points[1].selected = false;
    points[0].selected = true; // value 1.0, next node 0.3
    r = automationHeaderReadout(&curve, 1.0, 0.0);
    check(r.isNode && r.delta == "+10.5 dB vs next", "the first node has no previous one, so it compares with the next");
    points[0].selected = false;
    points[2].selected = true; // value 0.25, previous 0.3
    r = automationHeaderReadout(&curve, 1.0, 0.0);
    check(r.delta == "-1.6 dB vs prev", "the last node compares with the one before it");
    points[2].selected = false;
    check(automationHeaderReadout(&curve, 1.0, 0.0).delta.empty(), "no node selected: no delta");
    AutomationCurve lone = makeAutomationCurve(AutomationTarget::Volume);
    lone.addPoint(2.0, 0.5f, kSamplesPerBeat);
    lone.getPoints()[0].selected = true;
    r = automationHeaderReadout(&lone, 1.0, 0.0);
    check(r.isNode && r.delta.empty(), "the only node has nothing to compare with: a level, no delta");

    AutomationCurve empty = makeAutomationCurve(AutomationTarget::Pan);
    const auto e = automationHeaderReadout(&empty, 0.0, 1.0);
    check(!e.isNode && nearf(e.value, 0.0), "a curve with no points: the default level");
}

/// SPEC-033: every knob has a curve of its own.
void testKnobsAreToldApart() {
    const auto gain = AutomationRef::knob(7, 2, "EQ: Band 2 Gain", 0.4f);
    const auto freq = AutomationRef::knob(7, 1, "EQ: Band 2 Freq", 0.5f);
    const auto otherEq = AutomationRef::knob(9, 2, "EQ: Band 2 Gain", 0.4f);
    std::vector<AutomationCurve> curves{makeAutomationCurve(AutomationTarget::Pan), makeAutomationCurve(freq), makeAutomationCurve(gain)};
    check(automationCurveIndexFor(curves, freq) == 1 && automationCurveIndexFor(curves, gain) == 2, "two knobs of one effect have their own curves");
    check(automationCurveIndexFor(curves, otherEq) == -1, "the same knob on another EQ is another knob");
    check(automationCurveIndexFor(curves, AutomationTarget::Pan) == 0 && automationCurveIndexFor(curves, AutomationTarget::Volume) == -1,
          "volume and pan are found as before");
    check(curves[2].deviceInstanceId == 7 && curves[2].paramId == 2 && isClose(curves[2].getValueAtBeat(0.0), 0.4),
          "a new curve is tied to its knob and starts where the knob stands");
    check(AutomationRef::of(curves[2]) == gain && automationTargetLabel(AutomationRef::of(curves[2])) == "EQ: Band 2 Gain",
          "a saved curve gives back its knob and its name");
    auto renamed = gain;
    renamed.name = "Bright";
    renamed.rest = 0.9f;
    check(renamed == gain, "neither its name nor where it stands makes it another knob");
}

int main() {
    testKnobsAreToldApart();
    testDeltaLabel();
    testHeaderReadout();
    testVisibleSegmentSpan();
    testValueRanges();
    testCurvesByTarget();
    testHitReachesEveryCurve();
    testSelection();
    testHeaderLabels();
    testMarqueeSelect();
    testDeleteSelectedPoints();
    testSelectAllClearAndTension();
    testRowPositionsLeaveRoomAndRoundTrip();
    testGroupMove();
    if (g_failures == 0) {
        std::cout << "AutomationLaneEditingTest: all passed\n";
        return 0;
    }
    std::cout << "AutomationLaneEditingTest: " << g_failures << " failure(s)\n";
    return 1;
}

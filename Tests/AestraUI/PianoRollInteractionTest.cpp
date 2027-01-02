// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "Helpers/PianoRollInteraction.h"
#include "Helpers/TimelineGridRenderer.h"
#include "Common/MusicHelpers.h"
#include "Widgets/NUIPianoRollWidgets.h"
#include "Widgets/PianoRollInspector.h"
#include "Widgets/PianoRollWidgetShared.h"
#include "../Support/NullRenderer.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <cassert>
#include <iostream>
#include <optional>
#include <utility>
#include <limits>
#include <vector>

using namespace AestraUI;

static int testsPassed = 0;
static int testsFailed = 0;

#define PASS(msg) do { std::cout << "PASS: " << msg << "\n"; testsPassed++; } while(0)
#define FAIL(msg) do { std::cout << "FAIL: " << msg << "\n"; testsFailed++; } while(0)
#define ASSERT(cond, msg) do { if (!(cond)) { FAIL(msg); return; } } while(0)

// ---------------------------------------------------------------------------
// Test: deleted notes are ignored in hit testing
// MidiNote: pitch, startBeat, durationBeats, velocity, pan, unitId, selected, isDeleted, animationScale
// ---------------------------------------------------------------------------
static void test_deleted_notes_ignored() {
    std::vector<MidiNote> notes;
    // Note at pitch 60, beat 0, duration 1 beat
    // Screen position: nx = startBeat * pixelsPerBeat = 0, ny = (127 - pitch) * keyHeight = 67*24 = 1608
    notes.push_back({60, 0.0, 1.0, 0.8f, 0.0f, 0, false, false, 1.0f}); // active note (selected=false, isDeleted=false)
    notes.push_back({60, 0.0, 1.0, 0.8f, 0.0f, 0, false, true, 1.0f});  // deleted note (selected=false, isDeleted=true)

    // Search at the position of the active note (nx=0, ny=1608) - should return index 0
    int idx = findNoteAtLocal(notes, 0.0f, 1608.0f, 80.0f, 24.0f);
    ASSERT(idx == 0, "should find active note, not deleted");
    PASS("deleted notes ignored in hit testing");
}

// ---------------------------------------------------------------------------
// Test: topmost note returned when overlapping
// ---------------------------------------------------------------------------
static void test_topmost_note_returned() {
    std::vector<MidiNote> notes;
    notes.push_back({60, 0.0, 1.0, 0.8f, 0.0f, 0, false, false, 1.0f}); // bottom note
    notes.push_back({62, 0.0, 1.0, 0.8f, 0.0f, 0, false, false, 1.0f}); // top note (higher pitch = rendered on top)

    // Search for note at pitch 62 position - should return index 1
    int idx = findNoteAtLocal(notes, 0.0f, (127 - 62) * 24.0f, 80.0f, 24.0f);
    ASSERT(idx == 1, "should find topmost note");

    // Search for note at pitch 60 position - should return index 0
    idx = findNoteAtLocal(notes, 0.0f, (127 - 60) * 24.0f, 80.0f, 24.0f);
    ASSERT(idx == 0, "should find lower note");
    PASS("topmost note returned when overlapping");
}

// ---------------------------------------------------------------------------
// Test: no note found outside notes
// ---------------------------------------------------------------------------
static void test_no_note_found_outside() {
    std::vector<MidiNote> notes;
    notes.push_back({60, 0.0, 1.0, 0.8f, 0.0f, 0, false, false, 1.0f});

    // Search far to the right (beat 10)
    int idx = findNoteAtLocal(notes, 800.0f, 0.0f, 80.0f, 24.0f);
    ASSERT(idx == -1, "no note should be found outside");

    // Search at wrong pitch
    idx = findNoteAtLocal(notes, 0.0f, (127 - 70) * 24.0f, 80.0f, 24.0f);
    ASSERT(idx == -1, "no note should be found at wrong pitch");
    PASS("no note found outside notes");
}

// ---------------------------------------------------------------------------
// Test: marquee selection detects note inside box
// ---------------------------------------------------------------------------
static void test_marquee_detects_note_inside() {
    MidiNote note{60, 0.0, 1.0, 0.8f, 0.0f, 0, false, false, 1.0f}; // at beat 0, pitch 60

    // Note screen position: nx=(127-60)*24=1608, ny=0 (startBeat=0)
    // Box from x=0 to x=2000, y=1500 to y=1800 should contain the note
    bool inside = isNoteInSelectionBox(note, 0.0f, 1500.0f, 2000.0f, 300.0f, 80.0f, 24.0f);
    ASSERT(inside, "note should be inside box");
    PASS("marquee selection detects note inside box");
}

// ---------------------------------------------------------------------------
// Test: marquee selection ignores deleted notes
// MidiNote: pitch, startBeat, durationBeats, velocity, pan, unitId, selected, isDeleted, animationScale
// ---------------------------------------------------------------------------
static void test_marquee_ignores_deleted() {
    MidiNote deletedNote{60, 0.0, 1.0, 0.8f, 0.0f, 0, false, true, 1.0f}; // selected=false, isDeleted=true

    // The helper function isNoteInSelectionBox doesn't check isDeleted directly,
    // but this test documents expected caller behavior: deleted notes should
    // be filtered before calling.
    bool inside = isNoteInSelectionBox(deletedNote, 0.0f, 1500.0f, 2000.0f, 300.0f, 80.0f, 24.0f);
    ASSERT(inside, "helper returns true for deleted notes - caller must filter");

    // The isNoteActive helper should be used
    ASSERT(!isNoteActive(deletedNote), "isNoteActive returns false for deleted");
    PASS("marquee selection - deleted notes filtered by caller");
}

// ---------------------------------------------------------------------------
// Test: negative box dimensions handled
// ---------------------------------------------------------------------------
static void test_negative_box_dimensions() {
    MidiNote note{60, 0.0, 1.0, 0.8f, 0.0f, 0, false, false, 1.0f};
    // Note screen position: nx=0 (startBeat=0, pixelsPerBeat=80), ny=1608 ((127-60)*24), width=80, height=24

    // Box clearly outside note's position (note at x=0, box at x=0-100)
    bool outside = isNoteInSelectionBox(note, 0.0f, 0.0f, 100.0f, 100.0f, 80.0f, 24.0f);
    ASSERT(!outside, "note should NOT be inside box at x=0-100");

    // Same box with negative width (from 100 to 0) - should normalize and give same result
    outside = isNoteInSelectionBox(note, 100.0f, 0.0f, -100.0f, 100.0f, 80.0f, 24.0f);
    ASSERT(!outside, "negative width box normalized correctly");

    // Box containing the note (x 0-100, y 1600-1700) - note is at nx=0, ny=1608
    bool inside = isNoteInSelectionBox(note, 0.0f, 1600.0f, 100.0f, 100.0f, 80.0f, 24.0f);
    ASSERT(inside, "note should be inside box 0-100 x, 1600-1700 y");

    // Box with negative width containing the note (from 100 to 0, y unchanged)
    inside = isNoteInSelectionBox(note, 100.0f, 1600.0f, -100.0f, 100.0f, 80.0f, 24.0f);
    ASSERT(inside, "note should be inside box with negative width");
    PASS("negative box dimensions handled");
}

// ---------------------------------------------------------------------------
// Test: velocity editor preserves MidiNote's normalized 0..1 representation
// ---------------------------------------------------------------------------
static void test_velocity_panel_normalization() {
    ASSERT(velocityFromPanelPosition(100.0f, 100.0f, 80.0f) == 0.0f,
           "velocity at panel floor should be zero");
    ASSERT(velocityFromPanelPosition(60.0f, 100.0f, 80.0f) == 0.5f,
           "velocity at panel midpoint should be normalized to 0.5");
    ASSERT(velocityFromPanelPosition(20.0f, 100.0f, 80.0f) == 1.0f,
           "velocity at panel ceiling should be one");
    ASSERT(velocityFromPanelPosition(0.0f, 100.0f, 80.0f) == 1.0f,
           "velocity above panel should clamp to one");
    ASSERT(velocityFromPanelPosition(120.0f, 100.0f, 80.0f) == 0.0f,
           "velocity below panel should clamp to zero");

    ASSERT(velocityToPanelHeight(0.0f, 80.0f) == 0.0f,
           "zero velocity should render at zero height");
    ASSERT(velocityToPanelHeight(0.5f, 80.0f) == 40.0f,
           "normalized midpoint should render at half height");
    ASSERT(velocityToPanelHeight(1.0f, 80.0f) == 80.0f,
           "full velocity should render at full height");
    ASSERT(velocityToPanelHeight(127.0f, 80.0f) == 80.0f,
           "legacy out-of-range velocity should render safely");
    PASS("velocity panel uses normalized MidiNote velocities");
}

static void test_shared_timeline_grid_density() {
    ASSERT(timelineGridLevelFade(10.0f) == 0.0f, "dense grid levels should be hidden");
    ASSERT(timelineGridLevelFade(21.0f) == 0.5f, "grid levels should crossfade at midpoint");
    ASSERT(timelineGridLevelFade(32.0f) == 1.0f, "wide grid levels should be fully visible");
    ASSERT(timelineGridBarStride(80.0f, 4) == 1, "normal zoom should show every bar");
    ASSERT(timelineGridBarStride(5.0f, 4) == 2, "zoomed-out grid should promote to two-bar blocks");
    ASSERT(timelineGridBarStride(1.0f, 4) == 8, "extreme zoom should preserve power-of-two hierarchy");
    PASS("Piano Roll and Track Manager share adaptive grid density");
}

static void test_connect_note_legato() {
    // Note at [0,1) with a follower starting at 2 → elongate end to 2 (gap filled).
    ASSERT(computeConnectedNoteEnd(0.0, 1.0, {0.0, 2.0}, 8.0) == 2.0,
           "connect should extend the note up to the next note's start");
    // Already overlapping the next note (next starts before end) → never shorten.
    ASSERT(computeConnectedNoteEnd(0.0, 3.0, {0.0, 2.0}, 8.0) == 3.0,
           "connect must never shorten a note that already reaches past the next");
    // No follower → ring until the music loops, wherever the grid is.
    ASSERT(computeConnectedNoteEnd(18.0, 18.7, {0.0, 18.0}, 20.0) == 20.0,
           "the last note should reach the loop point when nothing follows");
    ASSERT(computeConnectedNoteEnd(19.0, 20.0, {19.0}, 20.0) == 20.0,
           "a note that already ends at the loop point should not go past it");
    // A follower past the loop point (kept in a shortened pattern, or outside the drawn loop) is not heard after it.
    ASSERT(computeConnectedNoteEnd(18.0, 19.0, {18.0, 24.0}, 20.0) == 20.0,
           "the loop point should win over a note behind it");
    ASSERT(computeConnectedNoteEnd(18.0, 22.0, {18.0}, 20.0) == 22.0, "a note already past the loop point is not shortened");
    PASS("Ctrl+L connect elongates to the next note or the loop point");
}

static void test_quantize_to_grid() {
    ASSERT(quantizeBeatToGrid(0.24, 0.25) == 0.25, "quantize should snap up to the nearest grid line");
    ASSERT(quantizeBeatToGrid(0.10, 0.25) == 0.0, "quantize should snap down to the nearest grid line");
    ASSERT(quantizeBeatToGrid(1.0, 0.5) == 1.0, "quantize should leave on-grid positions untouched");
    ASSERT(quantizeBeatToGrid(0.30, 0.0) == 0.30, "a zero grid leaves the position unchanged");
    PASS("Q quantizes note starts to the nearest grid line");
}

// ---------------------------------------------------------------------------
// Scale Pitch Movement Tests
// ---------------------------------------------------------------------------

static void test_c_major_in_scale_detection() {
    // C3 = 48, C#3 = 49, D3 = 50, etc.
    // Root key 0 = C
    ASSERT(MusicTheory::isNoteInScale(48, 0, ScaleType::Major), "C in C major should be in scale");
    ASSERT(MusicTheory::isNoteInScale(50, 0, ScaleType::Major), "D in C major should be in scale");
    ASSERT(MusicTheory::isNoteInScale(52, 0, ScaleType::Major), "E in C major should be in scale");
    ASSERT(MusicTheory::isNoteInScale(53, 0, ScaleType::Major), "F in C major should be in scale");
    ASSERT(MusicTheory::isNoteInScale(55, 0, ScaleType::Major), "G in C major should be in scale");
    ASSERT(MusicTheory::isNoteInScale(57, 0, ScaleType::Major), "A in C major should be in scale");
    ASSERT(MusicTheory::isNoteInScale(59, 0, ScaleType::Major), "B in C major should be in scale");

    ASSERT(!MusicTheory::isNoteInScale(49, 0, ScaleType::Major), "C# in C major should NOT be in scale");
    ASSERT(!MusicTheory::isNoteInScale(51, 0, ScaleType::Major), "D# in C major should NOT be in scale");
    ASSERT(!MusicTheory::isNoteInScale(54, 0, ScaleType::Major), "F# in C major should NOT be in scale");
    ASSERT(!MusicTheory::isNoteInScale(56, 0, ScaleType::Major), "G# in C major should NOT be in scale");
    ASSERT(!MusicTheory::isNoteInScale(58, 0, ScaleType::Major), "A# in C major should NOT be in scale");
    PASS("C major in-scale detection");
}

static void test_a_natural_minor_detection() {
    // A3 = 57, root key 9 = A
    ASSERT(MusicTheory::isNoteInScale(57, 9, ScaleType::Minor), "A in A minor should be in scale");
    ASSERT(MusicTheory::isNoteInScale(59, 9, ScaleType::Minor), "B in A minor should be in scale");
    ASSERT(MusicTheory::isNoteInScale(60, 9, ScaleType::Minor), "C in A minor should be in scale");
    ASSERT(MusicTheory::isNoteInScale(62, 9, ScaleType::Minor), "D in A minor should be in scale");
    ASSERT(MusicTheory::isNoteInScale(64, 9, ScaleType::Minor), "E in A minor should be in scale");
    ASSERT(MusicTheory::isNoteInScale(65, 9, ScaleType::Minor), "F in A minor should be in scale");
    ASSERT(MusicTheory::isNoteInScale(67, 9, ScaleType::Minor), "G in A minor should be in scale");
    PASS("A natural minor detection");
}

static void test_chromatic_returns_original() {
    ASSERT(MusicTheory::nextPitchInScale(60, 0, ScaleType::Chromatic) == 61, "Chromatic next should be +1");
    ASSERT(MusicTheory::previousPitchInScale(60, 0, ScaleType::Chromatic) == 59, "Chromatic prev should be -1");
    PASS("Chromatic scale behaves like chromatic");
}

static void test_next_pitch_in_scale() {
    // C major: C D E F G A B (pitch classes 0, 2, 4, 5, 7, 9, 11)
    // C3 = 48, D3 = 50, E = 52, F = 53, G = 55, A = 57, B = 59

    ASSERT(MusicTheory::nextPitchInScale(48, 0, ScaleType::Major) == 50, "C in C major -> D");
    ASSERT(MusicTheory::nextPitchInScale(52, 0, ScaleType::Major) == 53, "E in C major -> F");
    ASSERT(MusicTheory::nextPitchInScale(59, 0, ScaleType::Major) == 60, "B in C major -> C next octave");
    ASSERT(MusicTheory::nextPitchInScale(127, 0, ScaleType::Major) == 127, "Pitch 127 clamps safely");
    PASS("nextPitchInScale works correctly");
}

static void test_previous_pitch_in_scale() {
    // B3 = 59, C4 = 60 in C major
    ASSERT(MusicTheory::previousPitchInScale(60, 0, ScaleType::Major) == 59, "C in C major -> B prev octave");
    ASSERT(MusicTheory::previousPitchInScale(53, 0, ScaleType::Major) == 52, "F in C major -> E");
    ASSERT(MusicTheory::previousPitchInScale(0, 0, ScaleType::Major) == 0, "Pitch 0 clamps safely");
    PASS("previousPitchInScale works correctly");
}

static void test_snap_pitch_to_scale_edge_cases() {
    // C#4 (61) should snap to nearest in C major: D (62) or C (60)?
    // Distance: C# -> C (1 semitone) vs D (1 semitone). Tie-break should pick C (lower).
    int snapped = MusicTheory::nextPitchInScale(61, 0, ScaleType::Major);  // Not the snap function, test next/prev
    ASSERT(snapped == 62 || snapped == 60, "C# in C major can go to D or C");

    // Test the actual snap behavior is handled in the widget layer
    PASS("snapPitchToScale edge cases documented");
}

static void test_harmony_context_edit_notification() {
    PianoRollToolbar toolbar;
    auto grid = std::make_shared<PianoRollGrid>();
    auto notes = std::make_shared<PianoRollNoteLayer>();
    toolbar.setGrid(grid);
    toolbar.setNoteLayer(notes);

    int notificationCount = 0;
    int notifiedRoot = -1;
    ScaleType notifiedScale = ScaleType::Chromatic;
    bool notifiedSnap = false;
    toolbar.setOnHarmonyContextChanged([&](int root, ScaleType scale, bool snap) {
        ++notificationCount;
        notifiedRoot = root;
        notifiedScale = scale;
        notifiedSnap = snap;
    });

    toolbar.setHarmonyContext(9, ScaleType::Minor, false);
    ASSERT(notificationCount == 0, "loading harmony context must not masquerade as a user edit");
    ASSERT(toolbar.getRootKey() == 9 && toolbar.getScaleType() == ScaleType::Minor,
           "loaded harmony context should become the toolbar authority");

    toolbar.applyHarmonyContextEdit(9, ScaleType::Minor, true);
    ASSERT(notificationCount == 1, "a harmony edit should notify the owning panel exactly once");
    ASSERT(notifiedRoot == 9 && notifiedScale == ScaleType::Minor && notifiedSnap,
           "harmony notification should carry the complete context");
    ASSERT(notes->getSnapToScale(), "harmony edit should update the note layer before notification");

    toolbar.applyHarmonyContextEdit(99, ScaleType::Count, false);
    ASSERT(toolbar.getRootKey() == 11,
           "out-of-range root edits should clamp before reaching persistent state");
    ASSERT(toolbar.getScaleType() == ScaleType::Blues,
           "out-of-range scale edits should clamp before reaching persistent state");
    PASS("Piano Roll harmony edits publish one complete, normalized context");
}

// ---------------------------------------------------------------------------
// Test: follow-playhead target keeps playback inside the visible guard
// ---------------------------------------------------------------------------
static void test_follow_target_keeps_playhead_visible() {
    const float ppb = 80.0f;
    const float visibleW = 800.0f; // 10 visible beats

    // Playhead inside the 15%-85% guard → scroll unchanged (no jitter while playing).
    float target = pianoRollFollowTargetScroll(400.0f, ppb, visibleW, 10.0);
    ASSERT(target == 400.0f, "playhead inside guard must not move the view");

    // Playhead past the right guard → target places it at 20% of view width.
    target = pianoRollFollowTargetScroll(0.0f, ppb, visibleW, 14.0);
    ASSERT(target == 960.0f, "right-guard follow should place playhead at 20% width");

    // Playhead past the left guard (loop wrap) → same rule.
    target = pianoRollFollowTargetScroll(800.0f, ppb, visibleW, 1.0);
    ASSERT(target == 0.0f, "left-guard follow should place playhead at 20% width");

    // Follow target never goes negative.
    target = pianoRollFollowTargetScroll(0.0f, ppb, visibleW, 0.2);
    ASSERT(target >= 0.0f, "follow target must clamp to zero");

    PASS("follow-playhead target keeps playback inside the visible guard");
}

// ---------------------------------------------------------------------------
// Test: zoom anchor keeps the beat under the cursor stationary
// ---------------------------------------------------------------------------
static void test_zoom_anchor_preserves_beat() {
    const float scrollX = 320.0f;
    const float anchorX = 200.0f;
    const float oldPPB = 80.0f;
    const float oldBeat = (scrollX + anchorX) / oldPPB;

    const float factors[] = { 1.15f, 0.85f, 2.0f, 0.5f };
    for (float factor : factors) {
        const float newPPB = oldPPB * factor;
        const float newScroll = pianoRollZoomAnchorScroll(scrollX, oldPPB, newPPB, anchorX);
        const float newBeat = (newScroll + anchorX) / newPPB;
        ASSERT(std::abs(newBeat - oldBeat) < 0.001f, "zoom must keep the anchor beat stationary");
    }

    // Extreme zoom-out floors pixels-per-beat; scroll must stay non-negative.
    const float clampedPPB = std::clamp(oldPPB * 0.01f, 10.0f, 500.0f);
    const float clampedScroll = pianoRollZoomAnchorScroll(scrollX, oldPPB, clampedPPB, anchorX);
    ASSERT(clampedScroll >= 0.0f, "zoom scroll must never go negative");

    PASS("zoom anchor preserves the beat under the cursor");
}

// ---------------------------------------------------------------------------
// Test: Ctrl-wheel zoom anchors on grid-local X, matching the ruler path.
// The key lane shifts the grid right of the view origin, so a view-local
// anchor makes the beat under the cursor drift by the lane width per zoom.
// ---------------------------------------------------------------------------
static void test_ctrl_wheel_zoom_uses_grid_local_anchor() {
    // Regression: the Ctrl+wheel zoom must anchor to the beat under the cursor
    // even when the piano-roll panel sits AWAY from the window origin. Bounds
    // are window-absolute, so the grid-local anchor is the event X minus the
    // grid's own origin — subtracting the view position as well double-counted
    // it and desynced the anchor by the panel's offset (bar 2 → bar 7 on
    // zoom-out). The view at x=0 could never catch that.
    PianoRollView view;
    constexpr float kViewOffsetX = 412.0f; // panel sits 412 px into the window
    view.setBounds({kViewOffsetX, 0.0f, 900.0f, 600.0f});
    view.onResize(900, 600);
    // startBeat 1.25 at 80 ppb over an 810 px grid: scrollX = 100.
    view.setViewWindow(1.25, 810.0 / 80.0);

    // Take the grid's REAL geometry rather than restating the key-lane width and
    // scrollbar gutter. Both are layout values that get retuned (the key lane
    // went 76 -> 58 and the gutter 14 -> 10 in the spec 2 pass), and a test that
    // copies them fails on the retune instead of on the behaviour it guards.
    const NUIRect gridBounds = view.getGridBounds();
    ASSERT(gridBounds.width > 100.0f, "grid has a usable width to anchor in");
    const float gridWidthPx = gridBounds.width;
    const float gridLocalCursorX = gridWidthPx * 0.5f; // mid-grid
    const float cursorWindowX = gridBounds.x + gridLocalCursorX;

    const auto beatAtCursor = [&]() {
        const double ppb = static_cast<double>(gridWidthPx) / view.getViewDurationBeats();
        return view.getViewStartBeat() + static_cast<double>(gridLocalCursorX) / ppb;
    };
    const double beatBefore = beatAtCursor();

    NUIMouseEvent zoom;
    zoom.type = NUIMouseEventType::Scroll;
    zoom.position = {cursorWindowX, 300.0f};
    zoom.modifiers = NUIModifiers::Ctrl;
    zoom.wheelDelta = 1.0f;
    view.onMouseEvent(zoom);

    // Guard against a vacuous pass: the zoom must actually have applied.
    ASSERT(view.getViewDurationBeats() < 9.5, "ctrl-wheel zoom fired");
    const double beatAfter = beatAtCursor();
    ASSERT(std::abs(beatAfter - beatBefore) < 0.001,
           "ctrl-wheel zoom keeps the beat under the cursor stationary (grid-local anchor)");

    // Zoom out from the same anchor and check again.
    zoom.wheelDelta = -1.0f;
    view.onMouseEvent(zoom);
    ASSERT(view.getViewDurationBeats() > 10.0, "ctrl-wheel zoom-out fired");
    const double beatAfterOut = beatAtCursor();
    ASSERT(std::abs(beatAfterOut - beatBefore) < 0.001,
           "ctrl-wheel zoom-out keeps the beat under the cursor stationary");

    // Invalid pixels-per-beat must be rejected, not stored.
    view.setPixelsPerBeat(120.0f);
    ASSERT(std::abs(static_cast<double>(gridWidthPx) / view.getViewDurationBeats() - 120.0) < 0.001,
           "valid pixels-per-beat is accepted");
    view.setPixelsPerBeat(0.0f);
    view.setPixelsPerBeat(-5.0f);
    view.setPixelsPerBeat(std::numeric_limits<float>::quiet_NaN());
    ASSERT(std::abs(static_cast<double>(gridWidthPx) / view.getViewDurationBeats() - 120.0) < 0.001,
           "non-positive or non-finite pixels-per-beat is rejected");

    PASS("ctrl-wheel zoom anchors on grid-local X (off-origin panel)");
}

// ---------------------------------------------------------------------------
// Test: the grid subdivision tier matches the active snap resolution
// ---------------------------------------------------------------------------
static void test_grid_subdivision_matches_snap() {
    PianoRollGrid grid;
    ASSERT(grid.getSnapSubdivisionBeats() == 1.0,
           "default snap (Beat) must render subdivisions at one beat");

    bool sawFine = false;
    for (SnapGrid snap : MusicTheory::getSnapOptions()) {
        grid.setSnap(snap);
        const double sub = grid.getSnapSubdivisionBeats();
        if (snap == SnapGrid::None) {
            ASSERT(sub == 0.0, "None snap must disable the subdivision tier");
            continue;
        }
        ASSERT(sub > 0.0 && sub <= 4.0, "every snap duration must be a positive musical span");
        if (sub < 0.5) sawFine = true;

        // A note snapped to this grid lands exactly on a drawn line: the
        // renderer draws a subdivision line at every multiple of `sub`, and
        // snap positions are exactly those multiples.
        const double snapped = std::round(2.37 / sub) * sub;
        const double k = snapped / sub;
        ASSERT(std::abs(k - std::round(k)) < 1e-9,
               "snapped positions must be multiples of the drawn subdivision");
    }
    ASSERT(sawFine, "snap options must include subdivisions finer than a beat");

    PASS("grid subdivision tier matches the active snap resolution");
}

// ---------------------------------------------------------------------------
// Test: grid tiers never advertise positions the snap does not allow
// ---------------------------------------------------------------------------
// Owner report 2026-09-24: "the grid on timeline doesn't respect snap". The tiers were PRESENT
// (the test above) but not VISIBLE: at a 1/4 snap the snap lines were drawn at the decorative
// subdivision alpha, RGB 2 on the timeline's black bed, so 1/4 looked identical to Beat. A tier
// that exists because of the snap now gets a visible floor. Uses the timeline plane's own style.
static void test_snap_tiers_are_visible_not_just_present() {
    const TimelineGridStyle plane{0.179f, 0.057f, 0.019f, 0.0f};
    constexpr float WIDE_SPACING_PX = 40.0f; // spacing past the zoom fade: the tier is fully faded in

    const float quarter = timelineSnapTierAlpha(plane, 0.25, WIDE_SPACING_PX);
    ASSERT(quarter >= plane.beatLineAlpha * 0.75f - 1e-6f,
           "a 1/4 snap's lines are drawn at a visible level (at least 3/4 of the beat tier)");
    ASSERT(quarter < plane.beatLineAlpha, "and still below the beat tier, keeping the hierarchy");
    ASSERT(quarter > plane.subdivisionLineAlpha * 1.5f,
           "clearly brighter than the decorative whisper it used to use (so this is not vacuous)");
    ASSERT(timelineSnapTierAlpha(plane, 0.5, WIDE_SPACING_PX) >= plane.beatLineAlpha * 0.75f - 1e-6f,
           "the half-beat tier under a 1/2 snap is visible too");
    ASSERT(std::abs(timelineSnapTierAlpha(plane, 0.0, WIDE_SPACING_PX) - plane.subdivisionLineAlpha) < 1e-6f,
           "with no snap the subdivisions stay decorative");
    ASSERT(timelineSnapTierAlpha(plane, 0.25, 4.0f) == 0.0f, "lines closer than 4 px are still dropped");
    ASSERT(timelineSnapTierFade(10.0f) > 0.5f && timelineGridLevelFade(10.0f) == 0.0f,
           "at ~10 px (a beat at default zoom) snap lines show where decorative tiers stay hidden");

    // At the default timeline zoom (~10 px per beat) a 1/4 snap must not look like a Beat snap
    // (review, #973): its half-beat tier (5 px) is drawn at the snap floor, the quarter tier
    // (2.5 px) is too dense and stays hidden, and a Beat snap draws no half-beat tier at all.
    constexpr float DEFAULT_PX_PER_BEAT = 10.0f;
    ASSERT(timelineGridTierAlignedToSnap(0.5, 0.25) &&
               timelineSnapTierAlpha(plane, 0.25, DEFAULT_PX_PER_BEAT * 0.5f) >= plane.beatLineAlpha * 0.75f - 1e-6f,
           "default zoom, 1/4 snap: the half-beat lines are drawn at the snap floor");
    ASSERT(timelineSnapTierAlpha(plane, 0.25, DEFAULT_PX_PER_BEAT * 0.25f) == 0.0f,
           "default zoom, 1/4 snap: the 2.5 px quarter lines stay hidden");
    ASSERT(!timelineGridTierAlignedToSnap(0.5, 1.0), "default zoom, Beat snap: no half-beat tier, so the two differ");

    // The same, through the real renderer (review, #973): record every vertical line it draws for
    // one bar at the default zoom, under a 1/4 snap and under a Beat snap.
    struct LineRecorder : Aestra::Testing::NullRenderer {
        std::vector<float> xs;
        void drawLine(const NUIPoint& a, const NUIPoint&, float, const NUIColor& c) override {
            if (c.a > 0.001f) xs.push_back(a.x);
        }
        bool drew(float x) const {
            for (const float v : xs) {
                if (std::abs(v - x) < 0.01f) return true;
            }
            return false;
        }
    };
    const NUIRect bed(0.0f, 0.0f, 40.0f, 100.0f); // one 4-beat bar at 10 px per beat
    LineRecorder quarterSnap;
    renderTimelineGrid(quarterSnap, bed, 0.0f, 40.0f, 0.0f, DEFAULT_PX_PER_BEAT, 4, NUIColor::white(), plane, 0.25);
    ASSERT(quarterSnap.drew(10.0f) && quarterSnap.drew(5.0f) && quarterSnap.drew(15.0f),
           "renderer, default zoom, 1/4 snap: beat and half-beat lines are drawn");
    ASSERT(!quarterSnap.drew(2.5f) && !quarterSnap.drew(7.5f),
           "renderer, default zoom, 1/4 snap: the 2.5 px quarter lines are not");
    LineRecorder beatSnap;
    renderTimelineGrid(beatSnap, bed, 0.0f, 40.0f, 0.0f, DEFAULT_PX_PER_BEAT, 4, NUIColor::white(), plane, 1.0);
    ASSERT(beatSnap.drew(10.0f) && !beatSnap.drew(5.0f),
           "renderer, default zoom, Beat snap: beat lines only, so it differs from 1/4");
    PASS("snap tiers are visible, not just present");
}

static void test_grid_tiers_follow_snap() {
    // Without snap info (timeline contract) every tier stays visible.
    ASSERT(timelineGridTierAlignedToSnap(1.0, 0.0), "no snap keeps the beat tier");
    ASSERT(timelineGridTierAlignedToSnap(0.5, 0.0), "no snap keeps the half-beat tier");

    const struct {
        double sub;
        bool beat;
        bool half;
    } kExpectations[] = {
        {4.0, false, false},          // snap to bar: bars only
        {1.0, true, false},           // snap to beat: NO 1/2 grid (the reported bug)
        {0.5, true, true},            // snap to half
        {0.25, true, true},           // snap to quarter
        {0.125, true, true},          // snap to eighth
        {0.0625, true, true},         // snap to sixteenth
        {1.0 / 3.0, true, false},     // triplet: 0.5 is not on the 1/3 lattice
    };
    for (const auto& e : kExpectations) {
        ASSERT(timelineGridTierAlignedToSnap(1.0, e.sub) == e.beat,
               "beat tier visibility must follow the snap");
        ASSERT(timelineGridTierAlignedToSnap(0.5, e.sub) == e.half,
               "half-beat tier visibility must follow the snap");
    }

    // Every snap option the editor exposes must be covered by the same rule.
    for (SnapGrid snap : MusicTheory::getSnapOptions()) {
        const double sub = MusicTheory::getSnapDuration(snap);
        if (sub <= 0.0) {
            continue;
        }
        const bool beat = timelineGridTierAlignedToSnap(1.0, sub);
        const bool half = timelineGridTierAlignedToSnap(0.5, sub);
        ASSERT(beat || half || sub == 4.0, "only snap-to-bar may hide both tiers");
        if (beat) {
            ASSERT(std::abs(1.0 / sub - std::round(1.0 / sub)) < 1e-4,
                   "a visible beat tier must be a multiple of the snap");
        }
        if (half) {
            ASSERT(std::abs(0.5 / sub - std::round(0.5 / sub)) < 1e-4,
                   "a visible half-beat tier must be a multiple of the snap");
        }
    }

    PASS("grid tiers follow the active snap");
}

// ---------------------------------------------------------------------------
// Scrollable-domain parity with the Track Manager timeline
// ---------------------------------------------------------------------------

// The panel hands over the unit's colour on every frame. The same colour again is no change: it kept the whole window
// drawing at full speed for as long as the piano roll was open (28 Dec 2026).
static void test_the_same_note_colour_is_no_redraw() {
    PianoRollView view;
    view.setBounds(NUIRect(0, 0, 900, 600));
    view.setNoteColor(NUIColor(0.2f, 0.4f, 0.6f, 1.0f));
    view.setDirty(false);
    view.setNoteColor(NUIColor(0.2f, 0.4f, 0.6f, 1.0f));
    ASSERT(!view.isDirty(), "the same colour again asks for no redraw");
    view.setNoteColor(NUIColor(0.8f, 0.4f, 0.6f, 1.0f));
    ASSERT(view.isDirty(), "another colour does");
    PASS("the note colour redraws only when it changes");
}

// SPEC 3 §2.4 (owner: "the minimap scrollbar on piano roll ... when I come back, it
// 'remembers' that it was still clicked"). PianoRollView dropped every event outside its
// bounds, releases included, so a minimap drag released above the editor never ended: back
// over the editor, plain mouse moves kept scrolling the view. A release now always reaches
// the children, wherever the button comes up.
// Owner, 27 Dec 2026: "the bottom scroll bar should not be there ... the minimap is the scroll bar. Also, the right scroll
// bar is just off looking." One horizontal bar (the minimap); the vertical one lies on the grid's edge and rests unseen.
static void test_scroll_bars_stay_out_of_the_way() {
    PianoRollView view;
    view.setBounds({200.0f, 120.0f, 1200.0f, 700.0f});
    view.onResize(1200, 700);
    view.setBeatsPerBar(4);
    view.setTotalDurationBeats(16.0);
    view.setNotes({});
    std::shared_ptr<NUIScrollbar> across, down;
    for (const auto& child : view.getChildren())
        if (auto bar = std::dynamic_pointer_cast<NUIScrollbar>(child))
            (bar->getOrientation() == NUIScrollbar::Orientation::Horizontal ? across : down) = bar;
    ASSERT(across && down, "both bars exist");
    ASSERT(!across->isVisible(), "the minimap is the horizontal scroll bar");
    const NUIRect grid = view.getGridBounds();
    ASSERT(std::abs(down->getBounds().right() - grid.right()) < 0.5f, "the grid runs to the edge, under the vertical bar");
    view.setLocalMinimapVisible(false);
    ASSERT(across->isVisible(), "without the minimap the horizontal bar comes back");
    view.setLocalMinimapVisible(true);

    for (int i = 0; i < 180; ++i) view.onUpdate(1.0 / 60.0);
    ASSERT(down->getOpacity() < 0.01f, "at rest the vertical bar is not drawn");
    const double before = down->getCurrentRangeStart();
    NUIMouseEvent wheel;
    wheel.type = NUIMouseEventType::Scroll;
    wheel.position = {grid.right() - 3.0f, grid.y + grid.height * 0.5f};
    wheel.wheelDelta = 1.0f;
    view.onMouseEvent(wheel);
    for (int i = 0; i < 20; ++i) view.onUpdate(1.0 / 60.0);
    ASSERT(std::abs(down->getCurrentRangeStart() - before) > 10.0, "the wheel over the bar scrolls the notes");
    ASSERT(down->getOpacity() > 0.99f, "scrolling shows the bar");
    NUIMouseEvent away;
    away.type = NUIMouseEventType::Move;
    away.position = {grid.x + 50.0f, grid.y + 50.0f};
    view.onMouseEvent(away);
    for (int i = 0; i < 180; ++i) view.onUpdate(1.0 / 60.0);
    ASSERT(down->getOpacity() < 0.01f, "and it fades again");
    away.position = {grid.right() - 3.0f, grid.y + grid.height * 0.5f};
    view.onMouseEvent(away);
    for (int i = 0; i < 20; ++i) view.onUpdate(1.0 / 60.0);
    ASSERT(down->getOpacity() > 0.99f, "the pointer on the bar shows it");
    away.position.x = view.getBounds().right() + 40.0f;
    view.onMouseEvent(away);
    for (int i = 0; i < 180; ++i) view.onUpdate(1.0 / 60.0);
    ASSERT(down->getOpacity() < 0.01f, "straight out of the editor it fades too");
    PASS("scroll bars stay out of the way");
}

static void test_minimap_drag_released_outside_the_editor_ends() {
    PianoRollView view;
    view.setBounds({200.0f, 120.0f, 900.0f, 600.0f}); // away from the window origin
    view.onResize(900, 600);
    view.setBeatsPerBar(4);
    view.setTotalDurationBeats(16.0);
    view.setNotes({});
    view.setViewWindow(0.0, 16.0); // the bar covers the first quarter of the 64-beat domain

    const NUIRect mm = view.getMinimapBounds();
    ASSERT(mm.width > 100.0f && mm.height > 4.0f, "the minimap is laid out");
    const float barY = mm.y + mm.height * 0.5f;

    auto mouse = [](NUIMouseEventType type, NUIMouseButton button, float x, float y) {
        NUIMouseEvent e;
        e.type = type;
        e.button = button;
        e.position = {x, y};
        e.pressed = type == NUIMouseEventType::Down;
        e.released = type == NUIMouseEventType::Up;
        return e;
    };

    // Grab the bar (clear of its edge grips) and drag it right, inside the editor.
    view.onMouseEvent(mouse(NUIMouseEventType::Down, NUIMouseButton::Left, mm.x + 60.0f, barY));
    view.onMouseEvent(mouse(NUIMouseEventType::Move, NUIMouseButton::None, mm.x + 160.0f, barY));
    const double afterDrag = view.getViewStartBeat();
    ASSERT(afterDrag > 0.5, "dragging the minimap bar scrolls the view (so the next checks are not vacuous)");

    // Let go ABOVE the editor (over the transport bar, in the app).
    const NUIRect vb = view.getBounds();
    view.onMouseEvent(mouse(NUIMouseEventType::Up, NUIMouseButton::Left, mm.x + 160.0f, vb.y - 40.0f));

    // Come back over the editor with no button held: nothing may scroll.
    view.onMouseEvent(mouse(NUIMouseEventType::Move, NUIMouseButton::None, mm.x + 300.0f, barY));
    view.onMouseEvent(mouse(NUIMouseEventType::Move, NUIMouseButton::None, mm.x + 450.0f, vb.y + 300.0f));
    ASSERT(std::abs(view.getViewStartBeat() - afterDrag) < 1e-9,
           "a minimap drag released outside the editor has ended: later moves do not scroll");
    PASS("a minimap drag released outside the editor ends there");
}

// Owner, 30 Dec 2026: "when I'm on the farthest edge it jumps me back to bar 1 when I'm trying to move notes".
static void test_a_note_drag_near_an_edge_never_jumps_the_view() {
    PianoRollView view;
    view.setBounds({0.0f, 0.0f, 900.0f, 600.0f});
    view.onResize(900, 600);
    view.setBeatsPerBar(4);
    view.setTotalDurationBeats(8.0); // two bars: shorter than what is on screen
    MidiNote first{};
    first.pitch = 60;
    first.durationBeats = 1.0;
    first.velocity = 0.8f;
    view.setNotes({first});
    view.setViewWindow(8.0, 16.0);
    const double before = view.getViewStartBeat();
    ASSERT(before > 7.9, "the view is past the pattern (so the next checks are not vacuous)");

    const NUIRect grid = view.getGridBounds();
    auto mouse = [](NUIMouseEventType type, NUIMouseButton button, float x, float y) {
        NUIMouseEvent e;
        e.type = type;
        e.button = button;
        e.position = {x, y};
        e.pressed = type == NUIMouseEventType::Down;
        e.released = type == NUIMouseEventType::Up;
        NUIComponent::notePointerGesture(e); // as the app's own dispatch does
        return e;
    };
    const float midY = grid.y + grid.height * 0.5f;
    view.onMouseEvent(mouse(NUIMouseEventType::Down, NUIMouseButton::Left, grid.x + grid.width * 0.5f, midY));
    view.onMouseEvent(mouse(NUIMouseEventType::Move, NUIMouseButton::None, grid.x + grid.width * 0.7f, midY));
    view.onMouseEvent(mouse(NUIMouseEventType::Move, NUIMouseButton::None, grid.right() - 4.0f, midY));
    view.onUpdate(1.0 / 60.0);
    const double once = view.getViewStartBeat();
    ASSERT(once > before, "at the right edge the view scrolls on, it was " + std::to_string(once));
    for (int i = 0; i < 30; ++i) view.onUpdate(1.0 / 60.0); // the pointer at rest (owner, 2 Jan 2027)
    const double right = view.getViewStartBeat();
    ASSERT(right > once + 1.0, "held still there it keeps scrolling");
    view.onMouseEvent(mouse(NUIMouseEventType::Move, NUIMouseButton::None, grid.x + grid.width * 0.5f, grid.y + 3.0f));
    view.onUpdate(1.0 / 60.0);
    ASSERT(std::abs(view.getViewStartBeat() - right) < 1e-6, "at the top edge it moves up or down only");
    view.onMouseEvent(mouse(NUIMouseEventType::Move, NUIMouseButton::None, grid.x + 4.0f, midY));
    view.onUpdate(1.0 / 60.0);
    ASSERT(view.getViewStartBeat() < right && view.getViewStartBeat() > right - 4.0, "at the left edge it goes back a little, not to bar 1");
    view.onMouseEvent(mouse(NUIMouseEventType::Up, NUIMouseButton::Left, grid.x + grid.width * 0.5f, midY));
    const double let = view.getViewStartBeat();
    for (int i = 0; i < 30; ++i) view.onUpdate(1.0 / 60.0);
    ASSERT(std::abs(view.getViewStartBeat() - let) < 1e-6, "let go, it stops");
    PASS("a note drag near an edge never jumps the view");
}

// Owner, 2 Jan 2027: hold a note still at the edge and it keeps going, as on the timeline.
static void test_a_note_held_at_the_edge_goes_on_with_the_view() {
    PianoRollView view;
    view.setBounds({0.0f, 0.0f, 900.0f, 600.0f});
    view.onResize(900, 600);
    view.setBeatsPerBar(4);
    view.setTotalDurationBeats(32.0);
    std::vector<MidiNote> column(128); // one on every key, so the press lands on a note at any height
    for (int pitch = 0; pitch < 128; ++pitch) {
        column[pitch].pitch = pitch;
        column[pitch].startBeat = 12.0;
        column[pitch].durationBeats = 4.0;
        column[pitch].velocity = 0.8f;
    }
    view.setNotes(column);
    view.setViewWindow(8.0, 16.0);
    for (int i = 0; i < 60; ++i) view.onUpdate(1.0 / 60.0);
    const NUIRect grid = view.getGridBounds();
    const float y = grid.y + grid.height * 0.5f;
    const float press = grid.x + grid.width * static_cast<float>((14.0 - view.getViewStartBeat()) / view.getViewDurationBeats());
    auto mouse = [](NUIMouseEventType type, NUIMouseButton button, float x, float at) {
        NUIMouseEvent e;
        e.type = type;
        e.button = button;
        e.position = {x, at};
        e.pressed = type == NUIMouseEventType::Down;
        e.released = type == NUIMouseEventType::Up;
        NUIComponent::notePointerGesture(e); // as the app's own dispatch does
        return e;
    };
    const auto furthest = [&] {
        double start = 0.0;
        for (const auto& note : view.getNotes()) start = std::max(start, note.startBeat);
        return start;
    };
    view.onMouseEvent(mouse(NUIMouseEventType::Down, NUIMouseButton::Left, press, y));
    const double atPress = view.getViewStartBeat();
    for (int i = 0; i < 30; ++i) view.onUpdate(1.0 / 60.0);
    ASSERT(view.getViewStartBeat() == atPress, "a press alone scrolls nothing");
    view.onMouseEvent(mouse(NUIMouseEventType::Move, NUIMouseButton::None, grid.right() - 2.0f, y));
    const double dragged = furthest(), from = view.getViewStartBeat();
    ASSERT(dragged > 13.0, "the note is being dragged (so the next checks are not vacuous)");
    for (int i = 0; i < 30; ++i) view.onUpdate(1.0 / 60.0);
    const double scrolled = view.getViewStartBeat() - from;
    ASSERT(scrolled > 1.0, "the pointer at rest, the view goes on");
    ASSERT(std::abs(furthest() - dragged - scrolled) <= 1.01, "and the note stays under the pointer");
    view.onMouseEvent(mouse(NUIMouseEventType::Up, NUIMouseButton::Left, grid.right() - 2.0f, y));
    const double dropped = furthest();
    for (int i = 0; i < 30; ++i) view.onUpdate(1.0 / 60.0);
    ASSERT(furthest() == dropped, "let go, it stays there");
    PASS("a note held at the edge goes on with the view");
}

static void test_an_edge_scroll_ends_with_its_drag() {
    const auto inFreshView = [](const auto& scenario) {
        PianoRollView view;
        view.setBounds({0.0f, 0.0f, 900.0f, 600.0f});
        view.onResize(900, 600);
        view.setBeatsPerBar(4);
        view.setTotalDurationBeats(32.0);
        std::vector<MidiNote> column(128); // one on every key, so the press lands on a note at any height
        for (int pitch = 0; pitch < 128; ++pitch) {
            column[pitch].pitch = pitch;
            column[pitch].startBeat = 12.0;
            column[pitch].durationBeats = 4.0;
            column[pitch].velocity = 0.8f;
        }
        view.setNotes(column);
        view.setViewWindow(8.0, 16.0);
        for (int i = 0; i < 60; ++i) view.onUpdate(1.0 / 60.0);
        const NUIRect grid = view.getGridBounds();
        const float y = grid.y + grid.height * 0.5f;
        const float press = grid.x + grid.width * static_cast<float>((14.0 - view.getViewStartBeat()) / view.getViewDurationBeats());
        auto mouse = [](NUIMouseEventType type, NUIMouseButton button, float x, float at) {
            NUIMouseEvent e;
            e.type = type;
            e.button = button;
            e.position = {x, at};
            e.pressed = type == NUIMouseEventType::Down;
            e.released = type == NUIMouseEventType::Up;
            NUIComponent::notePointerGesture(e); // as the app's own dispatch does
            return e;
        };
        scenario(view, mouse, press, grid.right() - 2.0f, y);
    };
    // Let go and pressed again before a frame: the new press does not go on from the old place.
    inFreshView([](PianoRollView& view, auto mouse, float middle, float edge, float y) {
        view.onMouseEvent(mouse(NUIMouseEventType::Down, NUIMouseButton::Left, middle, y));
        view.onMouseEvent(mouse(NUIMouseEventType::Move, NUIMouseButton::None, edge, y));
        view.onMouseEvent(mouse(NUIMouseEventType::Up, NUIMouseButton::Left, edge, y));
        view.onMouseEvent(mouse(NUIMouseEventType::Down, NUIMouseButton::Left, middle, y + 60.0f)); // on another note
        const double at = view.getViewStartBeat();
        for (int i = 0; i < 30; ++i) view.onUpdate(1.0 / 60.0);
        ASSERT(view.getViewStartBeat() == at, "a fresh press scrolls nothing by itself");
    });
    // The window loses the keyboard mid-drag and the release never comes.
    inFreshView([](PianoRollView& view, auto mouse, float middle, float edge, float y) {
        view.onMouseEvent(mouse(NUIMouseEventType::Down, NUIMouseButton::Left, middle, y));
        view.onMouseEvent(mouse(NUIMouseEventType::Move, NUIMouseButton::None, edge, y));
        const double from = view.getViewStartBeat();
        view.onUpdate(1.0 / 60.0);
        ASSERT(view.getViewStartBeat() > from, "it is scrolling (so the next check is not vacuous)");
        NUIComponent::resetPointerGestureState();
        const double lost = view.getViewStartBeat();
        for (int i = 0; i < 30; ++i) view.onUpdate(1.0 / 60.0);
        ASSERT(view.getViewStartBeat() == lost, "focus lost, the view stops");
    });
    // Pulled to the edge, then out over the top and back to the left: the view follows the pointer, not its last place inside.
    inFreshView([](PianoRollView& view, auto mouse, float middle, float edge, float y) {
        view.onMouseEvent(mouse(NUIMouseEventType::Down, NUIMouseButton::Left, middle, y));
        view.onMouseEvent(mouse(NUIMouseEventType::Move, NUIMouseButton::None, edge, y));
        view.onMouseEvent(mouse(NUIMouseEventType::Move, NUIMouseButton::None, middle, -40.0f));
        const double at = view.getViewStartBeat();
        for (int i = 0; i < 30; ++i) view.onUpdate(1.0 / 60.0);
        ASSERT(view.getViewStartBeat() == at, "outside the editor, away from the side edges, nothing scrolls sideways");
    });
    NUIComponent::resetPointerGestureState();
    PASS("an edge scroll ends with its drag");
}

static void test_a_shorter_pattern_leaves_the_view_where_it_is() {
    PianoRollView view;
    view.setBounds({0.0f, 0.0f, 900.0f, 600.0f});
    view.onResize(900, 600);
    view.setBeatsPerBar(4);
    MidiNote near{}, far{};
    near.pitch = far.pitch = 60;
    near.velocity = far.velocity = 0.8f;
    near.durationBeats = far.durationBeats = 1.0;
    far.startBeat = 84.0;
    view.setTotalDurationBeats(88.0);
    view.setNotes({near, far});
    view.setViewWindow(80.0, 16.0);
    view.setTotalDurationBeats(8.0); // the far note was deleted
    view.setNotes({near});
    for (int i = 0; i < 60; ++i) view.onUpdate(1.0 / 60.0);
    ASSERT(std::abs(view.getViewStartBeat() - 80.0) < 0.01, "deleting the last note leaves the view there");
    view.setViewWindow(0.0, 16.0);
    ASSERT(std::abs(view.getScrollDomainEndBeats() - 40.0) < 0.001, "back at the start, the room is the pattern's again");
    PASS("a shorter pattern leaves the view where it is");
}

// SPEC 3 §5.2 (owner ruling): a right-drag, or Ctrl+left-drag, on the piano-roll ruler makes a
// loop zone; a plain left press still scrubs. Esc, or a Select-tool press on empty grid, clears
// it. Since V82-PR1 the drag also selects the notes inside the zone (PianoRollDuplicateTest).
static void test_ruler_draws_and_clears_a_loop_zone() {
    PianoRollView view;
    view.setBounds({0.0f, 0.0f, 900.0f, 600.0f});
    view.onResize(900, 600);
    view.setBeatsPerBar(4);
    view.setTotalDurationBeats(16.0);
    view.setViewWindow(0.0, 16.0);

    int notifications = 0;
    std::optional<std::pair<double, double>> last;
    view.setOnLoopZoneChanged([&](std::optional<std::pair<double, double>> zone) {
        ++notifications;
        last = zone;
    });

    const NUIRect ruler = view.getRulerBounds();
    ASSERT(ruler.width > 100.0f, "the ruler is laid out");
    const double ppb = static_cast<double>(view.getGridBounds().width) / view.getViewDurationBeats();
    const float y = ruler.y + ruler.height * 0.5f;
    const auto xAt = [&](double beat) { return ruler.x + static_cast<float>(beat * ppb); };
    auto mouse = [](NUIMouseEventType type, NUIMouseButton button, float x, float y, NUIModifiers mods = NUIModifiers::None) {
        NUIMouseEvent e;
        e.type = type;
        e.button = button;
        e.position = {x, y};
        e.pressed = type == NUIMouseEventType::Down;
        e.released = type == NUIMouseEventType::Up;
        e.modifiers = mods;
        return e;
    };

    // Right-drag from ~beat 4 to ~beat 8.
    view.onMouseEvent(mouse(NUIMouseEventType::Down, NUIMouseButton::Right, xAt(4.02), y));
    view.onMouseEvent(mouse(NUIMouseEventType::Move, NUIMouseButton::None, xAt(7.98), y));
    view.onMouseEvent(mouse(NUIMouseEventType::Up, NUIMouseButton::Right, xAt(7.98), y));
    ASSERT(notifications == 1 && last.has_value(), "a right-drag on the ruler makes one zone");
    ASSERT(std::abs(last->first - 4.0) < 1e-6 && std::abs(last->second - 8.0) < 1e-6,
           "the zone snaps to the editor's grid: [4, 8)");
    ASSERT(view.getLoopZone().has_value(), "the view keeps the zone");

    // A scrub or a left click, inside the zone or outside, only moves the playhead (owner, 27 Dec 2026), as on the
    // timeline.
    const float numbers = ruler.bottom() - 6.0f; // below the zone's own lane
    const auto click = [&](double from, double to) {
        view.onMouseEvent(mouse(NUIMouseEventType::Down, NUIMouseButton::Left, xAt(from), numbers));
        if (to != from) view.onMouseEvent(mouse(NUIMouseEventType::Move, NUIMouseButton::None, xAt(to), numbers));
        view.onMouseEvent(mouse(NUIMouseEventType::Up, NUIMouseButton::Left, xAt(to), numbers));
    };
    click(1.0, 2.0);
    click(6.0, 6.0);
    ASSERT(notifications == 1 && view.getLoopZone().has_value(), "a scrub outside and a click inside keep the zone");
    click(2.0, 2.0);
    ASSERT(notifications == 1 && view.getLoopZone().has_value() && std::abs(view.getPlayheadBeat() - 2.0) < 0.05,
           "a click outside goes there and keeps it");

    // Esc clears it.
    NUIKeyEvent esc;
    esc.keyCode = NUIKeyCode::Escape;
    esc.pressed = true;
    view.onKeyEvent(esc);
    ASSERT(notifications == 1 && view.getLoopZone() && !view.isLoopZoneHighlighted(), "Esc takes the stripes, not the loop");
    const float bar = view.getRulerBounds().y + 8.0f;
    view.onMouseEvent(mouse(NUIMouseEventType::Down, NUIMouseButton::Left, xAt(8.0), bar));
    view.onMouseEvent(mouse(NUIMouseEventType::Up, NUIMouseButton::Left, xAt(10.0), bar));
    ASSERT(notifications == 2 && std::abs(view.getLoopZone()->second - 10.0) < 1e-6 && !view.isLoopZoneHighlighted(),
           "resizing the loop by its bar does not bring the stripes back");
    view.onKeyEvent(esc);
    ASSERT(notifications == 3 && !last.has_value() && !view.getLoopZone(), "the next Esc clears the loop");

    // Ctrl+left-drag makes one too; a right press on the grid clears it.
    view.onMouseEvent(mouse(NUIMouseEventType::Down, NUIMouseButton::Left, xAt(1.0), y, NUIModifiers::Ctrl));
    view.onMouseEvent(mouse(NUIMouseEventType::Up, NUIMouseButton::Left, xAt(3.0), y, NUIModifiers::Ctrl));
    ASSERT(view.getLoopZone().has_value(), "Ctrl+left-drag on the ruler makes a zone");
    view.setTool(PianoRollTool::Pointer);
    const NUIRect grid = view.getGridBounds();
    // At beat 0.25: outside the [1, 3) highlight whatever the grid's width (the FD-63 inspector narrows it).
    view.onMouseEvent(mouse(NUIMouseEventType::Down, NUIMouseButton::Right, xAt(0.25), grid.y + 40.0f));
    view.onMouseEvent(mouse(NUIMouseEventType::Up, NUIMouseButton::Right, xAt(0.25), grid.y + 40.0f));
    ASSERT(!view.getLoopZone(), "a right press on the grid clears the zone");

    // A drag past the pattern end is clamped to it: past the end there is only silence to loop
    // (review, #970). The pattern here is 16 beats.
    view.onMouseEvent(mouse(NUIMouseEventType::Down, NUIMouseButton::Right, xAt(12.0), y));
    view.onMouseEvent(mouse(NUIMouseEventType::Move, NUIMouseButton::None, xAt(20.0), y));
    view.onMouseEvent(mouse(NUIMouseEventType::Up, NUIMouseButton::Right, xAt(20.0), y));
    ASSERT(view.getLoopZone().has_value() && std::abs(view.getLoopZone()->first - 12.0) < 1e-6 &&
               std::abs(view.getLoopZone()->second - 16.0) < 1e-6,
           "a zone dragged past the pattern end stops at the end: [12, 16)");

    // Shortening the pattern cuts the zone to the new end, and the listener hears it (#970).
    notifications = 0;
    view.setLoopZone(std::make_pair(8.0, 16.0));
    view.setTotalDurationBeats(12.0);
    ASSERT(notifications == 1 && last.has_value() && std::abs(last->first - 8.0) < 1e-6 &&
               std::abs(last->second - 12.0) < 1e-6,
           "a 16 -> 12 beat pattern cuts [8, 16) to [8, 12)");
    // A zone wholly past the new end ends.
    view.setTotalDurationBeats(16.0);
    view.setLoopZone(std::make_pair(12.0, 16.0));
    view.setTotalDurationBeats(8.0);
    ASSERT(!view.getLoopZone() && notifications == 2 && !last.has_value(),
           "a zone wholly past the new end is cleared");

    // The bar in the ruler's top lane is the same tool as on the timeline: its middle moves the zone, its end resizes it.
    view.setTotalDurationBeats(16.0);
    view.setLoopZone(std::make_pair(4.0, 8.0));
    notifications = 0;
    const float lane = view.getRulerBounds().y + 8.0f;
    view.onMouseEvent(mouse(NUIMouseEventType::Down, NUIMouseButton::Left, xAt(6.0), lane));
    view.onMouseEvent(mouse(NUIMouseEventType::Move, NUIMouseButton::None, xAt(8.0), lane));
    ASSERT(view.getLoopZone() && std::abs(view.getLoopZone()->first - 6.0) < 1e-6 && notifications == 0,
           "the zone follows the pointer before the release");
    view.onMouseEvent(mouse(NUIMouseEventType::Move, NUIMouseButton::None, xAt(40.0), lane));
    view.onMouseEvent(mouse(NUIMouseEventType::Up, NUIMouseButton::Left, xAt(40.0), lane));
    ASSERT(view.getLoopZone() && std::abs(view.getLoopZone()->first - 12.0) < 1e-6 &&
               std::abs(view.getLoopZone()->second - 16.0) < 1e-6 && notifications == 1,
           "it stops at the pattern's end at full length, and playback hears it once");
    view.onMouseEvent(mouse(NUIMouseEventType::Down, NUIMouseButton::Left, xAt(12.0), lane));
    view.onMouseEvent(mouse(NUIMouseEventType::Up, NUIMouseButton::Left, xAt(10.0), lane));
    ASSERT(view.getLoopZone() && std::abs(view.getLoopZone()->first - 10.0) < 1e-6 &&
               std::abs(view.getLoopZone()->second - 16.0) < 1e-6, "its end resizes it");
    PASS("the ruler makes a loop zone; Esc and a right click clear it");
}


// SPEC 3 §5.1: a key shows pressed while a note is pressed in the grid or the key itself is
// clicked, follows a note dragged to a new row, and eases back out after release instead of
// snapping. A real note layer and key lane, wired the way PianoRollView wires them.
static void test_pressed_notes_press_their_keys() {
    constexpr float kPpb = 80.0f;
    constexpr float kKey = 24.0f;
    PianoRollNoteLayer layer;
    layer.setBounds(NUIRect(0.0f, 0.0f, 1600.0f, 128.0f * kKey));
    layer.setPixelsPerBeat(kPpb);
    layer.setKeyHeight(kKey);
    layer.setSnap(SnapGrid::Quarter);
    layer.setTool(GlobalTool::Pencil);
    layer.setVisible(true);
    PianoRollKeyLane keys;
    keys.setBounds(NUIRect(0.0f, 0.0f, 58.0f, 128.0f * kKey));
    keys.setKeyHeight(kKey);
    keys.setVisible(true);
    layer.setOnKeyPressChanged([&keys](int pitch, bool down) {
        if (down) keys.pressKey(pitch); else keys.releaseKey(pitch);
    });
    auto rowY = [&](int pitch) { return (127.0f - static_cast<float>(pitch)) * kKey + kKey * 0.5f; };
    auto event = [](NUIMouseEventType type, float x, float y) {
        NUIMouseEvent e;
        e.type = type;
        e.position = NUIPoint(x, y);
        e.button = NUIMouseButton::Left;
        e.pressed = type == NUIMouseEventType::Down;
        e.released = type == NUIMouseEventType::Up;
        return e;
    };

    ASSERT(!keys.isKeyHeld(60) && keys.keyPressLevel(60) == 0.0f, "at rest before any press");
    layer.onMouseEvent(event(NUIMouseEventType::Down, 0.1f * kPpb, rowY(60)));
    ASSERT(keys.isKeyHeld(60) && keys.keyPressLevel(60) == 1.0f, "a pencil press in the grid presses its key at once");
    layer.onMouseEvent(event(NUIMouseEventType::Up, 0.1f * kPpb, rowY(60)));
    ASSERT(!keys.isKeyHeld(60), "release lets the key go");
    ASSERT(keys.keyPressLevel(60) == 1.0f, "but it does not snap off: it eases out");
    keys.onUpdate(PianoRollKeyLane::kKeyReleaseSeconds * 0.5);
    ASSERT(std::abs(keys.keyPressLevel(60) - 0.5f) < 0.01f, "half way through the release, half pressed");
    keys.onUpdate(PianoRollKeyLane::kKeyReleaseSeconds);
    ASSERT(keys.keyPressLevel(60) == 0.0f, "and back at rest when the release is over");

    // Grab that note and drag it two rows up: the key follows the note.
    layer.setTool(GlobalTool::Pointer);
    layer.onMouseEvent(event(NUIMouseEventType::Down, 0.4f * kPpb, rowY(60)));
    ASSERT(keys.isKeyHeld(60), "grabbing a note presses its key");
    layer.onMouseEvent(event(NUIMouseEventType::Move, 0.4f * kPpb, rowY(62)));
    ASSERT(keys.isKeyHeld(62) && !keys.isKeyHeld(60), "dragged to 62, key 62 is down and 60 came back up");
    layer.onMouseEvent(event(NUIMouseEventType::Up, 0.4f * kPpb, rowY(62)));
    ASSERT(!keys.isKeyHeld(62), "and release lets it go");

    // The key itself: down on press, up on release.
    keys.onMouseEvent(event(NUIMouseEventType::Down, 20.0f, rowY(64)));
    ASSERT(keys.isKeyHeld(64) && keys.keyPressLevel(64) == 1.0f, "a click on a key presses it");
    keys.onMouseEvent(event(NUIMouseEventType::Up, 20.0f, rowY(64)));
    ASSERT(!keys.isKeyHeld(64), "and releasing lets it go");
    PASS("pressed notes and keys show their keys pressed, and ease back out");
}

// SPEC 3 §5.1: the velocity lane's beat 0 sits under the grid's. Its label sidebar was a
// hard-coded 76 px after the key lane shrank to 58, so every stem drew 18 px right of its
// note, a click on a note's own x missed it (the hit window is +-10 px), and a click on a
// beat-0 stem landed in the "sidebar" and flipped Velocity/Pan instead of editing.
static void test_velocity_lane_lines_up_with_the_grid() {
    PianoRollView view;
    view.setBounds({0.0f, 0.0f, 900.0f, 600.0f});
    view.onResize(900, 600);
    view.setBeatsPerBar(4);
    view.setTotalDurationBeats(16.0);
    view.setViewWindow(0.0, 16.0);

    std::vector<MidiNote> notes;
    notes.push_back({60, 0.0, 1.0, 0.2f, 0.0f, 0, false, false, 1.0f}); // beat 0
    notes.push_back({64, 4.0, 1.0, 0.2f, 0.0f, 0, false, false, 1.0f}); // beat 4
    view.setNotes(notes);

    const NUIRect grid = view.getGridBounds();
    const double ppb = static_cast<double>(grid.width) / view.getViewDurationBeats();
    // Near the top of the lane (the panel is the view's bottom 132 px since FD-63 added Chance and
    // Ratchet; its value area runs from bottom - 8 up by height - 28), so a hit sets a high velocity.
    const float laneY = 600.0f - 24.0f - 8.0f - (132.0f - 28.0f) * 0.9f; // above the 24 px status line
    auto press = [&](float x) {
        NUIMouseEvent down;
        down.type = NUIMouseEventType::Down;
        down.button = NUIMouseButton::Left;
        down.position = {x, laneY};
        down.pressed = true;
        view.onMouseEvent(down);
        NUIMouseEvent up = down;
        up.type = NUIMouseEventType::Up;
        up.pressed = false;
        up.released = true;
        view.onMouseEvent(up);
    };

    press(grid.x + static_cast<float>(4.0 * ppb));
    ASSERT(view.getNotes()[1].velocity > 0.8f,
           "a click on the lane at a note's own x (beat 4) edits that note's velocity");
    press(grid.x + 1.0f);
    ASSERT(view.getNotes()[0].velocity > 0.8f,
           "a click on the beat-0 stem edits velocity, not the Velocity/Pan sidebar");
    PASS("the velocity lane lines up with the grid");
}

// SPEC 3 §5.1: while this pattern plays, the keys of the notes under the playhead light up;
// they follow the playhead, go dark when another pattern plays, and ease out, not snap off.
static void test_playback_lights_the_keys_under_the_playhead() {
    PianoRollView view;
    view.setBounds({0.0f, 0.0f, 900.0f, 600.0f});
    view.onResize(900, 600);
    view.setTotalDurationBeats(8.0);
    std::vector<MidiNote> notes;
    notes.push_back({60, 0.0, 1.0, 0.8f, 0.0f, 0, false, false, 1.0f}); // [0, 1)
    notes.push_back({64, 2.0, 1.0, 0.8f, 0.0f, 0, false, false, 1.0f}); // [2, 3)
    notes.push_back({67, 2.0, 1.0, 0.8f, 0.0f, 0, false, true, 1.0f});  // deleted: never lights
    view.setNotes(notes);

    view.setPlaybackKeysActive(true);
    view.setPlayheadBeat(0.5);
    ASSERT(view.isKeyPlaying(60) && !view.isKeyPlaying(64), "at beat 0.5 only C (60) is under the playhead");
    view.setPlayheadBeat(1.5);
    ASSERT(!view.isKeyPlaying(60) && !view.isKeyPlaying(64), "between notes, no key is playing");
    view.setPlayheadBeat(2.5);
    ASSERT(view.isKeyPlaying(64) && !view.isKeyPlaying(67), "at 2.5 E (64) plays; a deleted note never lights");
    ASSERT(!view.isKeyPlaying(60), "and the end is exclusive: 60 ended at 1");

    // The panel clears the flag when another pattern (or nothing) is playing.
    view.setPlaybackKeysActive(false);
    view.setPlayheadBeat(2.5);
    ASSERT(!view.isKeyPlaying(64), "not this pattern playing: no key lights, even with a note under the playhead");

    // Release eases out on the key lane itself.
    PianoRollKeyLane keys;
    std::array<bool, 128> on{};
    on[60] = true;
    keys.setPlayingPitches(on);
    ASSERT(keys.isKeyPlaying(60) && keys.keyPlayLevel(60) == 1.0f, "a playing key is fully lit at once");
    keys.setPlayingPitches(std::array<bool, 128>{});
    ASSERT(!keys.isKeyPlaying(60) && keys.keyPlayLevel(60) == 1.0f, "when its note ends it does not snap off");
    keys.onUpdate(PianoRollKeyLane::kPlayReleaseSeconds * 0.5);
    ASSERT(std::abs(keys.keyPlayLevel(60) - 0.5f) < 0.01f, "half way through the release, half lit");
    keys.onUpdate(PianoRollKeyLane::kPlayReleaseSeconds);
    ASSERT(keys.keyPlayLevel(60) == 0.0f, "then at rest");
    PASS("playback lights the keys under the playhead, only for this pattern, and eases them out");
}

static void test_scroll_domain_floor_and_growth() {
    PianoRollView view;
    view.setBounds({0.0f, 0.0f, 900.0f, 600.0f});
    view.onResize(900, 600);
    view.setBeatsPerBar(4);

    // Empty: fixed 16-bar floor (64 beats @ 4/4), regardless of the (short)
    // default pattern length.
    view.setTotalDurationBeats(16.0);
    view.setNotes({});
    ASSERT(std::abs(view.getScrollDomainEndBeats() - 64.0) < 0.001,
           "empty piano roll scroll domain is 16 bars");

    // Content appears: dynamic padding (short content < 16 bars → +8 bars),
    // matching the Track Manager's smart domain. A 4-bar pattern becomes 12.
    AestraUI::MidiNote n;
    n.startBeat = 0.0; n.durationBeats = 1.0; n.pitch = 60; n.velocity = 100;
    view.setNotes({n});
    ASSERT(std::abs(view.getScrollDomainEndBeats() - 48.0) < 0.001,
           "content-bearing domain is pattern end + 8 bars");

    // Long content (>= 64 bars) pads by 12.5%: 80 bars → 90 bars.
    view.setTotalDurationBeats(320.0);
    view.setNotes({n});
    ASSERT(std::abs(view.getScrollDomainEndBeats() - 360.0) < 0.001,
           "long content grows the domain by 12.5%");

    // Time signature changes recompute the empty floor (3/4 → 48 beats).
    view.setTotalDurationBeats(12.0);
    view.setNotes({});
    view.setBeatsPerBar(3);
    ASSERT(std::abs(view.getScrollDomainEndBeats() - 48.0) < 0.001,
           "empty floor follows the beat-per-bar count");

    PASS("scroll domain: 16-bar empty floor + dynamic content growth");
}

// ---------------------------------------------------------------------------
// Main
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// SPEC 3 §2.5: a pencil click places the note in the cell UNDER the pointer.
// Placement rounded to the nearest grid line, so a click in the right half of a
// cell started the note on the NEXT cell, to the right of the pointer (and the
// pencil's phantom preview, faithfully, too). Drives a real note layer.
// ---------------------------------------------------------------------------
static void test_pencil_places_in_the_cell_under_the_pointer() {
    constexpr float kPpb = 80.0f;
    constexpr float kKey = 24.0f;
    PianoRollNoteLayer layer;
    layer.setBounds(NUIRect(0.0f, 0.0f, 1600.0f, 128.0f * kKey));
    layer.setPixelsPerBeat(kPpb);
    layer.setKeyHeight(kKey);
    layer.setSnap(SnapGrid::Quarter); // 0.25-beat cells
    layer.setTool(GlobalTool::Pencil);
    layer.setVisible(true);

    // Beat 0.45 is in cell [0.25, 0.5), right of its middle: rounding gives 0.5.
    const float x = 0.45f * kPpb;
    const float y = (127.0f - 60.0f) * kKey + kKey * 0.5f;
    NUIMouseEvent press;
    press.type = NUIMouseEventType::Down;
    press.position = NUIPoint(x, y);
    press.button = NUIMouseButton::Left;
    press.pressed = true;
    layer.onMouseEvent(press);
    NUIMouseEvent release = press;
    release.type = NUIMouseEventType::Up;
    release.pressed = false;
    release.released = true;
    layer.onMouseEvent(release);

    const auto& notes = layer.getNotes();
    ASSERT(notes.size() == 1, "one pencil click places one note, got " + std::to_string(notes.size()));
    ASSERT(std::abs(notes[0].startBeat - 0.25) < 1e-9,
           "the note starts on the cell under the pointer (0.25), not the next line (0.5); got " +
               std::to_string(notes[0].startBeat));
    PASS("pencil places the note in the cell under the pointer");
}

// Review, #959: with bar snap, a double-click at beat 3.5 is two presses. The first places a
// note on the snapped cell (0..1), NOT under the pointer; the second looked only under the
// pointer, found nothing, and added a duplicate on top of the first. It must open that note.
static void test_bar_snap_double_click_does_not_duplicate() {
    constexpr float kPpb = 80.0f;
    constexpr float kKey = 24.0f;
    PianoRollNoteLayer layer;
    layer.setBounds(NUIRect(0.0f, 0.0f, 1600.0f, 128.0f * kKey));
    layer.setPixelsPerBeat(kPpb);
    layer.setKeyHeight(kKey);
    layer.setSnap(SnapGrid::Bar);
    layer.setTool(GlobalTool::Pencil);
    layer.setVisible(true);

    const NUIPoint at(3.5f * kPpb, (127.0f - 60.0f) * kKey + kKey * 0.5f);
    auto click = [&]() {
        NUIMouseEvent press;
        press.type = NUIMouseEventType::Down;
        press.position = at;
        press.button = NUIMouseButton::Left;
        press.pressed = true;
        layer.onMouseEvent(press);
        NUIMouseEvent release = press;
        release.type = NUIMouseEventType::Up;
        release.pressed = false;
        release.released = true;
        layer.onMouseEvent(release);
    };
    click(); // places a note on the snapped cell
    ASSERT(layer.getNotes().size() == 1, "the first click places one note");
    ASSERT(std::abs(layer.getNotes()[0].startBeat - 0.0) < 1e-9, "on the bar-snapped cell, not under the pointer");
    click(); // same spot within the double-click window
    ASSERT(layer.getNotes().size() == 1, "the double-click opens that note instead of adding a duplicate; got " +
                                             std::to_string(layer.getNotes().size()) + " notes");
    PASS("a bar-snap double-click does not duplicate the note it just placed");
}

// Review, #981: Alt+drag copy commits live every frame. Without the layer's own undo stack each
// of those commits became its own CommandHistory entry, so one copy gesture needed several
// Ctrl+Z. Every commit after the gesture's first must be flagged as a continuation.
// The live commit also sorts notes_, which moved the clone out from under copyDragIndices_:
// later frames then dragged a different note (here B), so the gesture destroyed a note.
static void test_alt_drag_copy_is_one_gesture_and_moves_only_the_clone() {
    constexpr float kPpb = 80.0f;
    constexpr float kKey = 24.0f;
    PianoRollNoteLayer layer;
    layer.setBounds(NUIRect(0.0f, 0.0f, 1600.0f, 128.0f * kKey));
    layer.setPixelsPerBeat(kPpb);
    layer.setKeyHeight(kKey);
    layer.setSnap(SnapGrid::Beat);
    layer.setTool(GlobalTool::Pointer);
    layer.setVisible(true);
    // A at beat 0 (pitch 60) and B at beat 4 (pitch 64): after A's clone is committed once,
    // sorting places it before B, so the clone's original index now holds B.
    layer.setNotes({{60, 0.0, 1.0, 0.8f, 0.0f, 0, false, false, 1.0f},
                    {64, 4.0, 1.0, 0.8f, 0.0f, 0, false, false, 1.0f}});

    int commits = 0;
    int newEntries = 0; // commits the owner records as a new history entry
    layer.setOnNotesChanged([&](const std::vector<MidiNote>&) {
        ++commits;
        if (!layer.isContinuingEdit()) ++newEntries;
    });

    const float y = (127.0f - 60.0f) * kKey + kKey * 0.5f;
    NUIMouseEvent press;
    press.type = NUIMouseEventType::Down;
    press.position = NUIPoint(0.5f * kPpb, y);
    press.button = NUIMouseButton::Left;
    press.pressed = true;
    press.modifiers = NUIModifiers::Alt;
    layer.onMouseEvent(press);

    NUIMouseEvent move;
    move.type = NUIMouseEventType::Move;
    move.modifiers = NUIModifiers::Alt;
    for (float beat : {1.5f, 2.5f, 3.5f}) { // clone ends at beat 3 (A's start 0 + 3 beats)
        move.position = NUIPoint(beat * kPpb, y);
        layer.onMouseEvent(move);
    }
    NUIMouseEvent release = move;
    release.type = NUIMouseEventType::Up;
    release.button = NUIMouseButton::Left;
    release.released = true;
    layer.onMouseEvent(release);

    ASSERT(commits >= 2, "the copy drag commits live (precondition), got " + std::to_string(commits) + " commits");
    ASSERT(newEntries == 1, "one Alt+drag copy is one history entry, got " + std::to_string(newEntries));

    std::vector<std::pair<int, double>> live;
    for (const auto& n : layer.getNotes())
        if (!n.isDeleted) live.emplace_back(n.pitch, n.startBeat);
    std::sort(live.begin(), live.end());
    std::string got;
    for (const auto& [p, b] : live) got += " (" + std::to_string(p) + "@" + std::to_string(b) + ")";
    const std::vector<std::pair<int, double>> expected = {{60, 0.0}, {60, 3.0}, {64, 4.0}};
    ASSERT(live == expected, "original A stays, its clone lands at beat 3, B is untouched; got" + got);
    PASS("Alt+drag copy is one gesture and moves only the clone");
}

// Review, #981 round 2: mid copy-drag the clones sit unsorted at the end of the notes, so the
// renderer's "first note past the view ends the scan" skipped a visible clone whenever an
// off-screen note came before it. The clone must be drawn while it is being dragged.
class NoteBodyRecorder : public Aestra::Testing::NullRenderer {
public:
    std::vector<NUIRect> strokes;
    void fillRoundedRect(const NUIRect& r, float, const NUIColor&) override { strokes.push_back(r); }
    void fillRect(const NUIRect& r, const NUIColor&) override { strokes.push_back(r); } // square notes since FD-63
};

static void test_alt_drag_clone_is_drawn_while_dragging() {
    constexpr float kPpb = 80.0f;
    constexpr float kKey = 24.0f;
    PianoRollNoteLayer layer;
    layer.setBounds(NUIRect(0.0f, 0.0f, 1600.0f, 128.0f * kKey)); // 20 beats visible
    layer.setPixelsPerBeat(kPpb);
    layer.setKeyHeight(kKey);
    layer.setSnap(SnapGrid::Beat);
    layer.setTool(GlobalTool::Pointer);
    layer.setVisible(true);
    layer.setNotes({{60, 0.0, 1.0, 0.8f, 0.0f, 0, false, false, 1.0f},
                    {64, 30.0, 1.0, 0.8f, 0.0f, 0, false, false, 1.0f}}); // B is off-screen

    const float y = (127.0f - 60.0f) * kKey + kKey * 0.5f;
    NUIMouseEvent press;
    press.type = NUIMouseEventType::Down;
    press.position = NUIPoint(0.5f * kPpb, y);
    press.button = NUIMouseButton::Left;
    press.pressed = true;
    press.modifiers = NUIModifiers::Alt;
    layer.onMouseEvent(press);
    NUIMouseEvent move;
    move.type = NUIMouseEventType::Move;
    move.modifiers = NUIModifiers::Alt;
    move.position = NUIPoint(3.5f * kPpb, y); // clone to beat 3
    layer.onMouseEvent(move);

    NoteBodyRecorder rec;
    layer.onRender(rec); // still mid-drag: no release yet
    const bool cloneDrawn = std::any_of(rec.strokes.begin(), rec.strokes.end(), [&](const NUIRect& r) {
        return std::abs(r.x - (3.0f * kPpb + 1.0f)) < 1.5f;
    });
    const bool originalDrawn = std::any_of(rec.strokes.begin(), rec.strokes.end(), [&](const NUIRect& r) {
        return std::abs(r.x - 1.0f) < 1.5f;
    });
    ASSERT(originalDrawn, "precondition: the original note is drawn (" + std::to_string(rec.strokes.size()) +
                              " note bodies drawn)");
    ASSERT(cloneDrawn, "the clone being dragged is drawn even though an off-screen note precedes it");
    PASS("the Alt+drag clone is drawn while dragging");
}

// FL-style placement (owner decision 14 Dec): a Draw press places the note at the remembered
// length, and the drag MOVES that new note in time and pitch — it does not stretch its length.
// Place+drag is one gesture, so it commits once: one undo removes the note.
static void test_draw_press_places_and_drag_moves_the_new_note() {
    constexpr float kPpb = 80.0f;
    constexpr float kKey = 24.0f;
    PianoRollNoteLayer layer;
    layer.setBounds(NUIRect(0.0f, 0.0f, 1600.0f, 128.0f * kKey));
    layer.setPixelsPerBeat(kPpb);
    layer.setKeyHeight(kKey);
    layer.setSnap(SnapGrid::Beat);
    layer.setTool(GlobalTool::Pencil);
    layer.setVisible(true);

    int commits = 0;
    std::vector<MidiNote> committed;
    layer.setOnNotesChanged([&](const std::vector<MidiNote>& n) {
        ++commits;
        committed = n;
    });

    auto pressAt = [&](float beat, int pitch) {
        NUIMouseEvent press;
        press.type = NUIMouseEventType::Down;
        press.position = NUIPoint(beat * kPpb, (127.0f - pitch) * kKey + kKey * 0.5f);
        press.button = NUIMouseButton::Left;
        press.pressed = true;
        layer.onMouseEvent(press);
    };
    auto moveTo = [&](float beat, int pitch) {
        NUIMouseEvent move;
        move.type = NUIMouseEventType::Move;
        move.position = NUIPoint(beat * kPpb, (127.0f - pitch) * kKey + kKey * 0.5f);
        layer.onMouseEvent(move);
    };
    auto releaseAt = [&](float beat, int pitch) {
        NUIMouseEvent release;
        release.type = NUIMouseEventType::Up;
        release.position = NUIPoint(beat * kPpb, (127.0f - pitch) * kKey + kKey * 0.5f);
        release.button = NUIMouseButton::Left;
        release.released = true;
        layer.onMouseEvent(release);
    };

    // Press at bar 1 (beat 0) on C4 (60), drag to bar 2 (beat 4) on E4 (64).
    pressAt(0.1f, 60);
    moveTo(4.1f, 64);
    releaseAt(4.1f, 64);

    const auto& notes = layer.getNotes();
    ASSERT(notes.size() == 1, "one press+drag places exactly one note, got " + std::to_string(notes.size()));
    ASSERT(std::abs(notes[0].startBeat - 4.0) < 1e-9 && notes[0].pitch == 64,
           "the drag moves the new note to bar 2 / E4; got beat " + std::to_string(notes[0].startBeat) + " pitch " +
               std::to_string(notes[0].pitch));
    ASSERT(std::abs(notes[0].durationBeats - 1.0) < 1e-9,
           "the placed note keeps the remembered length (1 beat), not the drag distance; got " +
               std::to_string(notes[0].durationBeats));
    ASSERT(commits == 1 && committed.size() == 1, "place+drag commits once, so one undo removes the note");

    // A plain click afterwards still places at the remembered length.
    pressAt(8.1f, 55);
    releaseAt(8.1f, 55);
    const auto& afterClick = layer.getNotes();
    ASSERT(afterClick.size() == 2, "a click after the drag places a second note");
    double clickDuration = -1.0;
    for (const auto& n : afterClick)
        if (n.pitch == 55)
            clickDuration = n.durationBeats;
    ASSERT(std::abs(clickDuration - 1.0) < 1e-9,
           "a click places the remembered 1-beat length; got " + std::to_string(clickDuration));
    ASSERT(commits == 2, "the click is its own commit");
    PASS("Draw press places and the drag moves the new note");
}

// Click a note, place another: the new one took the length only, and lost Velocity, Pan, Chance and Ratchet
// (owner, 24 Dec 2026). Every way of making a note after another must carry all four.
static void test_a_new_note_takes_the_selected_notes_expressions() {
    constexpr float kPpb = 80.0f;
    constexpr float kKey = 24.0f;
    const auto press = [](PianoRollNoteLayer& layer, float beat, int pitch, NUIModifiers mods, bool twice = false) {
        NUIMouseEvent e;
        e.type = NUIMouseEventType::Down;
        e.position = NUIPoint(beat * kPpb, (127.0f - pitch) * kKey + kKey * 0.5f);
        e.button = NUIMouseButton::Left;
        e.pressed = true;
        e.doubleClick = twice;
        e.modifiers = mods;
        layer.onMouseEvent(e);
        e.type = NUIMouseEventType::Up;
        e.pressed = false;
        e.released = true;
        e.doubleClick = false;
        layer.onMouseEvent(e);
    };
    const auto key = [](PianoRollNoteLayer& layer, NUIKeyCode code) {
        NUIKeyEvent e;
        e.keyCode = code;
        e.pressed = true;
        e.modifiers = NUIModifiers::Ctrl;
        layer.onKeyEvent(e);
    };
    const auto setUp = [&](PianoRollNoteLayer& layer) {
        layer.setBounds(NUIRect(0.0f, 0.0f, 1600.0f, 128.0f * kKey));
        layer.setPixelsPerBeat(kPpb);
        layer.setKeyHeight(kKey);
        layer.setSnap(SnapGrid::Beat);
        layer.setTool(GlobalTool::Pencil);
        layer.setVisible(true);
        layer.setFocused(true);
        MidiNote plain{50, 0.0, 1.0, 0.79f};
        MidiNote shaped{60, 0.0, 1.0, 0.3f};
        shaped.pan = -0.5f;
        shaped.chance = 0.4f;
        shaped.ratchet = 3;
        layer.setNotes({plain, shaped});
        press(layer, 0.5f, 60, NUIModifiers::None); // select the shaped note
    };
    // Every note but the plain one carries the expressions, and there are as many as expected.
    const auto allCarry = [](const PianoRollNoteLayer& layer, size_t expected, float velocity = 0.3f) {
        size_t n = 0;
        for (const auto& note : layer.getNotes()) {
            if (note.isDeleted || note.pitch == 50) continue;
            ++n;
            if (std::abs(note.velocity - velocity) > 1e-5f || std::abs(note.pan + 0.5f) > 1e-5f ||
                std::abs(note.chance - 0.4f) > 1e-5f || note.ratchet != 3)
                return false;
        }
        return n == expected;
    };

    { PianoRollNoteLayer l; setUp(l); press(l, 4.1f, 62, NUIModifiers::None); press(l, 5.1f, 64, NUIModifiers::None);
      ASSERT(allCarry(l, 3), "a drawn note, and the one after it, take the selected note's expressions"); }
    { PianoRollNoteLayer l; setUp(l); press(l, 4.1f, 62, NUIModifiers::Shift);
      ASSERT(allCarry(l, 2), "a brushed note takes them"); }
    { PianoRollNoteLayer l; setUp(l); l.setChordMode(true); press(l, 4.1f, 62, NUIModifiers::None);
      ASSERT(allCarry(l, 4), "every note of a stamped chord takes them"); }
    { PianoRollNoteLayer l; setUp(l); l.setTool(GlobalTool::Pointer); press(l, 4.1f, 62, NUIModifiers::None, true);
      ASSERT(allCarry(l, 2), "a note added by double-click takes them"); }
    { PianoRollNoteLayer l; setUp(l); key(l, NUIKeyCode::C); l.setPlayheadBeat(8.0); key(l, NUIKeyCode::V);
      ASSERT(allCarry(l, 2), "a pasted note keeps them"); }
    { PianoRollNoteLayer l; setUp(l); key(l, NUIKeyCode::D);
      ASSERT(allCarry(l, 2), "a duplicated note keeps them"); }
    { // An edit made after selecting (the lanes and the inspector write to the note) counts too.
      PianoRollNoteLayer l; setUp(l);
      auto notes = l.getNotes();
      for (auto& n : notes) if (n.pitch == 60) { n.velocity = 0.9f; n.selected = true; }
      l.setNotes(notes); press(l, 4.1f, 62, NUIModifiers::None);
      ASSERT(allCarry(l, 2, 0.9f), "an edit to the selected note reaches the next one"); }
    PASS("a new note takes the selected note's expressions");
}

// Owner, 27 Dec 2026: a left press never clears the highlight, with the Select tool either; a right press does.
static void test_only_a_right_press_clears_the_zone() {
    PianoRollView view;
    view.setBounds({0.0f, 0.0f, 900.0f, 600.0f});
    view.onResize(900, 600);
    view.setBeatsPerBar(4);
    view.setTotalDurationBeats(16.0);
    view.setViewWindow(0.0, 16.0);
    view.setTool(PianoRollTool::Pointer);

    int notifications = 0;
    std::optional<std::pair<double, double>> last;
    view.setOnLoopZoneChanged([&](std::optional<std::pair<double, double>> zone) {
        ++notifications;
        last = zone;
    });
    view.setLoopZone(std::make_pair(1.0, 3.0));

    const NUIRect ruler = view.getRulerBounds();
    const double ppb = static_cast<double>(view.getGridBounds().width) / view.getViewDurationBeats();
    const auto xAt = [&](double beat) { return ruler.x + static_cast<float>(beat * ppb); };
    const NUIRect grid = view.getGridBounds();
    auto mouse = [](NUIMouseEventType type, NUIMouseButton button, NUIModifiers mods, float x, float y) {
        NUIMouseEvent e;
        e.type = type;
        e.button = button;
        e.position = {x, y};
        e.pressed = type == NUIMouseEventType::Down;
        e.released = type == NUIMouseEventType::Up;
        e.modifiers = mods;
        return e;
    };

    // Shift extends a selection instead of exiting it: a Shift press inside the zone keeps it.
    view.onMouseEvent(
        mouse(NUIMouseEventType::Down, NUIMouseButton::Left, NUIModifiers::Shift, xAt(1.5), grid.y + 40.0f));
    view.onMouseEvent(
        mouse(NUIMouseEventType::Up, NUIMouseButton::Left, NUIModifiers::Shift, xAt(1.5), grid.y + 40.0f));
    ASSERT(view.getLoopZone().has_value(), "a Shift press inside the zone does not clear it");

    view.onMouseEvent(
        mouse(NUIMouseEventType::Down, NUIMouseButton::Left, NUIModifiers::None, xAt(2.0), grid.y + 40.0f));
    view.onMouseEvent(mouse(NUIMouseEventType::Up, NUIMouseButton::Left, NUIModifiers::None, xAt(2.0), grid.y + 40.0f));
    ASSERT(view.getLoopZone().has_value() && notifications == 0, "a plain Select-tool press on empty grid keeps it");
    view.onMouseEvent(
        mouse(NUIMouseEventType::Down, NUIMouseButton::Right, NUIModifiers::None, xAt(2.5), grid.y + 40.0f));
    ASSERT(!view.getLoopZone() && notifications == 1 && !last.has_value(), "a right press clears it");
    PASS("only a right press clears the loop zone");
}

// Drag-selection is findable (D): in the Pointer tool a plain drag on empty space marquees.
static void test_pointer_plain_drag_on_empty_space_selects_inside() {
    constexpr float kPpb = 80.0f;
    constexpr float kKey = 24.0f;
    PianoRollNoteLayer layer;
    layer.setBounds(NUIRect(0.0f, 0.0f, 1600.0f, 128.0f * kKey));
    layer.setPixelsPerBeat(kPpb);
    layer.setKeyHeight(kKey);
    layer.setSnap(SnapGrid::Beat);
    layer.setTool(GlobalTool::Pointer);
    layer.setVisible(true);
    layer.setNotes(
        {{60, 1.0, 1.0, 0.8f, 0.0f, 0, false, false, 1.0f}, {62, 6.0, 1.0, 0.8f, 0.0f, 0, false, false, 1.0f}});

    auto mouse = [](NUIMouseEventType type, float x, float y) {
        NUIMouseEvent e;
        e.type = type;
        e.position = {x, y};
        e.button = NUIMouseButton::Left;
        e.pressed = type == NUIMouseEventType::Down;
        e.released = type == NUIMouseEventType::Up;
        return e;
    };
    const float y60 = (127.0f - 60.0f) * kKey + kKey * 0.5f;
    const float y62 = (127.0f - 62.0f) * kKey + kKey * 0.5f;
    // Plain drag from empty space above-left of the first note to below-right of it (not the second).
    layer.onMouseEvent(mouse(NUIMouseEventType::Down, 0.5f * kPpb, y62 - kKey));
    layer.onMouseEvent(mouse(NUIMouseEventType::Move, 3.0f * kPpb, y60 + kKey));
    layer.onMouseEvent(mouse(NUIMouseEventType::Up, 3.0f * kPpb, y60 + kKey));

    const auto& notes = layer.getNotes();
    ASSERT(notes.size() == 2 && notes[0].selected && !notes[1].selected,
           "a plain Pointer drag on empty space selects the notes inside the box only");
    PASS("Pointer plain drag on empty space marquees");
}

// A lane drag edits one note in place. It used to copy the list and re-sort it on every mouse move; the sort is not stable,
// so for notes that start together (a chord) the dragged index could land on a different note.
static void test_lane_value_edits_in_place_and_keeps_chord_order() {
    PianoRollNoteLayer layer;
    std::vector<MidiNote> chord;
    for (int pitch : {60, 64, 67, 72}) chord.push_back({pitch, 0.0, 1.0, 0.8f, 0.0f, 0, false, false, 1.0f});
    layer.setNotes(chord);
    const auto before = layer.getNotes();

    ASSERT(layer.setLaneValue(2, NoteLaneField::Velocity, 0.25f), "an in-range index is edited");
    ASSERT(layer.setLaneValue(1, NoteLaneField::Pan, -0.5f), "pan is edited the same way");
    ASSERT(!layer.setLaneValue(9, NoteLaneField::Velocity, 0.1f) && !layer.setLaneValue(-1, NoteLaneField::Velocity, 0.1f),
           "an out-of-range index is refused");
    // FD-63: chance and ratchet are lanes too, each clamped to what the engine plays.
    ASSERT(layer.setLaneValue(0, NoteLaneField::Chance, 0.4f) && layer.setLaneValue(3, NoteLaneField::Ratchet, 3.2f),
           "chance and ratchet are edited the same way");
    ASSERT(layer.setLaneValue(3, NoteLaneField::Chance, 1.7f), "an out-of-range chance is accepted and clamped");

    const auto& after = layer.getNotes();
    bool sameOrder = after.size() == before.size();
    for (size_t i = 0; sameOrder && i < after.size(); ++i) sameOrder = after[i].pitch == before[i].pitch;
    ASSERT(sameOrder, "the notes keep their order: the index still means the same note");
    ASSERT(after[2].velocity == 0.25f && after[2].pan == 0.0f, "the dragged note's velocity changed and nothing else on it");
    ASSERT(after[1].pan == -0.5f && after[1].velocity == 0.8f, "pan changed on its own note only");
    ASSERT(after[0].velocity == 0.8f && after[3].velocity == 0.8f, "the other notes are untouched");
    ASSERT(after[0].chance == 0.4f && after[0].ratchet == 1, "chance changed on its own note only");
    ASSERT(after[3].ratchet == 3 && after[3].chance == 1.0f, "a ratchet rounds to whole hits; chance clamps to 100%");
    ASSERT(after[1].chance == 1.0f && after[2].ratchet == 1, "the others keep chance 100% and x1");
    PASS("a lane edit is in place and keeps chord order");
}

// FD-63: the Ratchet lane is four equal bands, x1 at the bottom to x4 at the top.
static void test_ratchet_lane_bands() {
    const float bottom = 100.0f, h = 80.0f;
    ASSERT(ratchetFromPanelPosition(bottom, bottom, h) == 1, "the floor is x1");
    ASSERT(ratchetFromPanelPosition(bottom - 19.0f, bottom, h) == 1, "the bottom quarter is x1");
    ASSERT(ratchetFromPanelPosition(bottom - 21.0f, bottom, h) == 2, "the second quarter is x2");
    ASSERT(ratchetFromPanelPosition(bottom - 61.0f, bottom, h) == 4, "the top quarter is x4");
    ASSERT(ratchetFromPanelPosition(bottom - 500.0f, bottom, h) == 4 && ratchetFromPanelPosition(bottom + 50.0f, bottom, h) == 1,
           "above and below the lane clamp to x4 and x1");
    ASSERT(ratchetToPanelHeight(1, h) == 20.0f && ratchetToPanelHeight(4, h) == 80.0f && ratchetToPanelHeight(9, h) == 80.0f,
           "a stem is a quarter of the lane per hit, at most x4");
    PASS("the ratchet lane steps x1..x4");
}

// FD-63: the inspector says what is selected and edits it, each change one commit (one undo step).
static void test_inspector_summarizes_and_edits_the_selection() {
    auto layer = std::make_shared<PianoRollNoteLayer>();
    int commits = 0;
    layer->setOnNotesChanged([&](const std::vector<MidiNote>&) { ++commits; });
    std::vector<MidiNote> notes;
    for (int i = 0; i < 4; ++i) notes.push_back({60 + i, 8.0 + i, 1.0, 0.5f + 0.1f * i, 0.0f, 0, i < 3, false, 1.0f});
    notes[0].chance = 0.6f;
    layer->setNotes(notes);

    PianoRollInspector inspector;
    inspector.setNoteLayer(layer);
    inspector.setBeatsPerBar(4);
    inspector.setBounds(NUIRect(1000.0f, 40.0f, PianoRollInspector::kWidth, 700.0f));
    auto s = inspector.summarize();
    ASSERT(s.count == 3, "three notes are selected");
    ASSERT(s.firstBar == 3 && s.lastBar == 3, "they start in bar 3");
    ASSERT(s.velocityMixed && s.chanceMixed && s.ratchet == 1, "velocity and chance differ; all are x1");

    auto press = [&](float x, float y, bool down) {
        NUIMouseEvent e;
        e.type = down ? NUIMouseEventType::Down : NUIMouseEventType::Up;
        e.button = NUIMouseButton::Left;
        e.position = {x, y};
        e.pressed = down;
        e.released = !down;
        return inspector.onMouseEvent(e);
    };
    const NUIRect x3 = inspector.ratchetButton(3);
    press(x3.x + 4.0f, x3.y + 4.0f, true);
    ASSERT(commits == 1, "a ratchet button is one commit");
    s = inspector.summarize();
    ASSERT(s.ratchet == 3, "the selection is x3");
    ASSERT(layer->getNotes()[3].ratchet == 1, "the unselected note is untouched");

    for (int hits = 1; hits < 4; ++hits)
        ASSERT(std::abs(inspector.ratchetButton(hits).right() - inspector.ratchetButton(hits + 1).x) < 0.01f, "no dead gap between the ratchet cells");
    const std::vector<PianoRollIdea> ideas(3);
    inspector.setMuse(&ideas, -1, MuseMode::Quiet, "");
    ASSERT(inspector.ideaButton(2).height == 48.0f, "with room, an idea card has its full height");
    inspector.setBounds(NUIRect(668.0f, 42.0f, PianoRollInspector::kWidth, 434.0f)); // a 900x500 editor, under its toolbar
    ASSERT(inspector.ideaButton(2).bottom() + 26.0f <= 476.0f && inspector.ideaButton(0).height >= 28.0f, "in a low window three ideas and their key fit");
    inspector.setBounds(NUIRect(1000.0f, 40.0f, PianoRollInspector::kWidth, 700.0f));

    const NUIRect bar = inspector.velocityBar();
    press(bar.right() + 8.0f, bar.y + 3.0f, true); // the cap's right half, past the end of the slot
    press(bar.right() + 8.0f, bar.y + 3.0f, false);
    ASSERT(inspector.summarize().velocity == 1.0f && commits == 2, "the whole cap can be grabbed at the end of the bar");
    commits = 1;
    press(bar.x + bar.width * 0.25f, bar.y + 3.0f, true);
    NUIMouseEvent move;
    move.type = NUIMouseEventType::Move;
    move.button = NUIMouseButton::None;
    move.position = {bar.x + bar.width * 0.75f, bar.y + 3.0f};
    inspector.onMouseEvent(move);
    ASSERT(commits == 1, "a velocity drag commits nothing until release");
    press(bar.x + bar.width * 0.75f, bar.y + 3.0f, false);
    ASSERT(commits == 2, "the whole drag is one commit");
    s = inspector.summarize();
    ASSERT(!s.velocityMixed && std::abs(s.velocity - 0.75f) < 0.01f, "every selected note took the dragged velocity");

    NUIMouseEvent passing;
    passing.type = NUIMouseEventType::Move;
    passing.button = NUIMouseButton::None;
    passing.position = {1100.0f, 300.0f};
    ASSERT(!inspector.onMouseEvent(passing), "a move passing over the column is not claimed (a drag elsewhere keeps it)");
    PASS("the inspector summarizes and edits the selection, one commit per change");
}

// FD-66 Smart Snap: the zoom says how fine a grid you want.
static void test_smart_snap_follows_zoom() {
    ASSERT(smartSnapFor(66.0f, 4) == SnapGrid::Quarter, "the default zoom (66 px a beat) snaps to 1/4 beat, the board's 1/16");
    ASSERT(smartSnapFor(400.0f, 4) == SnapGrid::Sixteenth, "zoomed far in: 1/16 beat");
    ASSERT(smartSnapFor(140.0f, 4) == SnapGrid::Eighth, "zoomed in: 1/8 beat (17.5 px)");
    ASSERT(smartSnapFor(40.0f, 4) == SnapGrid::Half, "zoomed out a little: 1/2 beat (20 px)");
    ASSERT(smartSnapFor(20.0f, 4) == SnapGrid::Beat, "zoomed out: the beat");
    ASSERT(smartSnapFor(10.0f, 4) == SnapGrid::Bar, "zoomed far out in 4/4: the bar");
    ASSERT(smartSnapFor(10.0f, 3) == SnapGrid::Beat, "in 3/4 it stops at the beat (Bar means 4 beats)");
    bool monotonic = true;
    double last = 0.0;
    for (float ppb = 500.0f; ppb >= 5.0f; ppb -= 1.0f) {
        const double step = MusicTheory::getSnapDuration(smartSnapFor(ppb, 4));
        monotonic = monotonic && step >= last;
        last = step;
    }
    ASSERT(monotonic, "zooming out never makes the snap finer");
    ASSERT(smartSnapFor(0.0f, 4) == SnapGrid::Beat && smartSnapFor(-3.0f, 4) == SnapGrid::Beat, "a bad zoom falls back to the beat");
    PASS("Smart Snap follows the zoom");
}

// FD-66 in the view: Smart Snap is the default and follows zoom; a picked snap holds until Smart is picked again.
static void test_view_smart_snap_default_and_override() {
    PianoRollView view;
    view.setBounds({0.0f, 0.0f, 1200.0f, 600.0f});
    view.onResize(1200, 600);
    view.setBeatsPerBar(4);
    view.setTotalDurationBeats(64.0);
    view.setPixelsPerBeat(66.0f);
    ASSERT(view.isSmartSnap(), "Smart Snap is on by default");
    ASSERT(view.getSnap() == SnapGrid::Quarter, "at 66 px a beat it snaps to 1/4 beat");
    view.setPixelsPerBeat(12.0f);
    ASSERT(view.getSnap() == SnapGrid::Bar, "zooming out moves the snap to the bar");
    view.setSnap(SnapGrid::Half);
    ASSERT(!view.isSmartSnap() && view.getSnap() == SnapGrid::Half, "picking a snap fixes it");
    view.setPixelsPerBeat(300.0f);
    ASSERT(view.getSnap() == SnapGrid::Half, "a fixed snap holds through zooming");
    view.setSmartSnap(true);
    ASSERT(view.isSmartSnap() && view.getSnap() == SnapGrid::Sixteenth, "Smart again follows the zoom at once");
    PASS("Smart Snap is the default, follows zoom, and steps aside for a picked snap");
}

// FD-63 status line: what a key is in the chord at the playhead ("A4 = 3rd of F").
static void test_chord_tone_role() {
    PianoRollChord f;
    f.name = "F"; f.root = 5; f.toneMask = (1u << 5) | (1u << 9) | (1u << 0);
    ASSERT(chordToneRole(69, f) == "3rd", "A is the 3rd of F");
    ASSERT(chordToneRole(65, f) == "root" && chordToneRole(72, f) == "5th", "F is the root, C the 5th");
    ASSERT(chordToneRole(67, f).empty(), "G is not a tone of F");
    PianoRollChord none;
    ASSERT(chordToneRole(60, none).empty(), "no chord, no role");
    PASS("chord-tone roles read as the board's status line");
}

// FD-63 Muse Quiet: ideas wait behind the ruler's dot; Tab previews, Tab keeps (one commit), Shift+Tab next, Esc drops.
static void test_muse_quiet_keys() {
    PianoRollView view;
    view.setBounds({0.0f, 0.0f, 1200.0f, 600.0f});
    view.onResize(1200, 600);
    view.setNotes({{69, 0.0, 0.5, 0.9f, 0.0f, 0, false, false, 1.0f}});
    int commits = 0;
    view.setOnNotesChanged([&](const std::vector<MidiNote>&) { ++commits; });
    auto idea = [](const char* label, int pitch) {
        PianoRollIdea i;
        i.label = label;
        i.notes = {{pitch, 4.0, 1.0, 0.8f, 0.0f, 0, false, false, 1.0f}, {pitch + 2, 5.0, 1.0, 0.8f, 0.0f, 0, false, false, 1.0f}};
        return i;
    };
    auto key = [&](NUIKeyCode code, NUIModifiers mods = NUIModifiers::None) {
        NUIKeyEvent e;
        e.keyCode = code;
        e.modifiers = mods;
        e.pressed = true;
        return view.onKeyEvent(e);
    };
    ASSERT(view.getMuseMode() == MuseMode::Quiet, "Muse starts Quiet (FD-68: never Off by default)");
    view.setMuseIdeas(4.0, {idea("A", 70), idea("B", 62), idea("C", 65)});
    ASSERT(view.getMuseIdeas().size() == 3 && view.getPreviewedIdea() == -1, "ideas wait unshown");
    ASSERT(view.getNotes().size() == 1, "nothing lands in the pattern while an idea waits");
    ASSERT(key(NUIKeyCode::Tab) && view.getPreviewedIdea() == 0, "Tab shows the first idea");
    ASSERT(key(NUIKeyCode::Tab, NUIModifiers::Shift) && view.getPreviewedIdea() == 1, "Shift+Tab shows the next");
    key(NUIKeyCode::Tab, NUIModifiers::Shift);
    key(NUIKeyCode::Tab, NUIModifiers::Shift);
    ASSERT(view.getPreviewedIdea() == 0, "and wraps round");
    ASSERT(view.getNotes().size() == 1 && commits == 0, "previewing writes nothing");
    ASSERT(key(NUIKeyCode::Tab) && view.getNotes().size() == 3, "Tab again keeps it: its two notes join the pattern");
    ASSERT(commits == 1, "a kept idea is one commit, so one undo step");
    ASSERT(view.getMuseIdeas().empty(), "and the ideas are done");
    view.setMuseIdeas(8.0, {idea("D", 60)});
    key(NUIKeyCode::Tab);
    ASSERT(key(NUIKeyCode::Escape) && view.getMuseIdeas().empty() && view.getNotes().size() == 3, "Esc drops them, writing nothing");
    view.setMuseMode(MuseMode::Off);
    view.setMuseIdeas(8.0, {idea("E", 60)});
    ASSERT(view.getMuseIdeas().empty(), "Off: no ideas are shown");
    ASSERT(!key(NUIKeyCode::Tab) || view.getNotes().size() == 3, "and Tab does nothing to the pattern");

    // An idea far from what is on screen comes into view; one that is in view moves nothing.
    view.setMuseMode(MuseMode::Quiet);
    view.setMuseIdeas(4.0, {idea("Low", 28), idea("Same", 30), idea("High", 110)});
    view.previewIdea(0);
    const int lowTop = view.topPitchInView();
    ASSERT(lowTop >= 30 && lowTop < 72, "a bass idea is scrolled to");
    view.previewIdea(1);
    ASSERT(view.topPitchInView() == lowTop, "the next one is in view already: nothing moves");
    view.previewIdea(2);
    ASSERT(view.topPitchInView() >= 112, "and up again for a high one");
    view.clearMuseIdeas();

    // Four bars do not fit: the view starts at the idea and turns the page as its line reaches the edge.
    PianoRollIdea four = idea("Four bars", 60);
    four.lengthBeats = 400.0; // wider than any test window
    view.setMuseIdeas(4.0, {four});
    view.previewIdea(0);
    const double opened = view.firstBeatInView();
    ASSERT(opened <= 4.0 + 1e-3, "its start is in view");
    double beat = 4.0;
    for (; beat < 404.0 && view.firstBeatInView() <= opened; beat += 0.25) view.setIdeaPlayhead(beat);
    ASSERT(beat < 404.0 && view.firstBeatInView() < beat, "the line reached the edge and is in view on the next page");
    view.clearMuseIdeas();

    // The host hears of every idea shown, of the end of it, and of what was decided.
    std::vector<int> shown, decided;
    view.setOnIdeaPreviewed([&](int i) { shown.push_back(i); });
    view.setOnIdeasDecided([&](int i) { decided.push_back(i); });
    view.setMuseMode(MuseMode::Quiet);
    view.setMuseIdeas(4.0, {idea("F", 60), idea("G", 62)});
    key(NUIKeyCode::Tab);
    key(NUIKeyCode::Tab, NUIModifiers::Shift);
    key(NUIKeyCode::Tab);
    ASSERT((shown == std::vector<int>{0, 1, -1}) && (decided == std::vector<int>{1}), "shown, shown, over; the second was kept");
    view.setMuseIdeas(4.0, {idea("H", 60)});
    key(NUIKeyCode::Tab);
    key(NUIKeyCode::Escape);
    ASSERT(shown.back() == -1 && decided.back() == -1 && decided.size() == 2, "Esc: over, and none was kept");
    view.setMuseIdeas(4.0, {idea("I", 60)});
    view.previewIdea(0);
    view.clearMuseIdeas();
    ASSERT(shown.back() == -1 && decided.size() == 2, "typing over an idea ends it and decides nothing");
    PASS("Muse Quiet: Tab previews, Tab keeps as one step, Shift+Tab next, Esc drops, Off is off");
}

int main() {
    std::cout << "=== PianoRollInteraction Unit Tests ===\n\n";

    test_alt_drag_clone_is_drawn_while_dragging();
    test_lane_value_edits_in_place_and_keeps_chord_order();
    test_ratchet_lane_bands();
    test_smart_snap_follows_zoom();
    test_chord_tone_role();
    test_muse_quiet_keys();
    test_view_smart_snap_default_and_override();
    test_inspector_summarizes_and_edits_the_selection();

    test_alt_drag_copy_is_one_gesture_and_moves_only_the_clone();
    test_draw_press_places_and_drag_moves_the_new_note();
    test_a_new_note_takes_the_selected_notes_expressions();
    test_only_a_right_press_clears_the_zone();
    test_pointer_plain_drag_on_empty_space_selects_inside();

    test_deleted_notes_ignored();
    test_pencil_places_in_the_cell_under_the_pointer();
    test_bar_snap_double_click_does_not_duplicate();
    test_topmost_note_returned();
    test_no_note_found_outside();
    test_marquee_detects_note_inside();
    test_marquee_ignores_deleted();
    test_negative_box_dimensions();
    test_velocity_panel_normalization();
    test_shared_timeline_grid_density();
    test_connect_note_legato();
    test_quantize_to_grid();
    test_c_major_in_scale_detection();
    test_a_natural_minor_detection();
    test_chromatic_returns_original();
    test_next_pitch_in_scale();
    test_previous_pitch_in_scale();
    test_snap_pitch_to_scale_edge_cases();
    test_harmony_context_edit_notification();
    test_follow_target_keeps_playhead_visible();
    test_zoom_anchor_preserves_beat();
    test_ctrl_wheel_zoom_uses_grid_local_anchor();
    test_grid_subdivision_matches_snap();
    test_grid_tiers_follow_snap();
    test_snap_tiers_are_visible_not_just_present();
    test_scroll_domain_floor_and_growth();
    test_the_same_note_colour_is_no_redraw();
    test_minimap_drag_released_outside_the_editor_ends();
    test_scroll_bars_stay_out_of_the_way();
    test_a_note_drag_near_an_edge_never_jumps_the_view();
    test_a_note_held_at_the_edge_goes_on_with_the_view();
    test_an_edge_scroll_ends_with_its_drag();
    test_a_shorter_pattern_leaves_the_view_where_it_is();
    test_ruler_draws_and_clears_a_loop_zone();
    test_pressed_notes_press_their_keys();
    test_velocity_lane_lines_up_with_the_grid();
    test_playback_lights_the_keys_under_the_playhead();

    std::cout << "\n=== Results: " << testsPassed << " passed, " << testsFailed << " failed ===\n";
    return testsFailed > 0 ? 1 : 0;
}

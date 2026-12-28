// © 2026 Aestra Studios — All Rights Reserved.

#include "NUIPianoRollWidgets.h"
#include "Platform/NUIPlatformBridge.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <vector>

using namespace AestraUI;

namespace {

int g_failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << '\n';
        ++g_failures;
    }
}

NUIMouseEvent mouseDown(float x, float y, NUIMouseButton button, NUIModifiers modifiers = NUIModifiers::None) {
    NUIMouseEvent event;
    event.type = NUIMouseEventType::Down;
    event.position = {x, y};
    event.button = button;
    event.modifiers = modifiers;
    event.pressed = true;
    return event;
}

NUIMouseEvent mouseDrag(float x, float y, NUIMouseButton button, NUIModifiers modifiers = NUIModifiers::None) {
    NUIMouseEvent event;
    event.type = NUIMouseEventType::Drag;
    event.position = {x, y};
    event.button = button;
    event.modifiers = modifiers;
    return event;
}

NUIMouseEvent mouseUp(float x, float y, NUIMouseButton button, NUIModifiers modifiers = NUIModifiers::None) {
    NUIMouseEvent event;
    event.type = NUIMouseEventType::Up;
    event.position = {x, y};
    event.button = button;
    event.modifiers = modifiers;
    event.released = true;
    return event;
}

NUIKeyEvent keyPress(NUIKeyCode keyCode, NUIModifiers modifiers = NUIModifiers::None) {
    NUIKeyEvent event;
    event.keyCode = keyCode;
    event.modifiers = modifiers;
    event.pressed = true;
    return event;
}

float pitchRowCenter(int pitch) {
    return static_cast<float>(127 - pitch) * 24.0f + 12.0f;
}

bool hasNote(const std::vector<MidiNote>& notes, int pitch, double beat) {
    return std::any_of(notes.begin(), notes.end(), [pitch, beat](const MidiNote& note) {
        return note.pitch == pitch && std::abs(note.startBeat - beat) < 0.001;
    });
}

void testChordBrushPaintsCompleteTriadsAsOneEdit() {
    PianoRollNoteLayer layer;
    layer.setBounds({0.0f, 0.0f, 800.0f, 3072.0f});
    layer.setTool(GlobalTool::Pencil);
    layer.setSnap(SnapGrid::Beat);
    layer.setRootKey(0);
    layer.setScaleType(ScaleType::Major);
    layer.setChordMode(true);

    int commits = 0;
    std::vector<MidiNote> committed;
    layer.setOnNotesChanged([&commits, &committed](const std::vector<MidiNote>& n) {
        ++commits;
        committed = n;
    });
    const float y = pitchRowCenter(60);
    check(layer.onMouseEvent(mouseDown(10.0f, y, NUIMouseButton::Left, NUIModifiers::Shift)),
          "chord brush press should be handled");
    check(layer.onMouseEvent(mouseDrag(90.0f, y, NUIMouseButton::Left, NUIModifiers::Shift)),
          "chord brush drag should be handled");
    check(layer.onMouseEvent(mouseUp(90.0f, y, NUIMouseButton::Left, NUIModifiers::Shift)),
          "chord brush release should be handled");

    const auto& notes = layer.getNotes();
    check(notes.size() == 6, "two crossed cells should contain two complete triads");
    for (double beat : {0.0, 1.0}) {
        check(hasNote(notes, 60, beat), "each brushed chord should contain its root");
        check(hasNote(notes, 64, beat), "each brushed chord should contain its third");
        check(hasNote(notes, 67, beat), "each brushed chord should contain its fifth");
    }
    // The layer keeps no undo history: the owner records each commit as one
    // CommandHistory entry, so one commit carrying the whole gesture is what
    // makes it one undo step (panel-level proof: ContractPianoRollPanelTest).
    check(commits == 1, "a chord brush gesture should commit once on release");
    check(committed.size() == 6, "the single commit should carry the complete chord brush gesture");
}

void testRightDragEraseCommitsOnce() {
    PianoRollNoteLayer layer;
    layer.setBounds({0.0f, 0.0f, 800.0f, 3072.0f});
    layer.setSnap(SnapGrid::Beat);
    std::vector<MidiNote> notes;
    for (double beat : {0.0, 1.0, 2.0}) {
        MidiNote note;
        note.pitch = 60;
        note.startBeat = beat;
        note.durationBeats = 1.0;
        notes.push_back(note);
    }
    layer.setNotes(notes);

    int commits = 0;
    std::vector<MidiNote> committed = notes;
    layer.setOnNotesChanged([&commits, &committed](const std::vector<MidiNote>& n) {
        ++commits;
        committed = n;
    });
    const float y = pitchRowCenter(60);
    check(layer.onMouseEvent(mouseDown(10.0f, y, NUIMouseButton::Right)), "erase stroke press should be handled");
    check(layer.onMouseEvent(mouseDrag(90.0f, y, NUIMouseButton::Right)),
          "erase stroke should consume the second note");
    check(layer.onMouseEvent(mouseDrag(170.0f, y, NUIMouseButton::Right)),
          "erase stroke should consume the third note");
    check(layer.onMouseEvent(mouseUp(170.0f, y, NUIMouseButton::Right)), "erase stroke release should be handled");

    check(layer.getNotes().empty(), "right-drag should erase every crossed note");
    check(commits == 1, "an erase stroke should commit once on release");
    check(committed.empty(), "the single commit should carry the complete erase stroke");
}

void testSelectionHandleStretchesPhraseTimingAsOneEdit() {
    PianoRollNoteLayer layer;
    layer.setBounds({0.0f, 0.0f, 800.0f, 3072.0f});
    layer.setSnap(SnapGrid::Beat);

    MidiNote root;
    root.pitch = 60;
    root.startBeat = 0.0;
    root.durationBeats = 1.0;
    root.selected = true;
    MidiNote upper = root;
    upper.pitch = 64;
    upper.startBeat = 2.0;
    upper.durationBeats = 2.0;
    layer.setNotes({root, upper});

    int commits = 0;
    std::vector<MidiNote> committed;
    layer.setOnNotesChanged([&commits, &committed](const std::vector<MidiNote>& n) {
        ++commits;
        committed = n;
    });

    // The two selected notes span beats 0..4. Their shared handle sits at beat
    // 4, vertically centred on the selection frame; drag it to beat 8.
    constexpr float HANDLE_Y = 1572.0f;
    check(layer.onMouseEvent(mouseDown(320.0f, HANDLE_Y, NUIMouseButton::Left)),
          "unchanged selection stretch press should be handled");
    check(layer.onMouseEvent(mouseUp(320.0f, HANDLE_Y, NUIMouseButton::Left)),
          "unchanged selection stretch release should be handled");
    check(commits == 0, "an unchanged selection stretch should not commit");

    check(layer.onMouseEvent(mouseDown(320.0f, HANDLE_Y, NUIMouseButton::Left)),
          "selection stretch handle press should be handled");
    check(layer.onMouseEvent(mouseDrag(640.0f, HANDLE_Y, NUIMouseButton::Left)),
          "selection stretch drag should be handled");
    check(layer.onMouseEvent(mouseUp(640.0f, HANDLE_Y, NUIMouseButton::Left)),
          "selection stretch release should be handled");

    const auto& stretched = layer.getNotes();
    check(stretched.size() == 2, "selection stretch must preserve note count");
    check(std::abs(stretched[0].startBeat - 0.0) < 0.001 && std::abs(stretched[0].durationBeats - 2.0) < 0.001,
          "selection stretch should keep the anchor and scale its length");
    check(std::abs(stretched[1].startBeat - 4.0) < 0.001 && std::abs(stretched[1].durationBeats - 4.0) < 0.001,
          "selection stretch should scale later starts and lengths proportionally");
    check(commits == 1, "selection stretch should commit once on release");
    check(committed.size() == 2 && std::abs(committed[0].durationBeats - 2.0) < 0.001 &&
              std::abs(committed[1].startBeat - 4.0) < 0.001 && std::abs(committed[1].durationBeats - 4.0) < 0.001,
          "the single commit should carry the complete phrase timing");
}

void testSubdivideSelectionUsesSnapAndPreservesNoteData() {
    PianoRollNoteLayer layer;
    layer.setSnap(SnapGrid::Quarter);

    MidiNote selected;
    selected.pitch = 60;
    selected.startBeat = 0.125;
    selected.durationBeats = 0.75;
    selected.velocity = 0.61f;
    selected.pan = -0.3f;
    selected.unitId = 42;
    selected.selected = true;

    MidiNote untouched = selected;
    untouched.pitch = 64;
    untouched.startBeat = 2.0;
    untouched.durationBeats = 1.0;
    untouched.selected = false;
    layer.setNotes({selected, untouched});

    int commits = 0;
    std::vector<MidiNote> committed;
    layer.setOnNotesChanged([&commits, &committed](const std::vector<MidiNote>& n) {
        ++commits;
        committed = n;
    });
    check(layer.onKeyEvent(keyPress(NUIKeyCode::G, NUIModifiers::Ctrl | NUIModifiers::Shift)),
          "Ctrl+Shift+G should route to subdivision");

    const auto& notes = layer.getNotes();
    check(notes.size() == 4, "subdivision should replace one three-cell note without touching other notes");
    for (double beat : {0.125, 0.375, 0.625}) {
        const auto fragment = std::find_if(notes.begin(), notes.end(), [beat](const MidiNote& note) {
            return note.pitch == 60 && std::abs(note.startBeat - beat) < 0.001;
        });
        check(fragment != notes.end(), "subdivision should preserve each sequential segment start");
        if (fragment != notes.end()) {
            check(std::abs(fragment->durationBeats - 0.25) < 0.001, "subdivision should use the current snap duration");
            check(fragment->selected && std::abs(fragment->velocity - 0.61f) < 0.001f &&
                      std::abs(fragment->pan + 0.3f) < 0.001f && fragment->unitId == 42,
                  "subdivision should preserve selected-note expression and routing");
        }
    }
    check(std::any_of(notes.begin(), notes.end(),
                      [](const MidiNote& note) {
                          return note.pitch == 64 && !note.selected && std::abs(note.startBeat - 2.0) < 0.001 &&
                                 std::abs(note.durationBeats - 1.0) < 0.001;
                      }),
          "subdivision should leave unselected notes unchanged");
    check(commits == 1, "subdivision should commit once");
    check(committed.size() == 4, "the single commit should carry the complete subdivision");
}

void testSubdividePreservesPartialTailAndHonorsNoSnap() {
    PianoRollNoteLayer layer;
    layer.setSnap(SnapGrid::Quarter);

    MidiNote note;
    note.pitch = 72;
    note.startBeat = 1.0;
    note.durationBeats = 0.6;
    note.selected = true;
    layer.setNotes({note});
    layer.subdivideSelectedNotes();

    const auto& subdivided = layer.getNotes();
    check(subdivided.size() == 3, "a partial final grid cell should become its own note");
    check(std::abs(subdivided[0].durationBeats - 0.25) < 0.001 &&
              std::abs(subdivided[1].durationBeats - 0.25) < 0.001 &&
              std::abs(subdivided[2].durationBeats - 0.1) < 0.001,
          "subdivision should retain the exact final remainder");
    check(std::abs(subdivided.back().startBeat + subdivided.back().durationBeats - 1.6) < 0.001,
          "subdivision should preserve the selected note's original end");

    layer.setNotes({note});
    layer.setSnap(SnapGrid::None);
    int commits = 0;
    layer.setOnNotesChanged([&commits](const std::vector<MidiNote>&) { ++commits; });
    layer.subdivideSelectedNotes();
    check(layer.getNotes().size() == 1 && std::abs(layer.getNotes()[0].durationBeats - 0.6) < 0.001,
          "subdivision should not invent a grid when snapping is disabled");
    check(commits == 0, "a no-snap subdivision should not create an edit");
}

NUIMouseEvent altWheel(float x, float y, float delta) {
    NUIMouseEvent event;
    event.type = NUIMouseEventType::Scroll;
    event.position = {x, y};
    event.wheelDelta = delta;
    event.modifiers = NUIModifiers::Alt;
    return event;
}

// An Alt+wheel velocity scrub is one edit: every notch commits (so the model
// stays live), and every notch after the first is flagged as a continuation the
// owner folds into the entry the first notch recorded. Any other commit ends it.
void testAltWheelVelocityScrubIsOneContinuingEdit() {
    PianoRollNoteLayer layer;
    layer.setBounds({0.0f, 0.0f, 800.0f, 3072.0f});
    MidiNote note;
    note.pitch = 60;
    note.startBeat = 0.0;
    note.durationBeats = 1.0;
    note.velocity = 0.5f;
    layer.setNotes({note});

    std::vector<bool> continuing;
    layer.setOnNotesChanged(
        [&layer, &continuing](const std::vector<MidiNote>&) { continuing.push_back(layer.isContinuingEdit()); });
    const float y = pitchRowCenter(60);
    for (int i = 0; i < 3; ++i) {
        check(layer.onMouseEvent(altWheel(40.0f, y, 1.0f)), "Alt+wheel over a note should be handled");
    }
    check(continuing.size() == 3, "every scrub notch should commit");
    check(continuing.size() == 3 && !continuing[0] && continuing[1] && continuing[2],
          "the first notch starts the edit and later notches continue it");
    check(!layer.isContinuingEdit(), "the continuation flag must not outlive the commit");

    // Any other commit ends the scrub: the next notch starts a new edit.
    check(layer.onKeyEvent(keyPress(NUIKeyCode::A, NUIModifiers::Ctrl)), "select all should be handled");
    check(layer.onKeyEvent(keyPress(NUIKeyCode::Right)), "nudge should be handled");
    check(layer.onMouseEvent(altWheel(120.0f, y, 1.0f)), "Alt+wheel over the moved note should be handled");
    check(continuing.size() == 5 && !continuing[3] && !continuing[4],
          "a scrub after another edit must start a new history entry");

    // A reload (undo/redo or a pattern switch) also ends it.
    layer.setNotes(layer.getNotes());
    check(layer.onMouseEvent(altWheel(120.0f, y, 1.0f)), "Alt+wheel after a reload should be handled");
    check(continuing.size() == 6 && !continuing[5], "a scrub after a reload must start a new history entry");
}

// A structural key pressed while a drag is in flight must wait for the release: paste,
// duplicate, glue/subdivide and delete change notes_.size(), and the move loops index the
// drag-start snapshot by live index. The keys are swallowed (consumed, no edit) mid-gesture
// and work normally after it — without ever reading past the snapshot.
void testStructuralKeysWaitForTheDragToRelease() {
    PianoRollNoteLayer layer;
    layer.setBounds({0.0f, 0.0f, 1600.0f, 3072.0f});
    layer.setTool(GlobalTool::Pencil);
    layer.setSnap(SnapGrid::Beat);

    MidiNote existing;
    existing.pitch = 60;
    existing.startBeat = 0.0;
    existing.durationBeats = 1.0;
    existing.selected = true;
    layer.setNotes({existing});

    int commits = 0;
    layer.setOnNotesChanged([&commits](const std::vector<MidiNote>&) { ++commits; });

    // Fill the clipboard so a paste would have something to insert.
    check(layer.onKeyEvent(keyPress(NUIKeyCode::C, NUIModifiers::Ctrl)), "copy should be handled");

    // FL placement drag: press empty grid (the note is placed, state Moving), then hammer
    // the structural keys before releasing.
    check(layer.onMouseEvent(mouseDown(320.0f, pitchRowCenter(62), NUIMouseButton::Left)),
          "placement press should be handled");
    check(layer.onMouseEvent(mouseDrag(400.0f, pitchRowCenter(62), NUIMouseButton::Left)),
          "placement drag should be handled");
    const size_t duringDrag = layer.getNotes().size();
    check(layer.onKeyEvent(keyPress(NUIKeyCode::V, NUIModifiers::Ctrl)), "paste mid-drag is consumed");
    check(layer.onKeyEvent(keyPress(NUIKeyCode::Delete)), "delete mid-drag is consumed");
    check(layer.onKeyEvent(keyPress(NUIKeyCode::D, NUIModifiers::Ctrl)), "duplicate mid-drag is consumed");
    check(layer.getNotes().size() == duringDrag, "no structural edit lands while the gesture is in flight");
    check(commits == 0, "nothing commits mid-gesture");

    check(layer.onMouseEvent(mouseUp(480.0f, pitchRowCenter(62), NUIMouseButton::Left)), "release should be handled");
    check(commits == 1, "the uninterrupted gesture still commits exactly once");
    check(layer.getNotes().size() == duringDrag, "release adds nothing beyond the placed note");

    // After the release the same keys work again.
    check(layer.onKeyEvent(keyPress(NUIKeyCode::V, NUIModifiers::Ctrl)), "paste after release is handled");
    check(layer.getNotes().size() == duringDrag + 1, "paste lands once the gesture has ended");
}

// duplicateLikeFl is also reached from PianoRollView's Ctrl+D branch, ahead of the layer's
// key guard. It must refuse while a drag is in flight itself (appending copies would sort
// notes_ under the drag snapshot), and work again after the release.
void testDuplicateLikeFlWaitsForTheDragToRelease() {
    PianoRollNoteLayer layer;
    layer.setBounds({0.0f, 0.0f, 1600.0f, 3072.0f});
    layer.setTool(GlobalTool::Pointer);
    layer.setSnap(SnapGrid::Beat);

    MidiNote note;
    note.pitch = 60;
    note.startBeat = 0.0;
    note.durationBeats = 1.0;
    note.selected = true;
    layer.setNotes({note});

    int commits = 0;
    layer.setOnNotesChanged([&commits](const std::vector<MidiNote>&) { ++commits; });

    // Grab the note (Moving), then ask for a duplicate the way the view's Ctrl+D does.
    check(layer.onMouseEvent(mouseDown(40.0f, pitchRowCenter(60), NUIMouseButton::Left)),
          "grab press should be handled");
    check(layer.onMouseEvent(mouseDrag(120.0f, pitchRowCenter(60), NUIMouseButton::Left)),
          "grab drag should be handled");
    const auto refused = layer.duplicateLikeFl(std::make_pair(0.0, 4.0));
    check(!refused.has_value(), "duplicateLikeFl during a drag returns no new range");
    check(layer.getNotes().size() == 1 && commits == 0, "nothing is duplicated or committed mid-drag");

    check(layer.onMouseEvent(mouseUp(120.0f, pitchRowCenter(60), NUIMouseButton::Left)), "release should be handled");
    check(commits == 1, "the drag itself commits once on release");

    const auto made = layer.duplicateLikeFl(std::make_pair(0.0, 4.0));
    check(made.has_value() && layer.getNotes().size() == 2, "duplicate works again after the release");
}

} // namespace

// The pencil belongs to the grid: moving the pointer out of it (to the keys, the ruler, the toolbar) hands the
// arrow back instead of leaving the pencil stuck over the rest of the window.
void testLeavingTheGridHandsTheCursorBack() {
    NUIPlatformBridge bridge;
    PianoRollNoteLayer layer;
    layer.setBounds({100.0f, 100.0f, 800.0f, 600.0f});
    layer.setPlatformBridge(&bridge);
    layer.setTool(GlobalTool::Pencil);

    NUIMouseEvent move;
    move.type = NUIMouseEventType::Move;
    move.position = {400.0f, 300.0f};
    layer.onMouseEvent(move);
    check(bridge.getCursorStyle() == NUICursorStyle::Pencil, "over the grid with Draw the cursor is the pencil");

    move.position = {40.0f, 300.0f}; // out to the left, over the key lane
    layer.onMouseEvent(move);
    check(bridge.getCursorStyle() == NUICursorStyle::Arrow, "left of the grid the pencil is handed back as the arrow");
}

// A menu or dropdown opened over the grid owns the pointer: the grid hears no more moves while the pointer is over
// it, so a pencil set a moment earlier would stay on top of the menu. While any popup is open the grid shows the arrow,
// and gives the pencil back when the last popup closes.
void testPopupOverTheGridHandsThePencilBack() {
    NUIPlatformBridge bridge;
    PianoRollNoteLayer layer;
    layer.setBounds({100.0f, 100.0f, 800.0f, 600.0f});
    layer.setPlatformBridge(&bridge);
    layer.setTool(GlobalTool::Pencil);

    NUIMouseEvent move;
    move.type = NUIMouseEventType::Move;
    move.position = {400.0f, 300.0f};
    layer.onMouseEvent(move);
    check(bridge.getCursorStyle() == NUICursorStyle::Pencil, "popup: over the grid with Draw the cursor is the pencil");

    int popupToken = 0; // any address stands in for an open menu
    NUIComponent::setPopupOpen(&popupToken, true);
    layer.onUpdate(0.016); // the frame after the menu opens on top of the pointer
    check(bridge.getCursorStyle() == NUICursorStyle::Arrow, "popup: a menu opening over the pencil hands the arrow back");

    move.position = {420.0f, 310.0f}; // a move the grid still hears, beside the menu
    layer.onMouseEvent(move);
    check(bridge.getCursorStyle() == NUICursorStyle::Arrow, "popup: the pencil does not come back while a popup is open");

    NUIComponent::setPopupOpen(&popupToken, false);
    move.position = {440.0f, 320.0f};
    layer.onMouseEvent(move);
    check(bridge.getCursorStyle() == NUICursorStyle::Pencil, "popup: the pencil returns once the popup has closed");
}

// Alt+click a ghost note opens the pattern and sound it is in (owner, 27 Dec 2026).
void testAltClickOpensAGhostNote() {
    PianoRollNoteLayer layer;
    layer.setBounds({0.0f, 0.0f, 800.0f, 3072.0f});
    layer.setTool(GlobalTool::Pencil);
    layer.setSnap(SnapGrid::Beat);
    const auto ghost = [](uint64_t pattern, uint64_t unit, int pitch, double beat, bool other) {
        PianoRollNoteLayer::GhostPattern g;
        MidiNote n;
        n.pitch = pitch;
        n.startBeat = beat;
        n.durationBeats = 1.0;
        n.unitId = unit;
        g.notes.push_back(n);
        g.patternId = pattern;
        g.otherPattern = other;
        return g;
    };
    layer.setGhostPatterns({ghost(7, 3, 60, 2.0, false), ghost(9, 4, 64, 2.0, true)});
    const float ppb = 80.0f;
    layer.setPixelsPerBeat(ppb);
    std::vector<std::pair<uint64_t, uint64_t>> opened;
    layer.setOnGhostNoteOpened([&](uint64_t p, uint64_t u) { opened.push_back({p, u}); });
    const auto click = [&](int pitch, double beat, NUIModifiers mods) {
        const float x = static_cast<float>(beat * ppb), y = pitchRowCenter(pitch);
        layer.onMouseEvent(mouseDown(x, y, NUIMouseButton::Left, mods));
        layer.onMouseEvent(mouseUp(x, y, NUIMouseButton::Left, mods));
    };

    click(60, 2.5, NUIModifiers::Alt);
    check(opened.size() == 1 && opened[0] == std::make_pair<uint64_t, uint64_t>(7, 3), "Alt+click opens the ghost note's pattern and sound");
    check(layer.getNotes().empty(), "and writes no note");
    click(64, 2.5, NUIModifiers::Alt);
    check(opened.size() == 1, "a pattern that is not shown cannot be opened by accident");
    layer.setNotes({}); // that click wrote a note, as Alt+click on an empty cell always did
    layer.setShowOtherPatterns(true);
    click(64, 2.5, NUIModifiers::Alt);
    check(opened.size() == 2 && opened[1].first == 9 && opened[1].second == 4, "with other patterns shown, theirs open too");

    const auto before = layer.getNotes().size();
    click(60, 2.5, NUIModifiers::None);
    check(opened.size() == 2 && layer.getNotes().size() == before + 1, "a plain click still writes a note over a ghost");
    click(60, 2.5, NUIModifiers::Alt);
    check(opened.size() == 2, "your own note on top keeps Alt for cloning");
}

// Alt over a ghost note shows the pointing hand: a click there goes to it (owner, 27 Dec 2026).
void testAltShowsTheHandOverAGhostNote() {
    NUIPlatformBridge bridge;
    PianoRollNoteLayer layer;
    layer.setBounds({0.0f, 0.0f, 800.0f, 3072.0f});
    layer.setPlatformBridge(&bridge);
    layer.setTool(GlobalTool::Pencil);
    layer.setPixelsPerBeat(80.0f);
    layer.setOnGhostNoteOpened([](uint64_t, uint64_t) {});
    PianoRollNoteLayer::GhostPattern ghost;
    MidiNote n;
    n.pitch = 60;
    n.startBeat = 2.0;
    n.durationBeats = 1.0;
    ghost.notes.push_back(n);
    ghost.patternId = 7;
    ghost.otherPattern = true;
    layer.setGhostPatterns({ghost});
    layer.setShowOtherPatterns(true);
    const auto hover = [&](double beat, NUIModifiers mods) {
        NUIMouseEvent move;
        move.type = NUIMouseEventType::Move;
        move.position = {static_cast<float>(beat * 80.0), pitchRowCenter(60)};
        move.modifiers = mods;
        layer.onMouseEvent(move);
        return bridge.getCursorStyle();
    };
    check(hover(2.5, NUIModifiers::None) == NUICursorStyle::Pencil, "over a ghost note without Alt it is still the pencil");
    layer.resolveHover(true);
    check(bridge.getCursorStyle() == NUICursorStyle::Hand, "pressing Alt there shows the hand, the mouse at rest");
    layer.resolveHover(false);
    check(bridge.getCursorStyle() == NUICursorStyle::Pencil, "and letting go gives the pencil back");
    check(hover(2.5, NUIModifiers::Alt) == NUICursorStyle::Hand, "moving onto it with Alt held shows the hand");
    check(hover(5.0, NUIModifiers::Alt) == NUICursorStyle::Pencil, "beside it, Alt changes nothing");
    hover(2.5, NUIModifiers::Alt);
    layer.setGhostPatterns({});
    layer.resolveHover(true);
    check(bridge.getCursorStyle() == NUICursorStyle::Pencil, "once the ghost is gone the hand is too, Alt still held");
    layer.setGhostPatterns({ghost});
    layer.setShowOtherPatterns(false);
    check(hover(2.5, NUIModifiers::Alt) == NUICursorStyle::Pencil, "a pattern that is not shown offers nothing");
    layer.setShowOtherPatterns(true);
    layer.setNotes({n});
    check(hover(2.5, NUIModifiers::Alt) == NUICursorStyle::Grab, "your own note on top keeps its hand: Alt clones it");
}

// The arrow keys stop a phrase at the edge as it is; its notes used to pile up on beat 0 (owner, 27 Dec 2026).
void testArrowKeysKeepThePhrase() {
    PianoRollNoteLayer layer;
    layer.setBounds({0.0f, 0.0f, 800.0f, 3072.0f});
    layer.setSnap(SnapGrid::Beat);
    int commits = 0;
    layer.setOnNotesChanged([&](const std::vector<MidiNote>&) { ++commits; });
    const auto note = [](int pitch, double beat) {
        MidiNote n;
        n.pitch = pitch;
        n.startBeat = beat;
        n.durationBeats = 0.5;
        n.selected = true;
        return n;
    };
    layer.setNotes({note(60, 0.5), note(64, 1.0), note(67, 1.75)});
    layer.setFocused(true);
    for (int i = 0; i < 4; ++i) layer.onKeyEvent(keyPress(NUIKeyCode::Left));
    const auto& moved = layer.getNotes();
    check(hasNote(moved, 60, 0.0) && hasNote(moved, 64, 0.5) && hasNote(moved, 67, 1.25), "Left stops the phrase at the start with its timing kept");
    check(commits == 1, "and pressing on at the start is no edit");
    layer.onKeyEvent(keyPress(NUIKeyCode::Right));
    check(hasNote(layer.getNotes(), 60, 1.0) && hasNote(layer.getNotes(), 67, 2.25), "Right still moves it on");

    layer.setNotes({note(118, 0.0), note(122, 0.0), note(125, 0.0)});
    for (int i = 0; i < 6; ++i) layer.onKeyEvent(keyPress(NUIKeyCode::Up));
    layer.onKeyEvent(keyPress(NUIKeyCode::Up, NUIModifiers::Shift));
    check(hasNote(layer.getNotes(), 120, 0.0) && hasNote(layer.getNotes(), 124, 0.0) && hasNote(layer.getNotes(), 127, 0.0), "Up stops a chord at the top as the same chord");
    layer.setNotes({note(5, 0.0), note(9, 0.0)});
    layer.onKeyEvent(keyPress(NUIKeyCode::Down, NUIModifiers::Shift));
    check(hasNote(layer.getNotes(), 5, 0.0) && hasNote(layer.getNotes(), 9, 0.0), "an octave down with no room leaves the chord alone");
    layer.onKeyEvent(keyPress(NUIKeyCode::Down));
    check(hasNote(layer.getNotes(), 4, 0.0) && hasNote(layer.getNotes(), 8, 0.0), "a semitone down still moves it");

    // In a key, the top or bottom note may have no step left inside it: the chord waits there too.
    layer.setSnapToScale(true);
    layer.setScaleType(ScaleType::Major);
    layer.setRootKey(9); // A major: 126 is its highest note
    layer.setNotes({note(122, 0.0), note(126, 0.0)});
    layer.onKeyEvent(keyPress(NUIKeyCode::Up));
    check(hasNote(layer.getNotes(), 122, 0.0) && hasNote(layer.getNotes(), 126, 0.0), "Up in a key stops the chord at the key's top note");
    layer.onKeyEvent(keyPress(NUIKeyCode::Down));
    check(hasNote(layer.getNotes(), 121, 0.0) && hasNote(layer.getNotes(), 124, 0.0), "and Down still steps it through the key");
    layer.setRootKey(2); // D major: 1 is its lowest note
    layer.setNotes({note(1, 0.0), note(4, 0.0)});
    layer.onKeyEvent(keyPress(NUIKeyCode::Down));
    check(hasNote(layer.getNotes(), 1, 0.0) && hasNote(layer.getNotes(), 4, 0.0), "Down in a key stops the chord at the key's bottom note");
}

int main() {
    testAltClickOpensAGhostNote();
    testAltShowsTheHandOverAGhostNote();
    testArrowKeysKeepThePhrase();
    testLeavingTheGridHandsTheCursorBack();
    testPopupOverTheGridHandsThePencilBack();
    testChordBrushPaintsCompleteTriadsAsOneEdit();
    testRightDragEraseCommitsOnce();
    testSelectionHandleStretchesPhraseTimingAsOneEdit();
    testSubdivideSelectionUsesSnapAndPreservesNoteData();
    testSubdividePreservesPartialTailAndHonorsNoSnap();
    testAltWheelVelocityScrubIsOneContinuingEdit();
    testStructuralKeysWaitForTheDragToRelease();
    testDuplicateLikeFlWaitsForTheDragToRelease();

    if (g_failures == 0) {
        std::cout << "Piano Roll stroke interaction tests passed\n";
    }
    return g_failures == 0 ? 0 : 1;
}

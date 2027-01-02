// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.

#include "Commands/AddUnitCommand.h"
#include "Commands/SetPatternLengthCommand.h"
#include "Models/PatternSource.h"
#include "Models/TrackManager.h"
#include "Music/ScaleContext.h"
#include "PianoRollPanel.h"
#include "../../Source/Core/SelectionModel.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>

using namespace Aestra::Audio;

namespace {

int failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

void testHarmonyContextRoundtripThroughPanel() {
    auto trackManager = std::make_shared<TrackManager>();
    auto& patternManager = trackManager->getPatternManager();
    const PatternID patternId = patternManager.createMidiPattern("Harmony Roundtrip", 4.0, MidiPayload{});

    PianoRollPanel editor(trackManager);
    editor.loadPattern(patternId);
    editor.applyHarmonyContextEdit(9, AestraUI::ScaleType::Minor, true);

    const PatternSource* stored = patternManager.getPattern(patternId);
    expect(stored != nullptr, "edited pattern should remain available");
    expect(stored && stored->scaleOverride.has_value(), "panel edit should persist a scale override");
    if (stored && stored->scaleOverride) {
        expect(stored->scaleOverride->rootKey == 9, "stored root should match the view edit");
        expect(stored->scaleOverride->scaleKind == ScaleKind::Minor, "stored scale should match the view edit");
        expect(stored->scaleOverride->snapToScale, "stored snap state should match the view edit");
    }

    PianoRollPanel reloadedEditor(trackManager);
    reloadedEditor.loadPattern(patternId);
    const ScaleContext restored = reloadedEditor.getHarmonyContext();
    expect(restored.rootKey == 9, "loadPattern should restore the edited root");
    expect(restored.scaleKind == ScaleKind::Minor, "loadPattern should restore the edited scale");
    expect(restored.snapToScale, "loadPattern should restore the edited snap state");
}

void testSelectionSurvivesCommittedEditRoundTrip() {
    auto trackManager = std::make_shared<TrackManager>();
    auto& patternManager = trackManager->getPatternManager();

    MidiPayload payload;
    Aestra::Audio::MidiNote n1;
    n1.pitch = 60; n1.startBeat = 0.0; n1.durationBeats = 1.0; n1.velocity = 0.8f;
    Aestra::Audio::MidiNote n2;
    n2.pitch = 64; n2.startBeat = 2.0; n2.durationBeats = 1.0; n2.velocity = 0.8f;
    Aestra::Audio::MidiNote n3;
    n3.pitch = 67; n3.startBeat = 4.0; n3.durationBeats = 1.0; n3.velocity = 0.8f;
    payload.notes = {n1, n2, n3};
    const PatternID patternId = patternManager.createMidiPattern("Selection Roundtrip", 8.0, payload);

    PianoRollPanel editor(trackManager);
    editor.loadPattern(patternId);
    editor.setSnap(AestraUI::SnapGrid::Beat); // fixed, so a nudge is one beat (Smart Snap would follow the zoom)

    // Ctrl+A selects every note.
    AestraUI::NUIKeyEvent ctrlA;
    ctrlA.keyCode = AestraUI::NUIKeyCode::A;
    ctrlA.modifiers = AestraUI::NUIModifiers::Ctrl;
    ctrlA.pressed = true;
    editor.handleKeyEvent(ctrlA);

    const auto& selected = editor.getNotes();
    expect(selected.size() == 3, "Ctrl+A should select all three notes");
    expect(selected.size() == 3 && selected[0].selected && selected[1].selected && selected[2].selected,
           "all notes should be selected after Ctrl+A");

    // Nudge right: a committed edit that runs savePattern -> CommandHistory ->
    // OnStateChanged. The selection must survive that round trip.
    AestraUI::NUIKeyEvent right;
    right.keyCode = AestraUI::NUIKeyCode::Right;
    right.pressed = true;
    editor.handleKeyEvent(right);

    const auto& afterMove = editor.getNotes();
    expect(afterMove.size() == 3, "committed move should not change note count");
    expect(afterMove.size() == 3 && afterMove[0].selected && afterMove[1].selected && afterMove[2].selected,
           "selection must survive the save/reload round trip after a committed edit");

    // The edit itself must still persist (default snap = Beat, +1.0 beat).
    const PatternSource* stored = patternManager.getPattern(patternId);
    expect(stored != nullptr && stored->isMidi(), "edited pattern should remain available");
    if (stored && stored->isMidi()) {
        const auto& storedNotes = std::get<MidiPayload>(stored->payload).notes;
        expect(storedNotes.size() == 3, "saved pattern should keep all notes");
        expect(storedNotes.size() == 3 && std::abs(storedNotes[0].startBeat - 1.0) < 0.001,
               "nudge should persist +1 beat to the pattern manager");
    }

    // A second committed edit must not wipe the selection either.
    editor.handleKeyEvent(right);
    const auto& afterSecond = editor.getNotes();
    expect(afterSecond.size() == 3 && afterSecond[0].selected && afterSecond[1].selected && afterSecond[2].selected,
           "selection must survive repeated committed edits");
}

const auto nudgeAll = [](PianoRollPanel& editor) {
    AestraUI::NUIKeyEvent ctrlA;
    ctrlA.keyCode = AestraUI::NUIKeyCode::A;
    ctrlA.modifiers = AestraUI::NUIModifiers::Ctrl;
    ctrlA.pressed = true;
    editor.handleKeyEvent(ctrlA);
    AestraUI::NUIKeyEvent right;
    right.keyCode = AestraUI::NUIKeyCode::Right;
    right.pressed = true;
    editor.handleKeyEvent(right);
};
const auto deleteAll = [](PianoRollPanel& editor) {
    AestraUI::NUIKeyEvent ctrlA;
    ctrlA.keyCode = AestraUI::NUIKeyCode::A;
    ctrlA.modifiers = AestraUI::NUIModifiers::Ctrl;
    ctrlA.pressed = true;
    editor.handleKeyEvent(ctrlA);
    AestraUI::NUIKeyEvent del;
    del.keyCode = AestraUI::NUIKeyCode::Delete;
    del.pressed = true;
    editor.handleKeyEvent(del);
};
const auto oneNotePattern = [](PatternManager& pm, const char* name, double noteStart, double lengthBeats) {
    MidiPayload payload;
    Aestra::Audio::MidiNote n;
    n.pitch = 60; n.startBeat = noteStart; n.durationBeats = 1.0; n.velocity = 0.8f;
    payload.notes = {n};
    return pm.createMidiPattern(name, lengthBeats, payload);
};

// A note edit sizes the pattern to its notes: content past the end grows it
// (whole bars), and deleting that content shrinks it back — never below 2 bars.
// A length set with the bars control is recorded as explicit and stays.
void testNoteEditsSizeThePatternToItsNotes() {
    auto trackManager = std::make_shared<TrackManager>();
    auto& pm = trackManager->getPatternManager();

    const PatternID wide = oneNotePattern(pm, "Four bars", 0.0, 16.0);
    pm.applyPatch(wide, [](PatternSource& p) { p.explicitLengthBeats = 16.0; }); // what the bars control records
    PianoRollPanel editor(trackManager);
    editor.loadPattern(wide);
    editor.setSnap(AestraUI::SnapGrid::Beat); // fixed, so a nudge is one beat
    nudgeAll(editor);
    const PatternSource* stored = pm.getPattern(wide);
    expect(stored && std::abs(std::get<MidiPayload>(stored->payload).notes[0].startBeat - 1.0) < 0.001,
           "precondition: the nudge reached the pattern");
    expect(stored && std::abs(stored->lengthBeats - 16.0) < 0.001,
           "a note edit keeps an explicitly 4-bar pattern at 4 bars");

    const PatternID tight = oneNotePattern(pm, "One bar", 3.0, 4.0);
    editor.loadPattern(tight);
    nudgeAll(editor); // the note now ends at beat 5, past the 1-bar pattern
    stored = pm.getPattern(tight);
    expect(stored && std::abs(stored->lengthBeats - 8.0) < 0.001,
           "a note edit past the end still grows the pattern to the next whole bar");

    // Made on the timeline at a chosen size (30 Dec 2026): a note inside keeps it, one past the end grows it.
    for (const double chosen : {2.5, 4.0, 12.0}) {
        const PatternID made = oneNotePattern(pm, "Chosen", 0.0, chosen);
        pm.applyPatch(made, [chosen](PatternSource& p) { p.explicitLengthBeats = chosen; });
        editor.loadPattern(made);
        editor.setSnap(AestraUI::SnapGrid::Beat);
        nudgeAll(editor); // ends at beat 2
        stored = pm.getPattern(made);
        expect(stored && std::abs(std::get<MidiPayload>(stored->payload).notes[0].startBeat - 1.0) < 0.001 &&
                   std::abs(stored->lengthBeats - chosen) < 0.001,
               "a note inside a chosen length leaves the length alone");
    }
    const PatternID passed = oneNotePattern(pm, "Passed", 3.0, 4.0);
    pm.applyPatch(passed, [](PatternSource& p) { p.explicitLengthBeats = 4.0; });
    editor.loadPattern(passed);
    editor.setSnap(AestraUI::SnapGrid::Beat);
    nudgeAll(editor); // ends at beat 5
    stored = pm.getPattern(passed);
    expect(stored && std::abs(stored->lengthBeats - 8.0) < 0.001, "and one past its end still grows it");

    // Grown by notes, shrinks back when they go: a 2-bar pattern edited so a
    // note ends in bar 4 grows to 16 beats; deleting that note returns it to
    // the 2-bar floor (8 beats), not the grown 4 bars.
    const PatternID grown = oneNotePattern(pm, "Grown", 12.0, 8.0);
    editor.loadPattern(grown);
    editor.setSnap(AestraUI::SnapGrid::Beat);
    nudgeAll(editor); // note now ends at beat 14, in bar 4
    stored = pm.getPattern(grown);
    expect(stored && std::abs(stored->lengthBeats - 16.0) < 0.001,
           "a note ending in bar 4 grows a 2-bar pattern to 4 bars");
    deleteAll(editor);
    stored = pm.getPattern(grown);
    expect(stored && std::get<MidiPayload>(stored->payload).notes.empty(),
           "precondition: the bar-4 note was deleted from the pattern");
    expect(stored && std::abs(stored->lengthBeats - 8.0) < 0.001,
           "deleting the notes that grew the pattern shrinks it back to 2 bars");

    // Explicit length is a floor, not a freeze: sized to 4 bars by hand, a
    // note drawn into bar 6 grows it to 24, and deleting that note shrinks
    // it back to the hand-set 16 — not to the 2-bar floor.
    const PatternID floored = oneNotePattern(pm, "Floored", 20.0, 16.0);
    pm.applyPatch(floored, [](PatternSource& p) { p.explicitLengthBeats = 16.0; });
    editor.loadPattern(floored);
    editor.setSnap(AestraUI::SnapGrid::Beat);
    nudgeAll(editor); // note now ends at beat 22, in bar 6
    stored = pm.getPattern(floored);
    expect(stored && std::abs(stored->lengthBeats - 24.0) < 0.001,
           "a hand-sized pattern still grows when a note passes its end");
    deleteAll(editor);
    stored = pm.getPattern(floored);
    expect(stored && std::abs(stored->lengthBeats - 16.0) < 0.001,
           "deleting the grown note returns a hand-sized pattern to its explicit length");

    // The owner's case (26 Dec 2026): notes took a pattern to 8 bars, and "-" is pressed until it says 4.
    {
        MidiPayload payload;
        Aestra::Audio::MidiNote n;
        n.pitch = 60; n.durationBeats = 1.0; n.velocity = 0.8f;
        for (const double start : {0.0, 14.0, 30.0}) {
            n.startBeat = start;
            payload.notes.push_back(n);
        }
        const PatternID cut = pm.createMidiPattern("Cut", 32.0, payload);
        const auto is = [&](double beats, size_t notes) {
            const auto* p = pm.getPattern(cut);
            return p && std::abs(p->lengthBeats - beats) < 0.001 && std::get<MidiPayload>(p->payload).notes.size() == notes;
        };
        editor.loadPattern(cut);
        for (int i = 0; i < 4; ++i) editor.adjustPatternLengthBars(-1);
        expect(is(16.0, 3), "minus goes to 4 bars with a note in bar 8, and keeps the note");
        AestraUI::NUIKeyEvent key;
        key.pressed = true;
        key.keyCode = AestraUI::NUIKeyCode::A;
        key.modifiers = AestraUI::NUIModifiers::Ctrl;
        editor.handleKeyEvent(key);
        key.keyCode = AestraUI::NUIKeyCode::Up;
        key.modifiers = AestraUI::NUIModifiers::None;
        editor.handleKeyEvent(key);
        expect(std::get<MidiPayload>(pm.getPattern(cut)->payload).notes[0].pitch != 60, "premise: every note moved up a key");
        expect(is(16.0, 3), "changing the notes' keys does not bring the 8 bars back");
        nudgeAll(editor);
        expect(is(32.0, 3), "moving them later does make room for them");
        trackManager->getCommandHistory().undo();
        expect(is(16.0, 3), "and undo is 4 bars again");
        for (int i = 0; i < 4; ++i) editor.adjustPatternLengthBars(1);
        expect(is(32.0, 3), "plus goes back to 8 bars, with every note");
        for (int i = 0; i < 20; ++i) editor.adjustPatternLengthBars(-1);
        expect(is(8.0, 3), "and minus ends at the 2 bars the roll can show");
    }

    // Note times are floats: one that ends a hair past the bar line does not ask for another bar.
    const PatternID hair = oneNotePattern(pm, "Hair", 14.000001, 16.0);
    editor.loadPattern(hair);
    nudgeAll(editor);
    stored = pm.getPattern(hair);
    expect(stored && std::abs(stored->lengthBeats - 16.0) < 0.001,
           "a note ending a rounding error past bar 4 keeps the pattern at 4 bars");

    // The bars controls record explicit length through SetPatternLengthCommand
    // (markExplicit) in the same undo step; a plain length set (the note-edit
    // path) must leave the recorded explicit length untouched.
    const PatternID cmd = oneNotePattern(pm, "Command", 0.0, 8.0);
    auto setLen = std::make_shared<SetPatternLengthCommand>(pm, cmd, 16.0, true);
    setLen->execute();
    stored = pm.getPattern(cmd);
    expect(stored && std::abs(stored->lengthBeats - 16.0) < 0.001 &&
               std::abs(stored->explicitLengthBeats - 16.0) < 0.001,
           "a hand-set length records both length and explicit length");
    setLen->undo();
    stored = pm.getPattern(cmd);
    expect(stored && std::abs(stored->lengthBeats - 8.0) < 0.001 &&
               std::abs(stored->explicitLengthBeats) < 0.001,
           "undoing a hand-set length restores length and explicit length together");
    setLen->redo();
    stored = pm.getPattern(cmd);
    expect(stored && std::abs(stored->lengthBeats - 16.0) < 0.001 &&
               std::abs(stored->explicitLengthBeats - 16.0) < 0.001,
           "redoing a hand-set length re-records both lengths");
    auto plainLen = std::make_shared<SetPatternLengthCommand>(pm, cmd, 24.0);
    plainLen->execute();
    stored = pm.getPattern(cmd);
    expect(stored && std::abs(stored->lengthBeats - 24.0) < 0.001 &&
               std::abs(stored->explicitLengthBeats - 16.0) < 0.001,
           "a plain length set changes the length but not the recorded explicit length");

    // Outside 4/4 the 2-bar floor alone undercuts the Arsenal's 8-beat
    // minimum loop: two bars of 3/4 is 6 beats, so the committed length
    // carries the 8-beat floor too (screen keeps matching the sound).
    trackManager->getTimelineClock().setBeatsPerBar(3);
    const PatternID threeFour = oneNotePattern(pm, "Three four", 4.0, 12.0);
    editor.loadPattern(threeFour);
    editor.setSnap(AestraUI::SnapGrid::Beat);
    nudgeAll(editor); // note ends at beat 6 = 2 bars of 3/4
    stored = pm.getPattern(threeFour);
    expect(stored && std::abs(stored->lengthBeats - 8.0) < 0.001,
           "in 3/4 a note edit never commits below the 8-beat Arsenal minimum");
    trackManager->getTimelineClock().setBeatsPerBar(4);

    // Opening is not an edit. An 808 whose tail runs past a 1-bar pattern, and a half-bar pattern,
    // keep their stored length when the Piano Roll opens them: loadPattern used to grow them, which
    // changed what was playing (the 808 rang longer) and made the scheduler replan mid-play.
    const PatternID tail = oneNotePattern(pm, "808 tail", 3.0, 4.0); // note ends at beat 4
    pm.applyPatch(tail, [](PatternSource& p) { std::get<MidiPayload>(p.payload).notes[0].durationBeats = 2.5; });
    editor.loadPattern(tail);
    stored = pm.getPattern(tail);
    expect(stored && std::abs(stored->lengthBeats - 4.0) < 0.001,
           "opening a pattern does not grow it to fit a long tail");
    const PatternID half = oneNotePattern(pm, "Half bar", 0.0, 2.0);
    editor.loadPattern(half);
    stored = pm.getPattern(half);
    expect(stored && std::abs(stored->lengthBeats - 2.0) < 0.001, "opening a half-bar pattern does not round it up");
}

// Owner, 2 Jan 2027: a note drawn past the end of its clip makes the clip longer, or nobody hears it.
void testAClipGrowsToHoldTheNoteDrawnPastItsEnd() {
    auto trackManager = std::make_shared<TrackManager>();
    auto& pm = trackManager->getPatternManager();
    auto& playlist = trackManager->getPlaylistModel();
    auto& history = trackManager->getCommandHistory();
    const auto lane = playlist.createLane("Bass");
    PianoRollPanel editor(trackManager);
    editor.setSnap(AestraUI::SnapGrid::Beat);
    const auto length = [&](const Aestra::Audio::ClipInstanceID& id) { return playlist.getClip(id)->durationBeats; };
    const auto is = [](double a, double b) { return std::abs(a - b) < 0.001; };

    const PatternID once = oneNotePattern(pm, "Once", 7.0, 8.0);
    const auto clip = playlist.addClipFromPattern(lane, once, 4.0, 8.0);
    editor.loadPattern(once);
    nudgeAll(editor); // the note now ends at beat 9
    expect(is(pm.getPattern(once)->lengthBeats, 12.0) && is(length(clip), 12.0), "the clip grows with the pattern, to the bar");
    expect(is(playlist.getClip(clip)->startBeat, 4.0), "and starts where it did");
    history.undo();
    expect(is(length(clip), 8.0) && is(pm.getPattern(once)->lengthBeats, 8.0), "one undo takes note and clip back");
    history.redo();
    expect(is(length(clip), 12.0), "redo grows it again");
    editor.loadPattern(once);
    deleteAll(editor);
    expect(is(pm.getPattern(once)->lengthBeats, 8.0) && is(length(clip), 8.0), "without the note the clip is as long as before, or it would play its start twice");

    const PatternID tight = oneNotePattern(pm, "Tight", 7.0, 8.0);
    const auto left = playlist.addClipFromPattern(lane, tight, 32.0, 8.0);
    const auto right = playlist.addClipFromPattern(lane, once, 42.0, 8.0);
    editor.loadPattern(tight);
    nudgeAll(editor);
    expect(is(length(left), 10.0), "it stops at the next clip");
    expect(is(playlist.getClip(right)->startBeat, 42.0) && is(length(right), 8.0), "which is left alone");

    const PatternID twice = oneNotePattern(pm, "Twice", 7.0, 8.0);
    const auto one = playlist.addClipFromPattern(lane, twice, 64.0, 8.0);
    const auto two = playlist.addClipFromPattern(lane, twice, 96.0, 8.0);
    editor.loadPattern(twice);
    nudgeAll(editor);
    expect(is(pm.getPattern(twice)->lengthBeats, 12.0), "premise: the pattern used twice did grow");
    expect(is(length(one), 8.0) && is(length(two), 8.0), "used twice, neither clip changes");

    // Cut short on purpose, a note out of sight past its end: changing its key says nothing about the clip.
    const PatternID cut = oneNotePattern(pm, "Cut", 6.0, 8.0);
    const auto shorter = playlist.addClipFromPattern(lane, cut, 128.0, 4.0);
    editor.loadPattern(cut);
    nudgeAll(editor);
    expect(is(length(shorter), 4.0), "a note that was already past the end does not grow the clip");

    // Two patterns in turn: the first one's clip still knows how long it was.
    const PatternID first = oneNotePattern(pm, "First", 7.0, 8.0), second = oneNotePattern(pm, "Second", 7.0, 8.0);
    const auto firstClip = playlist.addClipFromPattern(lane, first, 160.0, 8.0);
    const auto secondClip = playlist.addClipFromPattern(lane, second, 192.0, 8.0);
    for (const auto& id : {first, second}) {
        editor.loadPattern(id);
        nudgeAll(editor);
    }
    expect(is(length(firstClip), 12.0) && is(length(secondClip), 12.0), "premise: both clips grew");
    editor.loadPattern(first);
    deleteAll(editor);
    expect(is(length(firstClip), 8.0), "growing another clip does not make the first forget its length");
    history.undo();
    editor.loadPattern(first);
    expect(is(length(firstClip), 12.0), "premise: undo brings note and length back");
    deleteAll(editor);
    expect(is(length(firstClip), 8.0), "deleted, undone and deleted again, the clip is as long as before");

    // A clip that began earlier already lies over this one's end.
    const PatternID under = oneNotePattern(pm, "Under", 7.0, 8.0);
    playlist.addClipFromPattern(lane, twice, 224.0, 16.0);
    const auto covered = playlist.addClipFromPattern(lane, under, 228.0, 8.0);
    editor.loadPattern(under);
    nudgeAll(editor);
    expect(is(length(covered), 8.0), "an overlap with an earlier clip is not made longer");
}

} // namespace

// SPEC 3 §2.1 at the caller (review, #961): the helper tests prove the mapping, this proves
// onUpdate() actually puts it on screen. While the timeline plays through a clip of the loaded
// pattern, the editor's playhead sits at the clip-local beat, not parked at 0.
void testTimelinePlaybackMovesThePanelPlayhead() {
    auto trackManager = std::make_shared<TrackManager>();
    auto& patternManager = trackManager->getPatternManager();
    const PatternID patternId = patternManager.createMidiPattern("Timeline Playhead", 8.0, MidiPayload{});
    auto& playlist = trackManager->getPlaylistModel();
    const PlaylistLaneID lane = playlist.createLane("A");
    ClipInstance clip;
    clip.patternId = patternId;
    clip.sourceId = patternId.value;
    clip.startBeat = 8.0;
    clip.durationBeats = 8.0;
    playlist.addClip(lane, clip);

    PianoRollPanel editor(trackManager);
    editor.setVisible(true);
    editor.loadPattern(patternId);

    const double bpm = std::max(1.0, playlist.getBPM());
    trackManager->setPosition(10.5 * 60.0 / bpm); // arrangement beat 10.5, 2.5 beats into the clip
    trackManager->play();
    editor.onUpdate(1.0 / 60.0);
    expect(std::abs(editor.getPlayheadBeat() - 2.5) < 1e-6,
           "timeline playback through a clip should put the editor playhead at the clip-local beat");
    trackManager->stop();
}

// Owner, 27 Dec 2026: in timeline mode the piano roll's playhead is the song's, stopped too, and its ruler moves the song.
// It snapped back to 0 on the next frame, so a click there looked like it did nothing.
void testStoppedTimelinePlayheadShowsAndSeeks() {
    auto trackManager = std::make_shared<TrackManager>();
    const PatternID patternId = trackManager->getPatternManager().createMidiPattern("Seek", 8.0, MidiPayload{});
    auto& playlist = trackManager->getPlaylistModel();
    const PlaylistLaneID lane = playlist.createLane("A");
    for (const double start : {8.0, 32.0}) {
        ClipInstance clip;
        clip.patternId = patternId;
        clip.sourceId = patternId.value;
        clip.startBeat = start;
        clip.durationBeats = 8.0;
        playlist.addClip(lane, clip);
    }
    PianoRollPanel editor(trackManager); // opened with F7: no clip was named
    editor.setBounds({0.0f, 0.0f, 1000.0f, 640.0f});
    editor.onResize(1000, 640);
    editor.setVisible(true);
    editor.loadPattern(patternId);
    const double beatSeconds = 60.0 / std::max(1.0, playlist.getBPM());
    const auto songBeat = [&] { return trackManager->getPosition() / beatSeconds; };
    const auto near = [](double a, double b) { return std::abs(a - b) < 0.05; };

    trackManager->setPosition(10.5 * beatSeconds);
    editor.onUpdate(1.0 / 60.0);
    expect(near(editor.getPlayheadBeat(), 2.5), "stopped, the playhead shows where the song is in this clip");
    trackManager->setPosition(8.0 * beatSeconds);
    editor.onUpdate(1.0 / 60.0);
    expect(near(editor.getPlayheadBeat(), 0.0), "and at the clip's first beat it is at 0");

    const auto click = [](PianoRollPanel& panel, double beat) {
        auto& view = panel.view();
        const auto ruler = view.getRulerBounds();
        const double ppb = view.getGridBounds().width / view.getViewDurationBeats();
        AestraUI::NUIMouseEvent e;
        e.position = {ruler.x + static_cast<float>(beat * ppb), ruler.bottom() - 6.0f};
        e.button = AestraUI::NUIMouseButton::Left;
        e.type = AestraUI::NUIMouseEventType::Down;
        e.pressed = true;
        view.onMouseEvent(e);
        e.type = AestraUI::NUIMouseEventType::Up;
        e.pressed = false;
        e.released = true;
        view.onMouseEvent(e);
        panel.onUpdate(1.0 / 60.0);
    };
    editor.view().setLoopZone(std::make_pair(1.0, 2.0));
    click(editor, 5.0);
    expect(near(songBeat(), 13.0), "a click on the ruler moves the song, inside this clip");
    expect(near(editor.getPlayheadBeat(), 5.0), "and the playhead stays there on the next frame");
    expect(editor.view().getLoopZone().has_value(), "the highlight is kept");
    editor.setVisible(true);
    expect(editor.wantsEscape(false), "with a highlight, Escape is the piano roll's");
    editor.view().setLoopZone(std::nullopt);
    expect(!editor.wantsEscape(false), "with none, a fresh Escape may go to the Arsenal");
    expect(editor.wantsEscape(true), "but not a held one, which has just cleared the highlight");
    editor.view().setLoopZone(std::make_pair(1.0, 2.0));

    trackManager->setPosition(35.0 * beatSeconds); // the song is in the second clip now
    editor.onUpdate(1.0 / 60.0);
    click(editor, 6.0);
    expect(near(songBeat(), 38.0), "in another clip of the pattern, the click lands in that one");

    PianoRollPanel fresh(trackManager);
    fresh.setBounds({0.0f, 0.0f, 1000.0f, 640.0f});
    fresh.onResize(1000, 640);
    fresh.setVisible(true);
    trackManager->setPosition(26.0 * beatSeconds); // between the clips, nearer the second
    fresh.loadPattern(patternId);
    fresh.onUpdate(1.0 / 60.0);
    expect(near(fresh.getPlayheadBeat(), 0.0), "outside every clip it waits at 0");
    click(fresh, 2.0);
    expect(near(songBeat(), 34.0), "with no clip named, a seek goes to the nearest one");
}

// FD-63 (V83-PR1): the piano roll carries a note's chance and ratchet. Before, its note type had neither, so a note it
// wrote back (a duplicate, a paste) came out at 100% and x1: duplicating a 60% note made a copy that always played.
void testDuplicateKeepsChanceAndRatchet() {
    auto trackManager = std::make_shared<TrackManager>();
    auto& patternManager = trackManager->getPatternManager();

    MidiPayload payload;
    Aestra::Audio::MidiNote n;
    n.pitch = 62; n.startBeat = 0.0; n.durationBeats = 1.0; n.velocity = 0.8f;
    n.chance = 0.6f; n.ratchet = 3;
    payload.notes = {n};
    const PatternID patternId = patternManager.createMidiPattern("Expression Duplicate", 8.0, payload);

    PianoRollPanel editor(trackManager);
    editor.loadPattern(patternId);

    AestraUI::NUIKeyEvent ctrlA;
    ctrlA.keyCode = AestraUI::NUIKeyCode::A;
    ctrlA.modifiers = AestraUI::NUIModifiers::Ctrl;
    ctrlA.pressed = true;
    editor.handleKeyEvent(ctrlA);
    AestraUI::NUIKeyEvent ctrlD = ctrlA;
    ctrlD.keyCode = AestraUI::NUIKeyCode::D;
    editor.handleKeyEvent(ctrlD);

    const PatternSource* stored = patternManager.getPattern(patternId);
    expect(stored != nullptr && stored->isMidi(), "duplicated pattern should remain available");
    if (!stored || !stored->isMidi()) return;
    const auto& notes = std::get<MidiPayload>(stored->payload).notes;
    expect(notes.size() == 2, "Ctrl+D should add one copy");
    for (const auto& note : notes) {
        expect(std::abs(note.chance - 0.6f) < 1e-6f, "every note, original and copy, should keep its 60% chance");
        expect(note.ratchet == 3, "every note, original and copy, should keep its x3 ratchet");
    }

    // And the editor shows it: what it paints is what plays.
    for (const auto& ui : editor.getNotes()) {
        expect(std::abs(ui.chance - 0.6f) < 1e-6f && ui.ratchet == 3, "the editor's notes should carry chance and ratchet");
    }
}

// V83-HS1 (FD-63): the panel names the pattern's chords for the ruler and re-reads them after an edit.
void testChordsReachTheRulerAndFollowEdits() {
    auto trackManager = std::make_shared<TrackManager>();
    auto& patternManager = trackManager->getPatternManager();
    MidiPayload payload;
    const int bars[4][3] = {{50, 53, 57}, {46, 50, 53}, {53, 57, 60}, {55, 58, 62}}; // Dm  Bb  F  Gm
    for (int bar = 0; bar < 4; ++bar)
        for (int pitch : bars[bar]) {
            Aestra::Audio::MidiNote n;
            n.pitch = pitch; n.startBeat = bar * 4.0; n.durationBeats = 3.5; n.velocity = 0.8f;
            payload.notes.push_back(n);
        }
    const PatternID patternId = patternManager.createMidiPattern("Harmony", 16.0, payload);

    PianoRollPanel editor(trackManager);
    editor.loadPattern(patternId);
    const auto& chords = editor.getChords();
    const auto nameAt = [&](double beat) -> std::string {
        for (const auto& c : editor.getChords())
            if (beat >= c.startBeat && beat < c.endBeat) return c.name;
        return "";
    };
    expect(!chords.empty(), "a pattern of triads gives the ruler chords");
    expect(nameAt(1.0) == "Dm" && nameAt(5.0) == "Bb" && nameAt(9.0) == "F" && nameAt(13.0) == "Gm",
           "bars 1-4 read Dm, Bb, F, Gm (in ASCII: no bundled font has the flat sign)");
    bool romanOk = false;
    for (const auto& c : chords)
        if (c.name == "Dm") romanOk = c.roman == "i";
    expect(romanOk, "Dm is i in the detected D minor");
    bool tonesOk = false;
    for (const auto& c : chords)
        if (c.name == "F") tonesOk = c.toneMask == ((1u << 5) | (1u << 9) | (1u << 0));
    expect(tonesOk, "F's chord-tone rows are F, A and C");

    // Select all and move everything up a whole step: Dm becomes Em, and the ruler follows the committed edit.
    AestraUI::NUIKeyEvent ctrlA;
    ctrlA.keyCode = AestraUI::NUIKeyCode::A;
    ctrlA.modifiers = AestraUI::NUIModifiers::Ctrl;
    ctrlA.pressed = true;
    editor.handleKeyEvent(ctrlA);
    AestraUI::NUIKeyEvent up;
    up.keyCode = AestraUI::NUIKeyCode::Up;
    up.pressed = true;
    editor.handleKeyEvent(up);
    editor.handleKeyEvent(up);
    expect(nameAt(1.0) == "Em", "after transposing up two semitones bar 1 reads Em");
}

// Every pad hit is a C4: a busy hat used to pull the key and the chords on the ruler towards C.
void testDrumsStayOutOfTheHarmony() {
    auto trackManager = std::make_shared<TrackManager>();
    auto& units = trackManager->getUnitManager();
    const auto hat = units.createUnit("Hat", UnitType::Sampler);
    const auto keys = units.createUnit("Keys", UnitType::Sampler);
    MidiPayload payload;
    const auto put = [&](double at, double length, int pitch, UnitID unit) {
        Aestra::Audio::MidiNote n;
        n.pitch = pitch; n.startBeat = at; n.durationBeats = length; n.velocity = 0.8f; n.unitId = unit;
        payload.notes.push_back(n);
    };
    for (int i = 0; i < 32; ++i) put(i * 0.25, 0.25, 60, hat);
    for (int bar = 0; bar < 2; ++bar)
        for (int pitch : {52, 56, 59, 63}) put(bar * 4.0, 1.0, pitch, keys); // Emaj7
    PianoRollPanel editor(trackManager);
    editor.setVisible(true);
    editor.loadPattern(trackManager->getPatternManager().createMidiPattern("Beat", 8.0, payload));
    const auto& harmony = editor.getHarmony();
    expect(!harmony.chords.empty() && harmony.chords.front().root == 4, "the chord is the one the keys play");
    expect(std::none_of(harmony.chords.begin(), harmony.chords.end(), [](const auto& c) { return c.root == 0; }), "no C chord from the hat");
}

// V83-MU1 (FD-63 Quiet): ideas come after a pause, for the bar after the last note; an edit clears them; Off is off.
void testMuseIdeasAfterAPause() {
    auto trackManager = std::make_shared<TrackManager>();
    auto& patternManager = trackManager->getPatternManager();
    MidiPayload payload;
    const double mel[][3] = {{69, 0, 0.5}, {72, 0.5, 0.5}, {70, 1, 1}, {69, 2, 0.5}, {67, 2.5, 0.5}, {65, 3, 1}};
    for (const auto& m : mel) {
        Aestra::Audio::MidiNote n;
        n.pitch = static_cast<int>(m[0]); n.startBeat = m[1]; n.durationBeats = m[2]; n.velocity = 0.8f;
        payload.notes.push_back(n);
    }
    for (int pitch : {50, 53, 57}) {
        Aestra::Audio::MidiNote n;
        n.pitch = pitch; n.startBeat = 0.0; n.durationBeats = 1.75; n.velocity = 0.6f;
        payload.notes.push_back(n);
    }
    const PatternID patternId = patternManager.createMidiPattern("Muse", 8.0, payload);

    PianoRollPanel editor(trackManager);
    editor.setVisible(true);
    editor.loadPattern(patternId);
    expect(editor.getMuseIdeas().empty(), "no ideas the moment the pattern opens");
    editor.onUpdate(0.5);
    expect(editor.getMuseIdeas().empty(), "none before the pause is long enough");
    editor.onUpdate(0.5);
    editor.onUpdate(0.5);
    const auto& ideas = editor.getMuseIdeas();
    expect(ideas.size() == 3, "three ideas after a pause");
    bool inBar2 = !ideas.empty();
    for (const auto& idea : ideas)
        for (const auto& n : idea.notes) inBar2 = inBar2 && n.startBeat >= 4.0 && n.startBeat < 8.0;
    expect(inBar2, "every idea is for bar 2, the bar after the last note");
    expect(!ideas.empty() && ideas[0].label.rfind("Like bar 1, ", 0) == 0, "the first is made from bar 1");

    AestraUI::NUIKeyEvent ctrlA;
    ctrlA.keyCode = AestraUI::NUIKeyCode::A;
    ctrlA.modifiers = AestraUI::NUIModifiers::Ctrl;
    ctrlA.pressed = true;
    editor.handleKeyEvent(ctrlA);
    AestraUI::NUIKeyEvent up;
    up.keyCode = AestraUI::NUIKeyCode::Up;
    up.pressed = true;
    editor.handleKeyEvent(up);
    expect(editor.getMuseIdeas().empty(), "an edit clears ideas for the old notes");

    editor.setMuseMode(AestraUI::MuseMode::Off);
    for (int i = 0; i < 5; ++i) editor.onUpdate(0.5);
    expect(editor.getMuseIdeas().empty(), "Off: no ideas, however long the pause");
}

// A sound with no notes yet gets a part that suits its name; one that is not music and does not say what it is, none.
// Keeping one is remembered.
void testMuseStartsAnEmptySound() {
    auto trackManager = std::make_shared<TrackManager>();
    auto& units = trackManager->getUnitManager();
    const UnitID kick = units.createUnit("Kick 01", UnitGroup::Drums);
    const UnitID bass = units.createUnit("Bass", UnitGroup::Synth);
    const UnitID oneShot = units.createUnit("zz 17", UnitGroup::Drums);
    MidiPayload payload;
    for (double at : {0.0, 1.5, 4.0, 5.5}) {
        Aestra::Audio::MidiNote n;
        n.pitch = 60; n.startBeat = at; n.durationBeats = 0.25; n.velocity = 0.8f; n.unitId = kick;
        payload.notes.push_back(n);
    }
    const PatternID pattern = trackManager->getPatternManager().createMidiPattern("Empty bass", 8.0, payload);
    PianoRollPanel editor(trackManager);
    editor.setVisible(true);
    Aestra::Audio::Muse::IdeaTaste learned;
    int lessons = 0;
    editor.setMuseTaste({}, [&](const Aestra::Audio::Muse::IdeaTaste& taste) { learned = taste; ++lessons; });
    editor.loadPattern(pattern);
    editor.setEditingUnit(oneShot);
    for (int i = 0; i < 4; ++i) editor.onUpdate(0.5);
    expect(editor.getMuseIdeas().empty(), "a one-shot that does not say what it is gets no part");
    editor.setEditingUnit(bass);
    for (int i = 0; i < 4; ++i) editor.onUpdate(0.5);
    const auto ideas = editor.getMuseIdeas();
    expect(ideas.size() == 3, "an empty bass gets three parts");
    std::vector<double> at;
    if (!ideas.empty()) for (const auto& n : ideas[0].notes) at.push_back(n.startBeat);
    expect((at == std::vector<double>{0.0, 1.5, 4.0, 5.5}), "the first plays with the kick");
    expect(!ideas.empty() && ideas[0].lengthBeats == 8.0 && ideas[0].notes[0].unitId == bass, "over the whole pattern, for the bass");
    editor.view().previewIdea(0);
    editor.view().keepPreviewedIdea();
    size_t kept = 0;
    for (const auto& n : std::get<MidiPayload>(trackManager->getPatternManager().getPattern(pattern)->payload).notes) kept += n.unitId == bass;
    expect(kept == 4, "kept, it is in the pattern beside the kick");
    expect(lessons == 1 && learned.lean(Aestra::Audio::Muse::IdeaKind::Start) > 0.0, "and it is remembered");
}

// A loop zone was drawn on the ruler and played, then cleared. Stopped at the top, the playhead must be at beat 0
// (bar 1). The panel used to read the zone the last playback was SCHEDULED with, which only resets on the next play,
// so it kept showing the cleared zone's start bar: "stuck at a bar, reset does not go back to 1".
void testClearedLoopZoneDoesNotPinTheStoppedPlayhead() {
    auto trackManager = std::make_shared<TrackManager>();
    const PatternID patternId = trackManager->getPatternManager().createMidiPattern("Zone", 16.0, MidiPayload{});

    PianoRollPanel editor(trackManager);
    editor.setVisible(true);
    editor.loadPattern(patternId);

    trackManager->setArsenalLoopZone(TrackManager::ArsenalLoopZone{patternId, 8.0, 12.0});
    trackManager->playPatternInArsenal(patternId, 0.0, true); // scheduled with the zone
    trackManager->stop();

    editor.onUpdate(1.0 / 60.0);
    expect(std::abs(editor.getPlayheadBeat() - 8.0) < 1e-6,
           "stopped with the zone still drawn, the playhead sits at the zone's start");

    trackManager->setArsenalLoopZone(std::nullopt); // the user clears the range
    trackManager->setPosition(0.0);
    trackManager->setPlayStartPosition(0.0); // reset / rewind to the start
    editor.onUpdate(1.0 / 60.0);
    expect(std::abs(editor.getPlayheadBeat() - 0.0) < 1e-6,
           "after the zone is cleared and the transport reset, the playhead is back at bar 1");
}

// The piano roll is an ordinary floating panel like the rest: not full-window
// (it sits in the same placement region, respects the file browser).
void testPanelShellMatchesOtherPanels() {
    auto trackManager = std::make_shared<TrackManager>();
    PianoRollPanel editor(trackManager);
    expect(!editor.isFullWindow(), "the piano roll is not a full-window editor");
}

// New notes are never written under a unit the rack no longer has (missing-unit warnings on every load).
void testEditingUnitIsAlwaysALiveUnit() {
    auto trackManager = std::make_shared<TrackManager>();
    auto& units = trackManager->getUnitManager();
    const UnitID keys = units.createUnit("Keys", UnitType::Sampler);
    PianoRollPanel editor(trackManager);
    editor.setEditingUnit(keys);
    expect(editor.getEditingUnitId() == keys, "control: a unit in the rack is the editing unit");
    editor.setEditingUnit(keys + 41);
    expect(editor.getEditingUnitId() == 0, "a unit id that names nothing in the rack is not taken as the editing unit");
}

// Selection System Spec slice 4 (decision 7): selected notes are the one selection. Picking notes clears the Arsenal's
// highlight but not the unit the panel edits; another surface's selection clears the notes.
void testNotesAreOneSelection() {
    auto trackManager = std::make_shared<TrackManager>();
    MidiPayload payload;
    Aestra::Audio::MidiNote n1;
    n1.pitch = 60; n1.startBeat = 0.0; n1.durationBeats = 1.0; n1.velocity = 0.8f;
    Aestra::Audio::MidiNote n2;
    n2.pitch = 64; n2.startBeat = 2.0; n2.durationBeats = 1.0; n2.velocity = 0.8f;
    payload.notes = {n1, n2};
    const PatternID patternId = trackManager->getPatternManager().createMidiPattern("Selection model", 8.0, payload);
    PianoRollPanel editor(trackManager);
    editor.loadPattern(patternId);
    Aestra::SelectionModel model;
    editor.setSelectionModel(&model);
    model.select(Aestra::SelectionSurface::ArsenalUnits, {5}, Aestra::SelectMode::Replace, Aestra::Reason::Click);
    const auto unitBefore = editor.getEditingUnitId();

    AestraUI::NUIKeyEvent ctrlA;
    ctrlA.keyCode = AestraUI::NUIKeyCode::A;
    ctrlA.modifiers = AestraUI::NUIModifiers::Ctrl;
    ctrlA.pressed = true;
    editor.handleKeyEvent(ctrlA);
    editor.syncNoteSelection();  // what the next update does
    expect(model.active() && model.active()->surface == Aestra::SelectionSurface::PianoRollNotes &&
               model.active()->ids.size() == 2,
           "Ctrl+A makes both notes the one selection, replacing the Arsenal's unit");
    expect(editor.getEditingUnitId() == unitBefore, "the panel still edits the same unit (a target, not a selection)");

    // A committed edit moves the notes: the same selection, re-keyed.
    AestraUI::NUIKeyEvent right;
    right.keyCode = AestraUI::NUIKeyCode::Right;
    right.pressed = true;
    editor.handleKeyEvent(right);
    editor.syncNoteSelection();
    expect(model.active() && model.active()->surface == Aestra::SelectionSurface::PianoRollNotes &&
               model.active()->ids.size() == 2,
           "moved notes stay the one selection");

    model.select(Aestra::SelectionSurface::TimelineClips, {11}, Aestra::SelectMode::Replace, Aestra::Reason::Click);
    const auto& notes = editor.getNotes();
    expect(notes.size() == 2 && !notes[0].selected && !notes[1].selected, "another surface's selection clears the notes");
    editor.syncNoteSelection();
    expect(model.active() && model.active()->surface == Aestra::SelectionSurface::TimelineClips,
           "and the cleared notes do not take it back");
}

// The pattern menu changed the notes on screen while the old pattern kept playing: nobody was told (owner, 24 Dec 2026).
void testChoosingAPatternReportsIt() {
    auto trackManager = std::make_shared<TrackManager>();
    auto& patterns = trackManager->getPatternManager();
    const PatternID first = patterns.createMidiPattern("First", 4.0, MidiPayload{});
    const PatternID second = patterns.createMidiPattern("Second", 8.0, MidiPayload{});
    PianoRollPanel editor(trackManager);
    std::vector<uint64_t> chosen;
    editor.setOnPatternChosen([&](PatternID id) { chosen.push_back(id.value); });

    editor.loadPattern(first);
    expect(chosen.empty(), "a load from outside is not reported back, or the two would call each other");
    editor.choosePattern(second);
    expect(editor.getCurrentPatternId() == second, "the chosen pattern is on screen");
    expect(chosen.size() == 1 && chosen[0] == second.value, "and it is reported once, so playback can follow");
    editor.choosePattern(second);
    expect(chosen.size() == 1, "choosing the pattern already open does nothing");
}

// Alt+click a ghost note: the panel goes to that pattern and that sound, and the Arsenal is told (owner, 27 Dec 2026).
void testChoosingAUnitReportsIt() {
    auto trackManager = std::make_shared<TrackManager>();
    auto& units = trackManager->getUnitManager();
    const UnitID kick = units.createUnit("Kick", UnitType::Sampler);
    const UnitID bass = units.createUnit("Bass", UnitType::Sampler);
    PianoRollPanel editor(trackManager);
    std::vector<UnitID> told;
    editor.setOnEditingUnitChanged([&](UnitID id) { told.push_back(id); });
    editor.setEditingUnit(kick);
    editor.chooseUnit(bass);
    expect(editor.getEditingUnitId() == bass && told.size() == 1 && told[0] == bass, "the sound chosen is edited, and reported once");
    editor.chooseUnit(bass);
    editor.chooseUnit(bass + 41);
    expect(editor.getEditingUnitId() == bass && told.size() == 1, "the same sound, or one that is gone, changes nothing");
}

// The piano roll's Solo: only what it shows is heard, it goes along to the next sound, and undo gives everything back (owner, 27 Dec 2026).
void testSoloFollowsTheSoundOnScreen() {
    auto trackManager = std::make_shared<TrackManager>();
    auto& units = trackManager->getUnitManager();
    auto& history = trackManager->getCommandHistory();
    const UnitID kick = units.createUnit("Kick", UnitType::Sampler);
    const UnitID bass = units.createUnit("Bass", UnitType::Sampler);
    const UnitID lead = units.createUnit("Lead", UnitType::Sampler);
    const auto soloed = [&] {
        std::string who;
        for (const UnitID id : {kick, bass, lead})
            if (units.getUnit(id)->isSolo) who += units.getUnit(id)->name + (units.getUnit(id)->isMuted ? "(muted) " : " ");
        return who;
    };
    PianoRollPanel editor(trackManager);
    editor.setVisible(true);
    editor.toggleSolo();
    expect(soloed().empty(), "with no sound open there is nothing to solo");

    units.setUnitSolo(lead, true); // from the Arsenal, before
    units.setUnitMute(bass, true);
    editor.setEditingUnit(kick);
    expect(soloed() == "Lead " && !editor.isUnitSoloed(), "a solo made in the Arsenal stays where it is");
    const size_t steps = history.getUndoStack().size();
    editor.toggleSolo();
    expect(soloed() == "Kick " && editor.isUnitSoloed(), "only the sound on screen is heard");
    editor.chooseUnit(bass);
    expect(soloed() == "Bass " && !units.getUnit(bass)->isMuted, "the solo goes along, and a muted sound is heard");
    expect(history.getUndoStack().size() == steps + 1, "going to another sound is not an undo step");
    editor.chooseUnit(lead);
    expect(soloed() == "Lead " && units.getUnit(bass)->isMuted, "the muted sound is muted again once left");
    history.undo();
    expect(soloed() == "Lead " && units.getUnit(bass)->isMuted && !units.getUnit(kick)->isMuted, "undo: the solos and mutes from before");

    units.setUnitSolo(lead, false);
    editor.chooseUnit(bass);
    expect(soloed().empty(), "with the solo gone, nothing follows");
    editor.toggleSolo();
    expect(soloed() == "Bass ", "a muted sound can be soloed");
    editor.toggleSolo();
    expect(soloed().empty() && units.getUnit(bass)->isMuted, "off: everything is as before, mute included");

    editor.toggleSolo();
    units.setUnitSolo(kick, true); // a second one, in the Arsenal
    expect(!editor.isUnitSoloed(), "with two soloed it is not only this one");
    editor.chooseUnit(lead);
    expect(soloed() == "Kick Bass ", "a solo changed in the Arsenal is left alone");
    units.setUnitSolo(kick, false);
    editor.setVisible(false);
    editor.setEditingUnit(bass);
    editor.setEditingUnit(kick);
    expect(soloed() == "Bass ", "closed, it moves no solo");
}

// The solo stays true to undo, redo and the Arsenal, whatever the order.
void testSoloAndUndoAgree() {
    auto trackManager = std::make_shared<TrackManager>();
    auto& units = trackManager->getUnitManager();
    auto& history = trackManager->getCommandHistory();
    const UnitID a = units.createUnit("A", UnitType::Sampler);
    const UnitID b = units.createUnit("B", UnitType::Sampler);
    const auto state = [&] {
        std::string s;
        for (const UnitID id : units.getAllUnitIDs()) {
            const auto* u = units.getUnit(id);
            s += u->name + (u->isSolo ? "s" : "") + (u->isMuted ? "m" : "") + " ";
        }
        return s;
    };
    PianoRollPanel editor(trackManager);
    editor.setVisible(true);
    editor.setEditingUnit(a);
    units.setUnitMute(a, true);

    editor.toggleSolo();
    editor.toggleSolo();
    history.undo();
    expect(state() == "As B ", "undo of Solo off: soloed again");
    editor.toggleSolo();
    expect(state() == "Am B ", "and off once more, it is muted as it was");
    history.undo();
    editor.chooseUnit(b);
    expect(state() == "Am Bs ", "a solo that undo gave back goes along to the next sound");
    editor.toggleSolo();

    editor.chooseUnit(a);
    editor.toggleSolo();
    editor.setVisible(false);
    editor.setEditingUnit(b);
    editor.setVisible(true);
    editor.toggleSolo();
    expect(state() == "Am Bs ", "soloing another sound after the panel was closed mutes the first one again");
    editor.toggleSolo();

    editor.chooseUnit(a);
    editor.toggleSolo();
    units.setUnitSolo(b, true);
    editor.toggleSolo();
    editor.toggleSolo();
    expect(state() == "Am B ", "taking the solo back from a second one keeps the mute in mind");

    units.setUnitMute(a, false);
    editor.toggleSolo();
    units.setUnitSolo(a, false);
    units.setUnitSolo(a, true);
    editor.chooseUnit(b);
    expect(state() == "As B ", "off and on in the Arsenal, it is the Arsenal's solo and stays");
    units.setUnitSolo(a, false);

    editor.chooseUnit(a);
    editor.toggleSolo();
    const auto add = std::make_shared<Aestra::Audio::AddUnitCommand>(units, "C", UnitType::Sampler);
    history.pushAndExecute(add);
    editor.chooseUnit(add->getCreatedUnitId());
    expect(state() == "A B Cs ", "a new sound takes the solo");
    history.undo();
    history.undo();
    history.redo();
    history.redo();
    expect(state() == "As B C ", "solo and new sound redone: still one soloed");

    MidiPayload payload;
    Aestra::Audio::MidiNote n;
    n.pitch = 60; n.startBeat = 0.0; n.durationBeats = 1.0; n.velocity = 0.8f; n.unitId = a;
    payload.notes.push_back(n);
    editor.setEditingUnit(a);
    editor.loadPattern(trackManager->getPatternManager().createMidiPattern("Sel", 4.0, payload));
    AestraUI::NUIKeyEvent ctrlA;
    ctrlA.keyCode = AestraUI::NUIKeyCode::A;
    ctrlA.modifiers = AestraUI::NUIModifiers::Ctrl;
    ctrlA.pressed = true;
    editor.handleKeyEvent(ctrlA);
    expect(!editor.getNotes().empty() && editor.getNotes()[0].selected, "the note is selected");
    editor.toggleSolo();
    expect(!editor.getNotes().empty() && editor.getNotes()[0].selected, "Solo leaves the selection alone");
}

int main() {
    testAClipGrowsToHoldTheNoteDrawnPastItsEnd();
    testSoloFollowsTheSoundOnScreen();
    testSoloAndUndoAgree();
    testChoosingAUnitReportsIt();
    testChoosingAPatternReportsIt();
    testPanelShellMatchesOtherPanels();
    testDuplicateKeepsChanceAndRatchet();
    testChordsReachTheRulerAndFollowEdits();
    testMuseIdeasAfterAPause();
    testMuseStartsAnEmptySound();
    testDrumsStayOutOfTheHarmony();
    testTimelinePlaybackMovesThePanelPlayhead();
    testStoppedTimelinePlayheadShowsAndSeeks();
    testClearedLoopZoneDoesNotPinTheStoppedPlayhead();
    testHarmonyContextRoundtripThroughPanel();
    testSelectionSurvivesCommittedEditRoundTrip();
    testNotesAreOneSelection();
    testNoteEditsSizeThePatternToItsNotes();
    testEditingUnitIsAlwaysALiveUnit();
    if (failures == 0) {
        std::cout << "PianoRollPanelPersistenceTest passed\n";
        return EXIT_SUCCESS;
    }
    std::cerr << "PianoRollPanelPersistenceTest: " << failures << " failure(s)\n";
    return EXIT_FAILURE;
}

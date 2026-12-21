// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Shortcuts tell the truth (owner request, 21 Dec 2026). The app described keys it did not have: a tooltip said
// "Record (R)", "Solo track (S)", "Arm for recording (O)" and a clip menu said "Open in piano roll  Enter", and
// none of those keys did anything. Each key below is driven through the same entry point the window manager uses
// (onKeyEvent / handleShortcutKey), so a handler that only works when called directly does not pass. The twin of
// each key is the button or menu row it is named after: same effect, same undo step.

#include "Models/TrackManager.h"
#include "NUIButton.h"
#include "TrackManagerUI.h"
#include "TrackUIComponent.h"
#include "TransportBar.h"

#include <iostream>
#include <memory>
#include <string>

using namespace Aestra::Audio;

namespace {

int g_failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        std::cout << "[FAIL] " << message << '\n';
        ++g_failures;
    }
}

AestraUI::NUIKeyEvent key(AestraUI::NUIKeyCode code, AestraUI::NUIModifiers modifiers = AestraUI::NUIModifiers::None) {
    AestraUI::NUIKeyEvent e;
    e.keyCode = code;
    e.pressed = true;
    e.released = false;
    e.modifiers = modifiers;
    return e;
}

std::shared_ptr<TrackUIComponent> findLane(const AestraUI::NUIComponent& node) {
    for (const auto& child : node.getChildren()) {
        if (auto lane = std::dynamic_pointer_cast<TrackUIComponent>(child))
            return lane;
        if (child)
            if (auto nested = findLane(*child))
                return nested;
    }
    return nullptr;
}

/// A real TrackManagerUI over one lane that has a Track and one MIDI clip, the lane selected.
struct Fixture {
    std::shared_ptr<TrackManager> trackManager = std::make_shared<TrackManager>();
    std::shared_ptr<TrackManagerUI> ui;
    std::shared_ptr<TrackUIComponent> lane;
    PlaylistLaneID laneId;
    PatternID patternId;
    ClipInstanceID clipId;

    Fixture() {
        auto& playlist = trackManager->getPlaylistModel();
        patternId = trackManager->getPatternManager().createMidiPattern("Shortcut", 4.0, MidiPayload{});
        laneId = playlist.createLane("Shortcut lane");
        trackManager->createTrack(laneId, "Shortcut track");
        clipId = playlist.addClipFromPattern(laneId, patternId, 8.0, 4.0);

        ui = std::make_shared<TrackManagerUI>(trackManager);
        ui->setBounds(AestraUI::NUIRect(0.0f, 0.0f, 1400.0f, 600.0f));
        ui->refreshTracks();
        lane = findLane(*ui);
        if (lane)
            ui->selectTrack(lane.get());
    }

    const PlaylistLane* laneModel() const { return trackManager->getPlaylistModel().getLane(laneId); }
    bool armed() const { return trackManager->getTrackForLane(laneId)->armed; }
};

// S solos the selected track, as its header button does, and Ctrl+Z takes it back: one undo step, not a side door.
void testSSolosTheSelectedTrack() {
    Fixture f;
    check(f.lane != nullptr, "fixture built a lane row");
    if (!f.lane)
        return;
    check(!f.laneModel()->solo, "the lane starts un-soloed");
    const bool handled = f.ui->onKeyEvent(key(AestraUI::NUIKeyCode::S));
    check(handled, "S is consumed when a track is selected");
    check(f.laneModel()->solo, "S solos the selected track");
    f.ui->onKeyEvent(key(AestraUI::NUIKeyCode::S));
    check(!f.laneModel()->solo, "S again un-solos it");
    f.ui->onKeyEvent(key(AestraUI::NUIKeyCode::S));
    check(f.laneModel()->solo, "soloed once more");
    f.trackManager->getCommandHistory().undo();
    check(!f.laneModel()->solo, "undo reverts the solo S made (the button's own command)");
}

// O arms the selected track for recording.
void testOArmsTheSelectedTrack() {
    Fixture f;
    if (!f.lane)
        return;
    check(!f.armed(), "the track starts disarmed");
    check(f.ui->onKeyEvent(key(AestraUI::NUIKeyCode::O)), "O is consumed when a track is selected");
    check(f.armed(), "O arms the selected track");
    f.ui->onKeyEvent(key(AestraUI::NUIKeyCode::O));
    check(!f.armed(), "O again disarms it");
}

// With nothing selected the letters are not ours: S and O fall through (to musical typing, in the app).
void testSAndOWaitForASelection() {
    Fixture f;
    f.ui->clearSelection();
    check(!f.ui->onKeyEvent(key(AestraUI::NUIKeyCode::S)), "S is not consumed with no track selected");
    check(!f.ui->onKeyEvent(key(AestraUI::NUIKeyCode::O)), "O is not consumed with no track selected");
    check(!f.laneModel()->solo && !f.armed(), "and nothing changed");
}

// While computer-keyboard notes own the letters, S and O are notes (D and C#): the track keys must not steal them.
void testNoteKeysWinWhileComputerKeyboardNotesAreOn() {
    Fixture f;
    if (!f.lane)
        return;
    bool notesOn = true;
    f.ui->setLetterKeysTaken([&notesOn]() { return notesOn; });
    check(!f.ui->onKeyEvent(key(AestraUI::NUIKeyCode::S)), "S is left alone while note keys are on");
    check(!f.ui->onKeyEvent(key(AestraUI::NUIKeyCode::O)), "O is left alone while note keys are on");
    check(!f.laneModel()->solo && !f.armed(), "no solo and no arm while note keys are on");
    notesOn = false;
    f.ui->onKeyEvent(key(AestraUI::NUIKeyCode::S));
    check(f.laneModel()->solo, "S works again once note keys are off");
}

// A held S or O sends repeats: the first press flips the selection once, and the repeats must not flip it back.
void testHeldSAndODoNotToggleAgain() {
    Fixture f;
    if (!f.lane)
        return;
    check(f.ui->onKeyEvent(key(AestraUI::NUIKeyCode::S)), "S is consumed when a track is selected");
    check(f.laneModel()->solo, "the first S solos the selected track");
    AestraUI::NUIKeyEvent heldS = key(AestraUI::NUIKeyCode::S);
    heldS.repeat = true;
    check(f.ui->onKeyEvent(heldS), "a held S is consumed");
    check(f.laneModel()->solo, "a held S does not un-solo it");
    f.ui->onKeyEvent(key(AestraUI::NUIKeyCode::O));
    check(f.armed(), "the first O arms the selected track");
    AestraUI::NUIKeyEvent heldO = key(AestraUI::NUIKeyCode::O);
    heldO.repeat = true;
    check(f.ui->onKeyEvent(heldO), "a held O is consumed");
    check(f.armed(), "a held O does not disarm it");
}

// A held modifier makes it another chord (Ctrl+S saves, Alt/Shift belong to other gestures): not a solo.
void testModifiedLettersAreNotTrackKeys() {
    Fixture f;
    if (!f.lane)
        return;
    f.ui->onKeyEvent(key(AestraUI::NUIKeyCode::S, AestraUI::NUIModifiers::Ctrl));
    f.ui->onKeyEvent(key(AestraUI::NUIKeyCode::S, AestraUI::NUIModifiers::Shift));
    f.ui->onKeyEvent(key(AestraUI::NUIKeyCode::O, AestraUI::NUIModifiers::Alt));
    check(!f.laneModel()->solo && !f.armed(), "Ctrl+S, Shift+S and Alt+O do not solo or arm");
}

// Enter opens the selected clip in its editor, as its menu row ("Open in piano roll  Enter") says.
void testEnterOpensTheSelectedClip() {
    Fixture f;
    PatternID openedPattern;
    double openedBeat = -1.0;
    int opened = 0;
    f.ui->setOnOpenPatternInPianoRoll([&](PatternID id, double beat) {
        openedPattern = id;
        openedBeat = beat;
        ++opened;
    });

    check(!f.ui->onKeyEvent(key(AestraUI::NUIKeyCode::Enter)) && opened == 0, "Enter with no clip selected opens nothing");

    f.ui->selectClips({f.clipId}, TrackSelectionIntent::Replace);
    check(f.ui->onKeyEvent(key(AestraUI::NUIKeyCode::Enter)), "Enter is consumed with a clip selected");
    check(opened == 1, "Enter opens the selected MIDI clip once");
    check(openedPattern == f.patternId, "it opens that clip's pattern");
    check(openedBeat == 8.0, "from the clip's own position, as a double-click does");

    f.ui->onKeyEvent(key(AestraUI::NUIKeyCode::Enter, AestraUI::NUIModifiers::Ctrl));
    check(opened == 1, "Ctrl+Enter is another chord and opens nothing");
}

// R is Record: it presses the transport's Record button, announcing the arm the way a click does.
void testRArmsRecordingFromTheTransport() {
    Aestra::TransportBar bar;
    bool lastArmed = false;
    int calls = 0;
    bar.setOnRecord([&](bool armed) {
        lastArmed = armed;
        ++calls;
    });

    check(bar.handleShortcutKey(key(AestraUI::NUIKeyCode::R)), "R is consumed by the transport");
    check(calls == 1 && lastArmed, "R arms recording");
    check(bar.handleShortcutKey(key(AestraUI::NUIKeyCode::R)), "R is consumed again");
    check(calls == 2 && !lastArmed, "R again disarms it");

    check(!bar.handleShortcutKey(key(AestraUI::NUIKeyCode::R, AestraUI::NUIModifiers::Ctrl)) && calls == 2,
          "Ctrl+R is not Record");
    check(!bar.handleShortcutKey(key(AestraUI::NUIKeyCode::R, AestraUI::NUIModifiers::Shift)) && calls == 2,
          "Shift+R is not Record");

    AestraUI::NUIKeyEvent held = key(AestraUI::NUIKeyCode::R);
    held.repeat = true;
    check(!bar.handleShortcutKey(held) && calls == 2, "a held R does not machine-gun the arm");

    AestraUI::NUIKeyEvent release = key(AestraUI::NUIKeyCode::R);
    release.pressed = false;
    release.released = true;
    check(!bar.handleShortcutKey(release) && calls == 2, "releasing R does nothing");

    check(!bar.handleShortcutKey(key(AestraUI::NUIKeyCode::M)) && calls == 2, "other letters are not the transport's");
}

} // namespace

int main() {
    std::cout << "ShortcutTruthTest: the keys the app names do what the app says\n";
    testSSolosTheSelectedTrack();
    testOArmsTheSelectedTrack();
    testSAndOWaitForASelection();
    testNoteKeysWinWhileComputerKeyboardNotesAreOn();
    testModifiedLettersAreNotTrackKeys();
    testHeldSAndODoNotToggleAgain();
    testEnterOpensTheSelectedClip();
    testRArmsRecordingFromTheTransport();

    if (g_failures == 0) {
        std::cout << "All shortcut truth checks passed.\n";
        return 0;
    }
    std::cout << g_failures << " shortcut truth check(s) failed.\n";
    return 1;
}

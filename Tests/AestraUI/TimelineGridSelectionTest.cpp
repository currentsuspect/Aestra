// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// SPEC 3 §1.2: the timeline's selection exit.
//
// Owner reports: "Left-clicking outside the zone does nothing; you have to right-click." Nothing
// ever cleared the ruler zone. And "I cannot highlight in the grid": the marquee only existed
// behind the Multi-Select tool.
//
// Owner ruling (2026-09-23): a drag on empty grid marquees by default; one left click on empty
// grid, or Esc, clears BOTH the clip selection and the ruler zone.
//
// The ruler zone here is made the way a user makes it: a right-drag in the ruler, through
// onMouseEvent. Clip hit-rects are only filled while rendering, so the band's clip hit-test
// is not reachable here; its release rules are pinned headless in TimelineMarqueeTest.

#include "Commands/CreateTrackWithLaneCommand.h"
#include "PatternManager.h"
#include "PlaylistModel.h"
#include "TrackManager.h"
#include "TrackManagerUI.h"
#include "TrackManagerUIMath.h"
#include "TrackUIComponent.h"

#include "../Support/NullRenderer.h"
#include "NUIContextMenu.h"
#include "NUIThemeSystem.h"

#include <cmath>
#include <functional>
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

AestraUI::NUIMouseEvent mouse(AestraUI::NUIMouseEventType type, AestraUI::NUIMouseButton button, float x, float y,
                              AestraUI::NUIModifiers modifiers = AestraUI::NUIModifiers::None) {
    AestraUI::NUIMouseEvent e;
    e.type = type;
    e.button = button;
    e.position = {x, y};
    e.pressed = type == AestraUI::NUIMouseEventType::Down;
    e.released = type == AestraUI::NUIMouseEventType::Up;
    e.modifiers = modifiers;
    return e;
}

struct Fixture {
    std::shared_ptr<TrackManager> trackManager = std::make_shared<TrackManager>();
    std::shared_ptr<TrackManagerUI> ui = std::make_shared<TrackManagerUI>(trackManager);
    float gridX = 0.0f;

    Fixture() {
        ui->setBounds(AestraUI::NUIRect(0.0f, 0.0f, 1400.0f, 700.0f));
        const float controls = AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth;
        gridX = controls + kTimelineGridInsetX;
    }

    // A right-drag in the ruler: the ruler zone, as a user makes it.
    void makeRulerZone() {
        const float y = kTimelineRulerTop + 6.0f;
        using T = AestraUI::NUIMouseEventType;
        const auto right = AestraUI::NUIMouseButton::Right;
        ui->onMouseEvent(mouse(T::Down, right, gridX + 100.0f, y));
        ui->onMouseEvent(mouse(T::Move, right, gridX + 400.0f, y));
        ui->onMouseEvent(mouse(T::Up, right, gridX + 400.0f, y));
    }

    AestraUI::NUIMouseEvent gridPress(AestraUI::NUIModifiers modifiers = AestraUI::NUIModifiers::None) const {
        return mouse(AestraUI::NUIMouseEventType::Down, AestraUI::NUIMouseButton::Left, gridX + 250.0f,
                     kTimelineTimeBandHeight + 20.0f, modifiers);
    }
};

// The report: a left click on empty grid is the exit. It clears the zone, and is a click, not a band.
void testClickOnEmptyGridClearsTheRulerZone() {
    Fixture f;
    f.makeRulerZone();
    check(f.ui->hasRulerSelection(), "a right-drag in the ruler makes a zone (so the next check is not vacuous)");

    const auto press = f.gridPress();
    check(f.ui->beginGridMarquee(press), "a plain left press on empty grid starts the default marquee");
    check(!f.ui->hasRulerSelection(), "and clears the ruler zone");
    check(f.ui->isMarqueeActive(), "the marquee owns the gesture from the press");

    auto release = press;
    release.type = AestraUI::NUIMouseEventType::Up;
    release.pressed = false;
    release.released = true;
    f.ui->onMouseEvent(release);
    check(!f.ui->isMarqueeActive(), "the release ends it");
    check(f.ui->getSelectedTracks().empty(), "a click on the grid never selects a lane (the header rail owns that)");
}

// Shift/Ctrl extend a selection, so they must not start by wiping it.
void testModifiedPressKeepsTheZone() {
    Fixture f;
    f.makeRulerZone();
    check(f.ui->beginGridMarquee(f.gridPress(AestraUI::NUIModifiers::Shift)), "Shift+press on grid starts a band");
    check(f.ui->hasRulerSelection(), "Shift+press keeps the ruler zone: it adds, it does not replace");
}

// The default marquee belongs to the Select tool; the other tools keep their own grid gestures.
void testOtherToolsDoNotStartTheGridMarquee() {
    Fixture f;
    f.makeRulerZone();
    f.ui->setCurrentTool(PlaylistTool::Split);
    check(!f.ui->beginGridMarquee(f.gridPress()), "the Split tool's grid press is not a marquee");
    check(f.ui->hasRulerSelection(), "and it leaves the zone alone");
}

// Select is what the timeline starts with (owner, 29 Dec 2026); Settings can say Draw. With nothing to stamp, Draw does
// what Select does on empty grid; with a clip in hand it keeps the click for stamping.
void testSelectIsTheDefaultAndDrawFallsBackToTheBandWhenItHasNothingToStamp() {
    Fixture f;
    check(f.ui->getCurrentTool() == PlaylistTool::Select, "the Track Manager starts on Select");
    check(f.ui->beginGridMarquee(f.gridPress()), "a press on empty grid starts the selection band");
    Fixture g; // a band is already running in f, so Draw gets its own
    g.ui->setCurrentTool(PlaylistTool::Paint);
    check(!g.ui->canPaintClip(), "a fresh project has nothing to stamp");
    check(g.ui->beginGridMarquee(g.gridPress()), "so Draw does the same");
}

// Owner, 29 Dec 2026: the pencil "didn't at first register until i had to select a clip". Before any clip was touched it
// draws the pattern open in the Arsenal; a copied clip still wins, and an open pattern that is gone is nothing to draw.
void testThePencilDrawsTheOpenPatternFromItsFirstClick() {
    Fixture f;
    CreateTrackWithLaneCommand(*f.trackManager, "Drums").execute();
    f.ui->refreshTracks();
    auto& playlist = f.trackManager->getPlaylistModel();
    auto& patterns = f.trackManager->getPatternManager();
    const PatternID open = patterns.createMidiPattern("Open", 8.0, MidiPayload{});
    const PatternID other = patterns.createMidiPattern("Other", 4.0, MidiPayload{});
    PatternID shown = open;
    f.ui->setOpenPatternReader([&shown] { return shown; });
    f.ui->setCurrentTool(PlaylistTool::Paint);
    check(f.ui->canPaintClip(), "the pencil is ready before any clip is touched");
    check(!f.ui->beginGridMarquee(f.gridPress()), "so its first press is not a highlight");
    TrackUIComponent* row = nullptr;
    for (const auto& child : f.ui->getChildren())
        if (auto* r = dynamic_cast<TrackUIComponent*>(child.get()); r && !row) row = r;
    check(row != nullptr, "there is a track to draw on");
    if (!row) return;
    f.ui->onPaintClip(row, 0.0);
    const auto clips = playlist.getLane(playlist.getLaneId(0))->clips;
    check(clips.size() == 1, "one click makes one clip");
    if (clips.empty()) return;
    const auto* drawn = &clips.front();
    check( drawn->patternId == open && drawn->durationBeats == 8.0, "of the open pattern, at its own length");
    shown = other;
    f.ui->selectClips({drawn->id}, TrackSelectionIntent::Replace);
    f.ui->copySelectedClip();
    check(f.ui->paintSource().patternId == open, "a clip that was copied wins over the open pattern");

    Fixture g;
    g.ui->setOpenPatternReader([] { return PatternID{987654}; });
    check(!g.ui->canPaintClip(), "a pattern that is gone is nothing to draw");
}

// The loop has its own lane, with a grip at each end. A loop that is drawn can be grabbed, also after a click on the grid
// has cleared the zone; and only in the lane, so the bar numbers beside a loop end still move the playhead.
void testLoopEndsAreGrabbedInTheirLane() {
    using T = AestraUI::NUIMouseEventType;
    const auto left = AestraUI::NUIMouseButton::Left;
    const float lane = kTimelineRulerTop + kTimelineLoopLaneHeight * 0.5f;
    const float numbers = kTimelineTimeBandHeight - 6.0f;
    const auto drag = [&](Fixture& f, float y) {
        const float endX = f.gridX + static_cast<float>(f.ui->getLoopEndBeat() * f.ui->getHorizontalZoom());
        f.ui->onMouseEvent(mouse(T::Down, left, endX, y));
        f.ui->onMouseEvent(mouse(T::Move, left, endX + 200.0f, y));
        f.ui->onMouseEvent(mouse(T::Up, left, endX + 200.0f, y));
    };
    Fixture f;
    f.makeRulerZone();
    f.ui->beginGridMarquee(f.gridPress());
    auto release = f.gridPress();
    release.type = T::Up;
    release.pressed = false;
    release.released = true;
    f.ui->onMouseEvent(release);
    check(f.ui->isLoopEnabled() && !f.ui->hasRulerSelection(), "the loop outlives the zone it came from");
    const double before = f.ui->getLoopEndBeat();
    drag(f, lane);
    check(f.ui->getLoopEndBeat() > before, "its end can still be dragged in the loop lane");

    Fixture g;
    g.makeRulerZone();
    const double end = g.ui->getLoopEndBeat();
    drag(g, numbers);
    check(g.ui->getLoopEndBeat() == end, "a press on the bar numbers beside a loop end does not move the loop");
}

// Esc is the other exit. It used to require a clip or lane selection, so a lone zone survived it.
void testEscClearsALoneRulerZone() {
    Fixture f;
    f.makeRulerZone();
    check(f.ui->hasRulerSelection() && f.ui->minimapShowsSelection(), "zone made, on the grid and the overview");
    AestraUI::NUIKeyEvent esc;
    esc.keyCode = AestraUI::NUIKeyCode::Escape;
    esc.pressed = true;
    check(f.ui->onKeyEvent(esc), "Esc with only a ruler zone is handled");
    check(!f.ui->hasRulerSelection(), "Esc clears the ruler zone");
    check(!f.ui->minimapShowsSelection(), "and the overview's highlight with it");
    check(f.ui->isLoopEnabled(), "one press is one step: its loop is still there");
    esc.repeat = true;
    f.ui->onKeyEvent(esc);
    check(f.ui->isLoopEnabled(), "a held key does not run on into the loop");
    esc.repeat = false;
    check(f.ui->onKeyEvent(esc) && !f.ui->isLoopEnabled(), "the second press takes the loop");
    check(!f.ui->onKeyEvent(esc), "and a third has nothing left to do");

    // The report: a click on the grid took the highlight but left a loop Esc could not clear.
    Fixture g;
    g.makeRulerZone();
    g.ui->clearRulerSelection();
    check(g.ui->onKeyEvent(esc) && !g.ui->isLoopEnabled(), "Esc clears the loop a click left behind");
}

// Owner, 27 Dec 2026: the highlight stayed over the lanes whatever was selected next.
void testTheHighlightGivesWayToWhatIsSelectedNext() {
    Fixture f;
    CreateTrackWithLaneCommand(*f.trackManager, "Drums").execute();
    auto& playlist = f.trackManager->getPlaylistModel();
    const auto pattern = f.trackManager->getPatternManager().createMidiPattern("Beat", 4.0, MidiPayload{});
    playlist.addClipFromPattern(playlist.getLaneId(0), pattern, 0.0, 4.0);
    f.ui->refreshTracks();
    f.makeRulerZone();
    AestraUI::NUIKeyEvent all;
    all.keyCode = AestraUI::NUIKeyCode::A;
    all.modifiers = AestraUI::NUIModifiers::Ctrl;
    all.pressed = true;
    f.ui->onKeyEvent(all);
    check(!f.ui->hasRulerSelection() && !f.ui->minimapShowsSelection(), "selecting a clip drops the highlight");
    check(f.ui->isLoopEnabled(), "its loop plays on");
    AestraUI::NUIKeyEvent esc;
    esc.keyCode = AestraUI::NUIKeyCode::Escape;
    esc.pressed = true;
    f.ui->onKeyEvent(esc);
    check(f.ui->isLoopEnabled(), "Esc lets go of the clip first");
    f.ui->onKeyEvent(esc);
    check(!f.ui->isLoopEnabled(), "then of the loop");

    f.makeRulerZone();
    f.ui->selectAllTracks();
    check(!f.ui->hasRulerSelection(), "selecting tracks drops it too");
    f.makeRulerZone();
    check(f.ui->hasRulerSelection(), "and a new highlight can be made with tracks selected");
}

// Several selected tracks go with one Delete and come back with one undo (owner, 22 Dec 2026).
void testDeleteTakesEverySelectedTrack() {
    Fixture f;
    auto& tm = *f.trackManager;
    for (const char* name : {"Drums", "Bass", "Keys"})
        tm.getCommandHistory().pushAndExecute(std::make_shared<CreateTrackWithLaneCommand>(tm, name));
    f.ui->refreshTracks();
    const auto rows = [&] { return tm.getPlaylistModel().getLaneCount(); };
    const size_t all = rows();
    check(all >= 3, "three tracks made");
    int asked = 0;
    bool answer = false;
    f.ui->setOnConfirmDialogRequest([&](const std::string&, const std::string&, const std::string&,
                                        std::function<void(bool)> reply) { ++asked; reply(answer); });
    AestraUI::NUIKeyEvent del;
    del.keyCode = AestraUI::NUIKeyCode::Delete;
    del.pressed = true;
    f.ui->clearSelection();
    f.ui->onKeyEvent(del);
    check(rows() == all, "Delete with nothing selected leaves the tracks");

    f.ui->selectAllTracks();
    del.repeat = true;
    f.ui->onKeyEvent(del);
    check(rows() == all, "a held key does not run on into the tracks");
    del.repeat = false;
    f.ui->onKeyEvent(del);
    check(rows() == 0 && tm.getChannelCount() == 0 && asked == 0, "empty tracks go together, with their channels, unasked");
    tm.getCommandHistory().undo();
    f.ui->refreshTracks();
    check(rows() == all && tm.getChannelCount() == all, "one undo brings them all back");
    check(tm.getPlaylistModel().getLane(tm.getPlaylistModel().getLaneId(0))->name == "Drums", "in their places");

    const auto beat = tm.getPatternManager().createMidiPattern("Beat", 4.0, {});
    tm.getPlaylistModel().addClipFromPattern(tm.getPlaylistModel().getLaneId(1), beat, 0.0, 4.0);
    f.ui->selectAllTracks();
    f.ui->onKeyEvent(del);
    check(asked == 1 && rows() == all, "tracks holding a clip ask once, and Cancel keeps them all");
    answer = true;
    f.ui->onKeyEvent(del);
    check(asked == 2 && rows() == 0, "and go once confirmed");
}

// Muse adds, renames and undoes tracks without telling the timeline; the next paint must show them.
void testTimelineFollowsTracksMadeElsewhere() {
    Fixture f;
    auto& tm = *f.trackManager;
    Aestra::Testing::NullRenderer renderer;
    const auto shown = [&] {
        static_cast<AestraUI::NUIComponent&>(*f.ui).onRender(renderer);
        f.ui->selectAllTracks();
        return f.ui->getSelectedTracks().size();
    };
    const size_t before = shown();
    tm.getCommandHistory().pushAndExecute(std::make_shared<CreateTrackWithLaneCommand>(tm, "Keys"));
    check(shown() == before + 1, "a track made outside the timeline shows on the next paint");
    tm.getCommandHistory().undo();
    check(shown() == before, "and its undo takes the row away");
}

// The loop's bar moves the loop and the selection; its length stays (owner, 22 Dec 2026).
void testBarMovesTheLoop() {
    using T = AestraUI::NUIMouseEventType;
    const auto left = AestraUI::NUIMouseButton::Left;
    const float lane = kTimelineRulerTop + kTimelineLoopLaneHeight * 0.5f;
    Fixture f;
    f.makeRulerZone();
    const auto x = [&](double beat) { return f.gridX + static_cast<float>(beat * f.ui->getHorizontalZoom()); };
    const double start = f.ui->getLoopStartBeat(), end = f.ui->getLoopEndBeat(), middle = (start + end) * 0.5;
    f.ui->onMouseEvent(mouse(T::Down, left, x(middle), lane));
    f.ui->onMouseEvent(mouse(T::Up, left, x(middle), lane));
    check(f.ui->getLoopStartBeat() == start && f.ui->getLoopEndBeat() == end, "a click on the bar leaves the loop where it is");
    f.ui->onMouseEvent(mouse(T::Down, left, x(middle), lane));
    f.ui->onMouseEvent(mouse(T::Move, left, x(middle + 4.0), lane));
    f.ui->onMouseEvent(mouse(T::Up, left, x(middle + 4.0), lane));
    check(f.ui->getLoopStartBeat() == start + 4.0 && f.ui->getLoopEndBeat() == end + 4.0, "dragging the bar moves the whole loop");
    check(f.ui->hasRulerSelection() && f.ui->getSelectionBeatRange().first == start + 4.0, "and the selection with it");
    f.ui->onMouseEvent(mouse(T::Down, left, x(middle + 4.0), lane));
    f.ui->onMouseEvent(mouse(T::Move, left, x(-40.0), lane));
    f.ui->onMouseEvent(mouse(T::Up, left, x(-40.0), lane));
    check(f.ui->getLoopStartBeat() == 0.0 && f.ui->getLoopEndBeat() == end - start, "it stops at the song's start at full length");
}

// A row scrolled half under the ruler: what it clips for itself stays inside the rows, and the rows' clip is back after.
void testARowNeverUnclipsTheRuler() {
    struct Recorder : Aestra::Testing::NullRenderer {
        AestraUI::NUIRect rect{};
        void setClipRect(const AestraUI::NUIRect& r) override { rect = r; }
        void clearClipRect() override { rect = {}; }
    } recorder;
    Fixture f;
    f.trackManager->getCommandHistory().pushAndExecute(std::make_shared<CreateTrackWithLaneCommand>(*f.trackManager, "Drums"));
    f.ui->refreshTracks();
    std::shared_ptr<TrackUIComponent> row;
    for (const auto& child : f.ui->getChildren())
        if (auto r = std::dynamic_pointer_cast<TrackUIComponent>(child)) row = r;
    check(row != nullptr, "a row to draw");
    if (!row) return;
    const float top = kTimelineTimeBandHeight;
    {
        const TrackUIComponent::RowsClip clip(*row, recorder, {f.gridX, top - 20.0f, 100.0f, 46.0f});
        check(recorder.rect.y == top && recorder.rect.height == 26.0f, "the part under the ruler is cut off");
    }
    check(recorder.rect.y == top && recorder.rect.width > 1000.0f, "and the rows' own clip is back afterwards");
}

// Shift+click on a header takes the rows from the last click to this one; Ctrl picks one (owner, 22 Dec 2026).
void testShiftClickTakesARangeOfTracks() {
    using T = AestraUI::NUIMouseEventType;
    using M = AestraUI::NUIModifiers;
    Fixture f;
    auto& tm = *f.trackManager;
    for (int i = 0; i < 6; ++i)
        tm.getCommandHistory().pushAndExecute(std::make_shared<CreateTrackWithLaneCommand>(tm, "T" + std::to_string(i)));
    f.ui->refreshTracks();
    std::vector<TrackUIComponent*> rows;
    for (const auto& child : f.ui->getChildren())
        if (auto* row = dynamic_cast<TrackUIComponent*>(child.get())) rows.push_back(row);
    std::sort(rows.begin(), rows.end(), [](auto* a, auto* b) { return a->getBounds().y < b->getBounds().y; });
    check(rows.size() >= 6, "six rows");
    if (rows.size() < 6) return;
    const auto click = [&](size_t i, M modifiers) {
        const auto b = rows[i]->getBounds();
        for (const T type : {T::Down, T::Up})
            f.ui->onMouseEvent(mouse(type, AestraUI::NUIMouseButton::Left, b.x + 60.0f, b.y + b.height * 0.5f, modifiers));
    };
    const auto picked = [&] {
        std::string out;
        for (size_t i = 0; i < 6; ++i) out += rows[i]->isSelected() ? '1' : '0';
        return out;
    };
    click(1, M::None);
    click(4, M::Shift);
    check(picked() == "011110", "Shift takes the range: " + picked());
    click(2, M::Shift);
    check(picked() == "011000", "another Shift+click redraws it from the same start: " + picked());
    click(0, M::Shift);
    check(picked() == "110000", "and it runs upwards too: " + picked());
    click(3, M::Ctrl);
    check(picked() == "110100", "Ctrl adds one: " + picked());
    click(5, M::Shift);
    check(picked() == "000111", "and the next range starts there: " + picked());
}

// "Automate" on an effect's knob: the lane it opens is on screen, also for a track that was just out of it.
void testAnOpenedAutomationLaneIsOnScreen() {
    Fixture f;
    for (int i = 0; i < 14; ++i) CreateTrackWithLaneCommand(*f.trackManager, "Track " + std::to_string(i)).execute();
    f.ui->refreshTracks();
    auto& playlist = f.trackManager->getPlaylistModel();
    const auto last = playlist.getLaneId(playlist.getLaneCount() - 1);
    const AutomationRef knob = AutomationRef::knob(7, 3, "EQ: Output", 0.5f);
    check(f.ui->getVerticalScroll() == 0.0f, "starts at the top");
    f.ui->revealAutomationLane(last, knob);
    const float shown = f.ui->getVerticalScroll();
    check(f.ui->isAutomationLaneShown(last) && shown > 0.0f, "it scrolls down to the lane");
    f.ui->revealLane(last);
    check(f.ui->getVerticalScroll() <= shown, "far enough for the lane under the track, not only the track");
    f.ui->setVerticalScroll(0.0f);
    f.ui->revealAutomationLane(last, knob);
    check(f.ui->getVerticalScroll() == shown, "and again when it was open already");
    f.ui->showAutomationLane(last, AutomationRef::knob(7, 3, "EQ: Output", 0.8f));
    check(f.ui->automationLaneTarget(last).rest == 0.8f, "a knob that has moved starts its curve where it is now");
}

// A right-click in the selection asks about the time; it neither drops the selection nor deletes a clip.
void testRightClickInTheSelectionKeepsIt() {
    using T = AestraUI::NUIMouseEventType;
    const auto right = AestraUI::NUIMouseButton::Right;
    Fixture f;
    f.makeRulerZone();
    const auto range = f.ui->getSelectionBeatRange();
    for (const float y : {kTimelineRulerTop + 6.0f, kTimelineTimeBandHeight + 30.0f}) {
        f.ui->onMouseEvent(mouse(T::Down, right, f.gridX + 250.0f, y));
        f.ui->onMouseEvent(mouse(T::Up, right, f.gridX + 250.0f, y));
        check(f.ui->hasRulerSelection() && f.ui->getSelectionBeatRange() == range, "a right-click on the selection keeps it");
        check(f.ui->isContextMenuOpen(), "and opens its menu");
        f.ui->closeContextMenu();
    }
}

// Owner, 27 Dec 2026: a left click on the ruler moves the playhead and never clears the loop; a right click or Esc clears it.
void testOnlyARightClickClearsTheLoop() {
    using T = AestraUI::NUIMouseEventType;
    const auto left = AestraUI::NUIMouseButton::Left;
    const float numbers = kTimelineTimeBandHeight - 6.0f;
    const auto press = [&](Fixture& f, float from, float to) {
        f.ui->onMouseEvent(mouse(T::Down, left, f.gridX + from, numbers));
        if (to != from) f.ui->onMouseEvent(mouse(T::Move, left, f.gridX + to, numbers));
        f.ui->onMouseEvent(mouse(T::Up, left, f.gridX + to, numbers));
    };
    const auto on = [](Fixture& f) { return f.ui->hasRulerSelection() && f.ui->isLoopEnabled(); };
    Fixture f;
    f.makeRulerZone(); // 100 to 400
    check(on(f), "a zone and its loop");
    press(f, 250.0f, 250.0f);
    check(on(f), "a click inside only moves the playhead");
    press(f, 600.0f, 700.0f);
    check(on(f), "a scrub outside keeps them");
    press(f, 600.0f, 600.0f);
    check(on(f), "a click outside keeps them too");
    check(f.trackManager->getPosition() > 0.0, "and the playhead goes there");
    const auto had = f.ui->getSelectionBeatRange();
    auto ctrl = mouse(T::Down, left, f.gridX + 600.0f, numbers);
    ctrl.modifiers = AestraUI::NUIModifiers::Ctrl;
    f.ui->onMouseEvent(ctrl);
    ctrl = mouse(T::Up, left, f.gridX + 600.0f, numbers);
    ctrl.modifiers = AestraUI::NUIModifiers::Ctrl;
    f.ui->onMouseEvent(ctrl);
    check(on(f) && f.ui->getSelectionBeatRange() == had, "a Ctrl+click without a drag leaves them as they were");
    const auto right = AestraUI::NUIMouseButton::Right;
    f.ui->onMouseEvent(mouse(T::Down, right, f.gridX + 600.0f, numbers));
    f.ui->onMouseEvent(mouse(T::Up, right, f.gridX + 600.0f, numbers));
    check(!f.ui->hasRulerSelection() && !f.ui->isLoopEnabled(), "a right click outside clears the zone and turns the loop off");
}

// Copy a stretch, take the bar somewhere else, paste.
void testCutAndPasteAStretch() {
    using T = AestraUI::NUIMouseEventType;
    Fixture f;
    CreateTrackWithLaneCommand(*f.trackManager, "Drums").execute();
    auto& playlist = f.trackManager->getPlaylistModel();
    const auto lane = playlist.getLaneId(0);
    const auto pattern = f.trackManager->getPatternManager().createMidiPattern("Beat", 32.0, MidiPayload{});
    playlist.addClipFromPattern(lane, pattern, 0.0, 32.0);
    f.ui->refreshTracks();
    f.makeRulerZone();
    const auto [start, end] = f.ui->getSelectionBeatRange();
    const auto key = [&](AestraUI::NUIKeyCode code) {
        AestraUI::NUIKeyEvent e;
        e.keyCode = code;
        e.pressed = true;
        e.modifiers = AestraUI::NUIModifiers::Ctrl;
        return f.ui->onKeyEvent(e);
    };
    const auto covered = [&](double beat) {
        int n = 0;
        for (const auto& c : playlist.getLane(lane)->clips) n += c.containsBeat(beat);
        return n;
    };
    const double inside = (start + end) * 0.5;
    check(key(AestraUI::NUIKeyCode::X), "Ctrl+X on a stretch is taken");
    check(covered(inside) == 0 && covered(end + 0.5) == 1, "it leaves a gap and moves nothing");
    f.ui->selectLoopRange(40.0, 40.0 + (end - start)); // where the bar is dragged to
    check(key(AestraUI::NUIKeyCode::V), "Ctrl+V is taken");
    check(covered(40.0 + (end - start) * 0.5) == 1 && covered(40.0 + (end - start) + 0.1) == 0, "it lands at the new selection");
    f.trackManager->getCommandHistory().undo();
    f.trackManager->getCommandHistory().undo();
    check(covered(inside) == 1 && covered(41.0) == 0, "a paste and a cut are one undo each");
}

// Two tracks, a 32-beat clip on each, drawn once so their rects are known, with Select in hand.
struct ClipFixture : Fixture {
    PlaylistLaneID lane, other;
    AestraUI::NUIRect clip, otherClip;
    ClipFixture() {
        CreateTrackWithLaneCommand(*trackManager, "Video").execute();
        CreateTrackWithLaneCommand(*trackManager, "Music").execute();
        auto& playlist = trackManager->getPlaylistModel();
        lane = playlist.getLaneId(0);
        other = playlist.getLaneId(1);
        const auto pattern = trackManager->getPatternManager().createMidiPattern("Take", 32.0, MidiPayload{});
        playlist.addClipFromPattern(lane, pattern, 0.0, 32.0);
        playlist.addClipFromPattern(other, pattern, 0.0, 32.0);
        ui->refreshTracks();
        ui->setHorizontalZoom(20.0f); // 48 beats and more in view: a drag past the edge would be held at it
        paint();
    }
    void paint() {
        Aestra::Testing::NullRenderer renderer;
        static_cast<AestraUI::NUIComponent&>(*ui).onRender(renderer);
        for (const auto& child : ui->getChildren())
            if (const auto* row = dynamic_cast<const TrackUIComponent*>(child.get()))
                for (const auto& [id, rect] : row->getAllClipBounds()) (row->getLaneId() == lane ? clip : otherClip) = rect;
    }
    bool rightClick(double beat, float y) {
        const auto right = AestraUI::NUIMouseButton::Right;
        const bool taken = ui->onMouseEvent(mouse(AestraUI::NUIMouseEventType::Down, right, xAt(beat), y));
        ui->onMouseEvent(mouse(AestraUI::NUIMouseEventType::Up, right, xAt(beat), y));
        return taken;
    }
    size_t clipsOn(PlaylistLaneID id) const { return trackManager->getPlaylistModel().getLane(id)->clips.size(); }
    double beatsOn(PlaylistLaneID id) const {
        double sum = 0.0;
        for (const auto& c : trackManager->getPlaylistModel().getLane(id)->clips) sum += c.durationBeats;
        return sum;
    }
    float xAt(double beat) const { return gridX + static_cast<float>(beat * ui->getHorizontalZoom()); }
    float body() const { return clip.y + clip.height * 0.7f; }
    void drag(double fromBeat, double toBeat, float y) {
        using T = AestraUI::NUIMouseEventType;
        const auto left = AestraUI::NUIMouseButton::Left;
        ui->onMouseEvent(mouse(T::Down, left, xAt(fromBeat), y));
        ui->onMouseEvent(mouse(T::Move, AestraUI::NUIMouseButton::None, xAt((fromBeat + toBeat) * 0.5), y));
        ui->onMouseEvent(mouse(T::Move, AestraUI::NUIMouseButton::None, xAt(toBeat), y));
        ui->onMouseEvent(mouse(T::Up, left, xAt(toBeat), y));
    }
    bool key(AestraUI::NUIKeyCode code, AestraUI::NUIModifiers mods = AestraUI::NUIModifiers::None, bool repeat = false) {
        AestraUI::NUIKeyEvent e;
        e.keyCode = code;
        e.pressed = true;
        e.repeat = repeat;
        e.modifiers = mods;
        return ui->onKeyEvent(e);
    }
    double clipBeats() const { return beatsOn(lane); }
    double songEnd() const { return trackManager->getPlaylistModel().getTotalDurationBeats(); }
};

// Owner, 29 Dec 2026: highlight on the grid, Shift+Delete, and only that time is gone. No trip to the ruler, no loop.
void testADragInAClipHighlightsTimeAndShiftDeleteTakesIt() {
    ClipFixture f;
    check(f.clip.width > 50.0f && f.clip.height > 20.0f, "the clip is on screen (so the drags below land on it)");
    f.drag(4.0, 8.0, f.body());
    const auto [from, to] = f.ui->getSelectionBeatRange();
    check(f.ui->hasRulerSelection() && std::abs(from - 4.0) < 0.01 && std::abs(to - 8.0) < 0.01, "a drag in a clip highlights 4 to 8");
    check(f.ui->isGridHighlight() && f.ui->highlightedLanes() == std::vector<PlaylistLaneID>{f.lane}, "on that track only");
    check(!f.ui->isLoopEnabled(), "and does not make a loop");
    check(f.trackManager->getPlaylistModel().getLane(f.lane)->clips.front().startBeat == 0.0, "the clip has not moved");
    check(f.key(AestraUI::NUIKeyCode::Delete, AestraUI::NUIModifiers::Shift), "Shift+Delete is taken");
    check(std::abs(f.songEnd() - 28.0) < 0.01 && std::abs(f.clipBeats() - 28.0) < 0.01, "four beats are gone and the song closed up");
    check(std::abs(f.beatsOn(f.other) - 28.0) < 0.01, "on every track, so the song stays in time");
    check(!f.ui->hasRulerSelection(), "the highlight goes with the time");
    f.key(AestraUI::NUIKeyCode::Delete, AestraUI::NUIModifiers::Shift, true);
    check(std::abs(f.clipBeats() - 28.0) < 0.01, "keys still held down take nothing more");
    f.trackManager->getCommandHistory().undo();
    check(std::abs(f.clipBeats() - 32.0) < 0.01, "one undo brings it back");
}

void testDeleteOnAHighlightLeavesAGap() {
    ClipFixture f;
    f.drag(8.0, 4.0, f.body()); // leftwards is the same stretch
    check(f.key(AestraUI::NUIKeyCode::Delete), "Delete is taken");
    check(std::abs(f.songEnd() - 32.0) < 0.01 && std::abs(f.clipBeats() - 28.0) < 0.01, "the stretch is empty and nothing moved");
    check(std::abs(f.beatsOn(f.other) - 32.0) < 0.01, "and the track that was not highlighted is untouched");
}

void testAHeaderDragStillMovesTheClip() {
    ClipFixture f;
    f.drag(4.0, 8.0, f.clip.y + 4.0f);
    check(!f.ui->hasRulerSelection(), "a drag on the header highlights nothing");
    check(f.trackManager->getPlaylistModel().getLane(f.lane)->clips.front().startBeat > 0.0, "it moves the clip");
}

void testAGridHighlightLeavesTheLoopAlone() {
    ClipFixture f;
    f.ui->selectLoopRange(16.0, 24.0);
    check(!f.ui->isGridHighlight(), "the ruler's highlight is the whole song's");
    f.drag(36.0, 40.0, f.body()); // empty grid, after the clip
    check(f.ui->isGridHighlight() && std::abs(f.ui->getSelectionBeatRange().first - 36.0) < 0.01, "empty grid highlights too");
    check(f.ui->isLoopEnabled() && f.ui->getLoopEndBeat() == 24.0, "the loop stays where it was");
    f.drag(44.0, 44.01, f.body());
    check(!f.ui->hasRulerSelection(), "a click clears the highlight");
    f.drag(37.0, 37.5, f.body());
    check(f.ui->getSelectionBeatRange() == std::pair<double, double>(36.0, 40.0), "a short drag fills the cell it is in");
    f.ui->selectLoopRange(16.0, 24.0);
    check(!f.ui->isGridHighlight() && f.ui->highlightedLanes().empty(), "a new range in the ruler is the whole song's again");
}

void testAHighlightAcrossTracksSelectsWhatIsWhollyInside() {
    ClipFixture f;
    f.ui->onMouseEvent(mouse(AestraUI::NUIMouseEventType::Down, AestraUI::NUIMouseButton::Left, f.xAt(4.0), f.body()));
    f.ui->onMouseEvent(mouse(AestraUI::NUIMouseEventType::Move, AestraUI::NUIMouseButton::None, f.xAt(8.0), f.otherClip.bottom() - 4.0f));
    f.ui->onMouseEvent(mouse(AestraUI::NUIMouseEventType::Up, AestraUI::NUIMouseButton::Left, f.xAt(8.0), f.otherClip.bottom() - 4.0f));
    check(f.ui->highlightedLanes().size() == 2, "a drag down over two tracks highlights both");
    f.key(AestraUI::NUIKeyCode::Delete);
    check(std::abs(f.beatsOn(f.lane) - 28.0) < 0.01 && std::abs(f.beatsOn(f.other) - 28.0) < 0.01, "Delete empties both");
    f.paint();
    f.drag(9.0, 34.0, f.body()); // not on the clip's edge: that is a trim
    const double left = f.beatsOn(f.lane);
    check(f.ui->isGridHighlight(), "selecting the clip inside keeps the highlight");
    f.key(AestraUI::NUIKeyCode::X, AestraUI::NUIModifiers::Ctrl);
    check(f.beatsOn(f.lane) < left && std::abs(f.beatsOn(f.other) - 28.0) < 0.01, "Cut takes what is lit, on that track");
}

// Select: a right click is a menu, of whatever is under it. Draw: it deletes the clip, as in FL Studio.
void testRightClickIsAboutWhatIsUnderIt() {
    ClipFixture f;
    f.rightClick(38.0, f.body());
    check(f.ui->isContextMenuOpen() && f.ui->isGridHighlight() && f.ui->highlightedLanes() == std::vector<PlaylistLaneID>{f.lane},
          "on empty grid it lights the cell and opens the grid's menu");
    ClipFixture g;
    g.rightClick(6.0, g.body());
    check(!g.ui->isContextMenuOpen() && g.clipsOn(g.lane) == 1, "on a clip it is not the grid's menu, and the clip is still there");
    ClipFixture h;
    h.drag(4.0, 12.0, h.body());
    h.rightClick(6.0, h.body());
    check(!h.ui->isContextMenuOpen() && h.clipsOn(h.lane) == 1 && h.ui->isGridHighlight(), "the same inside a highlight, which stays lit");
    ClipFixture d;
    d.ui->setCurrentTool(PlaylistTool::Paint);
    d.rightClick(6.0, d.body());
    check(d.clipsOn(d.lane) == 0 && d.clipsOn(d.other) == 1, "with Draw a right click deletes the clip");
}

// Owner, 29 Dec 2026: with Draw the right button is the rubber while it is down, so the pointer says what it does.
void testDrawsRightButtonIsTheRubber() {
    using T = AestraUI::NUIMouseEventType;
    const auto right = AestraUI::NUIMouseButton::Right, none = AestraUI::NUIMouseButton::None;
    ClipFixture f;
    f.ui->setCurrentTool(PlaylistTool::Paint);
    f.ui->onMouseEvent(mouse(T::Down, right, f.xAt(6.0), f.body()));
    check(f.ui->isRubberShown() && f.ui->getCurrentTool() == PlaylistTool::Erase && f.clipsOn(f.lane) == 1, "held, it is the rubber");
    f.ui->onMouseEvent(mouse(T::Move, none, f.xAt(6.0), f.otherClip.bottom() - 4.0f));
    f.ui->onMouseEvent(mouse(T::Up, right, f.xAt(6.0), f.otherClip.bottom() - 4.0f));
    check(f.clipsOn(f.lane) == 0 && f.clipsOn(f.other) == 0, "a sweep takes every clip it crossed");
    check(f.ui->getCurrentTool() == PlaylistTool::Paint && f.ui->isRubberShown(), "up again it is Draw, the rubber staying a moment");
    static_cast<AestraUI::NUIComponent&>(*f.ui).onUpdate(0.5);
    check(!f.ui->isRubberShown(), "and then the pencil is back");
    f.trackManager->getCommandHistory().undo();
    check(f.clipsOn(f.lane) == 1 && f.clipsOn(f.other) == 1, "one undo brings them all back");

    ClipFixture g;
    g.ui->setCurrentTool(PlaylistTool::Paint);
    g.ui->onMouseEvent(mouse(T::Down, right, g.xAt(6.0), g.body()));
    g.key(AestraUI::NUIKeyCode::Escape);
    check(g.clipsOn(g.lane) == 1 && g.ui->getCurrentTool() == PlaylistTool::Paint, "Esc lets the clip be");
}

void testDrawMovesAClipFromItsBody() {
    ClipFixture f;
    f.ui->setCurrentTool(PlaylistTool::Paint);
    f.drag(4.0, 8.0, f.body());
    check(!f.ui->hasRulerSelection() && f.trackManager->getPlaylistModel().getLane(f.lane)->clips.front().startBeat > 0.0,
          "with Draw a drag in a clip moves it");
}

void testTheFirstCellStaysLit() {
    using T = AestraUI::NUIMouseEventType;
    for (double pressed : {5.2, 5.8}) { // either half of a cell
        ClipFixture f;
        f.ui->onMouseEvent(mouse(T::Down, AestraUI::NUIMouseButton::Left, f.xAt(pressed), f.body()));
        bool lit = true;
        double last = 0.0;
        const double drags = 6.0 / f.ui->getHorizontalZoom(); // a shorter move is still a click
        for (double beat = pressed + drags; beat < 14.0; beat += 0.1) { // right, a pixel or two at a time
            f.ui->onMouseEvent(mouse(T::Move, AestraUI::NUIMouseButton::None, f.xAt(beat), f.body()));
            const auto [from, to] = f.ui->getSelectionBeatRange();
            lit = lit && f.ui->hasRulerSelection() && from <= pressed && to >= pressed && to >= last;
            last = to;
        }
        for (double beat = 14.0; beat > 1.0; beat -= 0.1) { // back over the press, and on to the left
            f.ui->onMouseEvent(mouse(T::Move, AestraUI::NUIMouseButton::None, f.xAt(beat), f.body()));
            const auto [from, to] = f.ui->getSelectionBeatRange();
            lit = lit && f.ui->hasRulerSelection() && from <= pressed && to >= pressed;
        }
        check(lit, "from the first light on, the pressed cell stays lit and the highlight never jumps");
    }
    const auto litBy = [](double to) {
        ClipFixture f; // its own, so the second press is not a double-click
        f.drag(8.0, to, f.body());
        return f.ui->getSelectionBeatRange();
    };
    const auto right = litBy(9.0), left = litBy(7.0);
    check(std::abs(right.first - 8.0) < 0.01 && right.second > 8.5 && left.first < 7.5 && std::abs(left.second - 8.0) < 0.01, "pressed on a line: the side it is dragged to, never both");
}

void testCtrlDragSelectsWithDraw() {
    using T = AestraUI::NUIMouseEventType;
    const auto left = AestraUI::NUIMouseButton::Left, none = AestraUI::NUIMouseButton::None;
    const auto ctrl = AestraUI::NUIModifiers::Ctrl;
    ClipFixture f;
    f.ui->setCurrentTool(PlaylistTool::Paint);
    const float endY = f.otherClip.bottom() - 4.0f;
    f.ui->onMouseEvent(mouse(T::Down, left, f.xAt(4.0), f.body(), ctrl));
    f.ui->onMouseEvent(mouse(T::Move, none, f.xAt(10.0), endY, ctrl));
    f.ui->onMouseEvent(mouse(T::Up, left, f.xAt(10.0), endY, ctrl));
    check(f.ui->clipSelection().size() == 2, "with Draw, Ctrl+drag takes the clips the box touches, also when it starts on one");
    check(!f.ui->hasRulerSelection() && f.trackManager->getPlaylistModel().getLane(f.lane)->clips.front().startBeat == 0.0,
          "it lights no grid and moves nothing");
    f.ui->onMouseEvent(mouse(T::Down, left, f.xAt(6.0), f.body(), ctrl));
    f.ui->onMouseEvent(mouse(T::Up, left, f.xAt(6.0), f.body(), ctrl));
    check(f.ui->clipSelection().size() == 1, "Ctrl+click takes one out");
    f.ui->onMouseEvent(mouse(T::Down, left, f.xAt(6.0), f.body(), ctrl));
    f.ui->onMouseEvent(mouse(T::Up, left, f.xAt(6.0), f.body(), ctrl));
    check(f.ui->clipSelection().size() == 2, "and puts it back");
    f.drag(6.0, 14.0, f.body());
    auto& playlist = f.trackManager->getPlaylistModel();
    check(playlist.getLane(f.lane)->clips.front().startBeat > 0.0 && playlist.getLane(f.other)->clips.front().startBeat > 0.0,
          "dragging one of them moves them both");
}

void testTheHighlightLeavesClipsTheirColour() {
    struct Seen : Aestra::Testing::NullRenderer {
        AestraUI::NUIColor lit;
        std::vector<AestraUI::NUIRect> fills;
        void fillRect(const AestraUI::NUIRect& r, const AestraUI::NUIColor& c) override {
            if (c.r == lit.r && c.g == lit.g && c.b == lit.b && c.a == lit.a) fills.push_back(r);
        }
        bool covers(float x, float y) const {
            for (const auto& r : fills)
                if (r.contains({x, y})) return true;
            return false;
        }
    };
    ClipFixture f;
    f.drag(28.0, 40.0, f.body()); // over the clip's end and the empty grid after it
    Seen seen;
    seen.lit = AestraUI::NUIThemeManager::getInstance().getColor("selected");
    static_cast<AestraUI::NUIComponent&>(*f.ui).onRender(seen);
    check(f.ui->isGridHighlight() && seen.covers(f.xAt(37.0), f.body()), "the empty grid is filled, at full strength");
    check(!seen.covers(f.xAt(30.0), f.body()), "nothing is painted over the clip");
}

void testEscEndsAHighlightDrag() {
    using T = AestraUI::NUIMouseEventType;
    ClipFixture f;
    f.ui->onMouseEvent(mouse(T::Down, AestraUI::NUIMouseButton::Left, f.xAt(4.0), f.body()));
    f.ui->onMouseEvent(mouse(T::Move, AestraUI::NUIMouseButton::None, f.xAt(8.0), f.body()));
    check(f.ui->hasRulerSelection(), "the highlight shows while dragging");
    f.key(AestraUI::NUIKeyCode::Escape);
    f.ui->onMouseEvent(mouse(T::Move, AestraUI::NUIMouseButton::None, f.xAt(10.0), f.body()));
    f.ui->onMouseEvent(mouse(T::Up, AestraUI::NUIMouseButton::Left, f.xAt(10.0), f.body()));
    check(!f.ui->hasRulerSelection() && !f.ui->isMarqueeActive(), "Esc drops it, and it stays gone");
}

// Ctrl+click in the ruler puts a highlight back as it was: on its own track, or Delete would clear the time on all of them.
void testACtrlClickInTheRulerKeepsTheTracks() {
    using T = AestraUI::NUIMouseEventType;
    for (const auto button : {AestraUI::NUIMouseButton::Left, AestraUI::NUIMouseButton::Right}) {
        const std::string how = button == AestraUI::NUIMouseButton::Left ? "Ctrl+click" : "right click";
        const auto mods = button == AestraUI::NUIMouseButton::Left ? AestraUI::NUIModifiers::Ctrl : AestraUI::NUIModifiers::None;
        ClipFixture f;
        f.drag(4.0, 8.0, f.body());
        check(f.ui->highlightedLanes().size() == 1, "one track is highlighted (so the next checks are not vacuous)");
        const float ruler = kTimelineRulerTop + 6.0f;
        f.ui->onMouseEvent(mouse(T::Down, button, f.xAt(6.0), ruler, mods));
        f.ui->onMouseEvent(mouse(T::Up, button, f.xAt(6.0), ruler, mods));
        check(f.ui->isGridHighlight() && f.ui->highlightedLanes() == std::vector<PlaylistLaneID>{f.lane}, how + " in the ruler leaves it on that track");
        f.key(AestraUI::NUIKeyCode::Delete);
        check(f.beatsOn(f.lane) == 28.0 && f.beatsOn(f.other) == 32.0, how + ", then Delete: the other track is not touched");
    }
}

void testADragStraightDownHighlightsOneCell() {
    using T = AestraUI::NUIMouseEventType;
    ClipFixture f;
    const auto none = AestraUI::NUIMouseButton::None;
    f.ui->onMouseEvent(mouse(T::Down, AestraUI::NUIMouseButton::Left, f.xAt(37.0), f.body()));
    f.ui->onMouseEvent(mouse(T::Move, none, f.xAt(37.0), f.otherClip.bottom() - 4.0f));
    f.ui->onMouseEvent(mouse(T::Up, AestraUI::NUIMouseButton::Left, f.xAt(37.0), f.otherClip.bottom() - 4.0f));
    check(f.ui->isGridHighlight() && f.ui->highlightedLanes().size() == 2, "straight down the grid: one cell on both tracks");
}

void testTheRubberAndTheOtherButton() {
    using T = AestraUI::NUIMouseEventType;
    const auto right = AestraUI::NUIMouseButton::Right, left = AestraUI::NUIMouseButton::Left;
    ClipFixture f;
    f.ui->setCurrentTool(PlaylistTool::Paint);
    f.ui->onMouseEvent(mouse(T::Down, right, f.xAt(6.0), f.body()));
    f.ui->onWindowMouseReleased(0.0f, 0.0f, left);
    check(f.clipsOn(f.lane) == 1 && f.ui->getCurrentTool() == PlaylistTool::Erase, "the left button coming up does not end the rubber");
    f.ui->onWindowMouseReleased(0.0f, 0.0f, right); // over a panel: only the window hears it
    check(f.clipsOn(f.lane) == 0 && f.ui->getCurrentTool() == PlaylistTool::Paint, "its own button does, wherever it is let go");

    ClipFixture g;
    g.ui->setCurrentTool(PlaylistTool::Paint);
    g.ui->onMouseEvent(mouse(T::Down, right, g.xAt(6.0), g.body()));
    g.ui->setCurrentTool(PlaylistTool::Select);
    check(!g.ui->isRubberShown() && g.clipsOn(g.lane) == 1, "another tool in the middle of it: no rubber is left under the pointer");

    ClipFixture h; // from an empty cell that is highlighted, onto a clip
    h.drag(33.0, 40.0, h.body());
    h.ui->setCurrentTool(PlaylistTool::Paint);
    h.ui->onMouseEvent(mouse(T::Down, right, h.xAt(35.0), h.body()));
    check(h.ui->getCurrentTool() == PlaylistTool::Erase, "the rubber starts inside a highlight too");
    h.ui->onMouseEvent(mouse(T::Move, AestraUI::NUIMouseButton::None, h.xAt(30.0), h.body()));
    h.ui->onMouseEvent(mouse(T::Up, right, h.xAt(30.0), h.body()));
    check(h.clipsOn(h.lane) == 0, "and takes the clip it reaches");
}

void testEscEndsDrawsBox() {
    using T = AestraUI::NUIMouseEventType;
    const auto left = AestraUI::NUIMouseButton::Left, none = AestraUI::NUIMouseButton::None;
    const auto ctrl = AestraUI::NUIModifiers::Ctrl;
    ClipFixture f;
    f.makeRulerZone();
    f.key(AestraUI::NUIKeyCode::Escape);
    check(f.ui->isLoopEnabled() && !f.ui->hasRulerSelection(), "only the loop is left (so the next check is not vacuous)");
    f.ui->setCurrentTool(PlaylistTool::Paint);
    const float endY = f.otherClip.bottom() - 4.0f;
    f.ui->onMouseEvent(mouse(T::Down, left, f.xAt(4.0), f.body(), ctrl));
    f.ui->onMouseEvent(mouse(T::Move, none, f.xAt(10.0), endY, ctrl));
    f.key(AestraUI::NUIKeyCode::Escape);
    check(f.ui->isLoopEnabled() && !f.ui->isMarqueeActive(), "Esc ends the box and leaves the loop");
    f.ui->onMouseEvent(mouse(T::Move, none, f.xAt(12.0), endY, ctrl));
    f.ui->onMouseEvent(mouse(T::Up, left, f.xAt(12.0), endY, ctrl));
    check(f.ui->clipSelection().empty(), "and letting go selects nothing");
}

void testEraseChosenWhileTheRubberIsHeld() {
    using T = AestraUI::NUIMouseEventType;
    const auto right = AestraUI::NUIMouseButton::Right;
    ClipFixture f;
    f.ui->setCurrentTool(PlaylistTool::Paint);
    f.ui->onMouseEvent(mouse(T::Down, right, f.xAt(6.0), f.body()));
    f.ui->setCurrentTool(PlaylistTool::Erase);
    f.ui->onMouseEvent(mouse(T::Up, right, f.xAt(6.0), f.body()));
    check(f.ui->getCurrentTool() == PlaylistTool::Erase, "Erase picked during the rubber stays picked");
}

void testTimeEditsAreHeardWhilePlaying() {
    ClipFixture f;
    f.trackManager->play();
    auto& engine = f.trackManager->getPatternPlaybackEngine();
    check(engine.getActiveInstanceCount() == 2, "both clips are scheduled (so the next check is not vacuous)");
    f.drag(0.5, 31.8, f.body()); // clear of the clip's edges, which would trim it
    f.key(AestraUI::NUIKeyCode::Delete);
    check(f.clipsOn(f.lane) == 0, "the whole clip is cleared (so the next check is not vacuous)");
    check(engine.getActiveInstanceCount() == 1, "a clip cleared while playing is not scheduled any more");
    f.trackManager->stop();
}

// The menu's Delete time drops the highlight like the keys do: Shift+Delete after it must not take what closed up.
void testDeleteTimeInTheMenuDropsTheHighlight() {
    ClipFixture f;
    f.ui->selectLoopRange(4.0, 8.0);
    f.rightClick(6.0, kTimelineRulerTop + 6.0f);
    std::function<void()> deleteTime;
    for (const auto& child : f.ui->getChildren())
        if (const auto* menu = dynamic_cast<const AestraUI::NUIContextMenu*>(child.get()))
            for (const auto& item : menu->getItems())
                if (item->getText().rfind("Delete time", 0) == 0) deleteTime = item->getOnClick();
    check(deleteTime != nullptr, "the ruler's menu has Delete time");
    if (!deleteTime) return;
    deleteTime();
    check(std::abs(f.songEnd() - 28.0) < 0.01, "it takes the four beats out");
    check(!f.ui->hasRulerSelection(), "and the highlight goes with them");
    f.key(AestraUI::NUIKeyCode::Delete, AestraUI::NUIModifiers::Shift);
    check(std::abs(f.songEnd() - 28.0) < 0.01, "so Shift+Delete after it takes nothing more");
}

/// One frame, as the window runs it.
void frame(Fixture& f) { static_cast<AestraUI::NUIComponent&>(*f.ui).onUpdate(0.016); }

// Owner, 29 Dec 2026: the overview still showed a selection after a new clip was made and clicked.
void testTheOverviewLetsGoOfASelectionBox() {
    ClipFixture f;
    using T = AestraUI::NUIMouseEventType;
    const auto left = AestraUI::NUIMouseButton::Left;
    f.ui->setCurrentTool(PlaylistTool::Paint);
    f.ui->onMouseEvent(mouse(T::Down, left, f.xAt(36.0), f.body(), AestraUI::NUIModifiers::Ctrl));
    f.ui->onMouseEvent(mouse(T::Move, AestraUI::NUIMouseButton::None, f.xAt(44.0), f.body()));
    frame(f); // a frame while it is open
    check(f.ui->minimapShowsSelection(), "an open selection box shows in the overview (so the next check is not vacuous)");
    f.ui->onMouseEvent(mouse(T::Up, left, f.xAt(44.0), f.body()));
    frame(f);
    check(!f.ui->minimapShowsSelection(), "and is gone from it with the box");

    f.ui->setCurrentTool(PlaylistTool::Select);
    f.drag(36.0, 40.0, f.body());
    frame(f);
    check(f.ui->minimapShowsSelection(), "a highlight shows in the overview");
    f.ui->onMouseEvent(mouse(T::Down, left, f.xAt(6.0), f.body())); // a click on a clip
    f.ui->onMouseEvent(mouse(T::Up, left, f.xAt(6.0), f.body()));
    frame(f);
    check(!f.ui->hasRulerSelection() && !f.ui->minimapShowsSelection(), "and leaves both when a clip is clicked");
}

// Another window took the focus in the middle of a highlight: the next box, with another tool, is only a box.
void testAHighlightCutShortLeavesNothingBehind() {
    ClipFixture f;
    using T = AestraUI::NUIMouseEventType;
    const auto left = AestraUI::NUIMouseButton::Left;
    f.ui->onMouseEvent(mouse(T::Down, left, f.xAt(4.0), f.body()));
    f.ui->onMouseEvent(mouse(T::Move, AestraUI::NUIMouseButton::None, f.xAt(6.0), f.body()));
    f.ui->onMouseEvent(mouse(T::Move, AestraUI::NUIMouseButton::None, f.xAt(8.0), f.body()));
    check(f.ui->isGridHighlight(), "a highlight is being dragged (so the next checks are not vacuous)");
    auto lost = mouse(T::Up, left, f.xAt(8.0), f.body());
    lost.synthetic = true;
    f.ui->onMouseEvent(lost);
    check(!f.ui->isGridHighlight() && !f.ui->isMarqueeActive(), "losing the focus ends it");
    f.ui->setCurrentTool(PlaylistTool::MultiSelect);
    f.ui->onMouseEvent(mouse(T::Down, left, f.xAt(36.0), f.body()));
    f.ui->onMouseEvent(mouse(T::Move, AestraUI::NUIMouseButton::None, f.xAt(44.0), f.body()));
    check(f.ui->isMarqueeActive() && !f.ui->isGridHighlight(), "and the next selection box highlights nothing");
    f.ui->onMouseEvent(mouse(T::Up, left, f.xAt(44.0), f.body()));
}

// Owner, 29 Dec 2026: start an idea on the timeline, without going through the Arsenal first.
void testADoubleClickOnEmptyGridAsksForAPattern() {
    struct Ask {
        PlaylistLaneID lane;
        double start, length;
    };
    const auto fixture = [](std::vector<Ask>& asked) {
        auto f = std::make_unique<ClipFixture>();
        f->ui->setOnNewPattern([&asked](PlaylistLaneID lane, double start, double length) { asked.push_back({lane, start, length}); });
        return f;
    };
    const auto click = [](ClipFixture& f, double beat, float y, AestraUI::NUIModifiers mods = AestraUI::NUIModifiers::None) {
        f.ui->onMouseEvent(mouse(AestraUI::NUIMouseEventType::Down, AestraUI::NUIMouseButton::Left, f.xAt(beat), y, mods));
        f.ui->onMouseEvent(mouse(AestraUI::NUIMouseEventType::Up, AestraUI::NUIMouseButton::Left, f.xAt(beat), y, mods));
    };
    const auto is = [](const std::vector<Ask>& asked, PlaylistLaneID lane, double start, double length) {
        return asked.size() == 1 && asked[0].lane == lane && std::abs(asked[0].start - start) < 0.01 && std::abs(asked[0].length - length) < 0.01;
    };
    {
        std::vector<Ask> asked;
        const auto f = fixture(asked);
        click(*f, 37.5, f->body());
        check(asked.empty(), "one click makes nothing");
        click(*f, 37.5, f->body());
        check(is(asked, f->lane, 36.0, 4.0), "a double-click makes the bar that was clicked, on that track");
        check(!f->ui->isMarqueeActive(), "and starts no selection box");
    }
    {
        std::vector<Ask> asked;
        const auto f = fixture(asked);
        f->drag(36.1, 43.9, f->body());
        const auto [from, to] = f->ui->getSelectionBeatRange();
        check(f->ui->isGridHighlight() && to - from > 4.5, "more than a bar is lit (so the next check is not vacuous)");
        click(*f, 41.0, f->body());
        click(*f, 41.0, f->body());
        check(is(asked, f->lane, from, to - from), "inside a highlight it is the size of the highlight");
        asked.clear();
        f->drag(36.1, 43.9, f->body());
        const float otherY = f->otherClip.y + f->otherClip.height * 0.7f;
        click(*f, 41.0, otherY);
        click(*f, 41.0, otherY);
        check(is(asked, f->other, 40.0, 4.0), "on a track that is not lit it is a bar");
    }
    {
        std::vector<Ask> asked;
        const auto f = fixture(asked);
        auto& playlist = f->trackManager->getPlaylistModel();
        playlist.addClipFromPattern(f->lane, playlist.getLane(f->lane)->clips[0].patternId, 34.0, 1.0);
        f->ui->refreshTracks();
        f->paint();
        click(*f, 33.0, f->body());
        click(*f, 33.0, f->body());
        check(is(asked, f->lane, 32.0, 2.0), "it stops where the next clip starts, never on top of it");
    }
    {
        std::vector<Ask> asked;
        const auto f = fixture(asked);
        click(*f, 37.5, f->body(), AestraUI::NUIModifiers::Shift);
        click(*f, 37.5, f->body(), AestraUI::NUIModifiers::Shift);
        click(*f, 8.0, f->body());
        click(*f, 8.0, f->body());
        check(asked.empty(), "Shift, and a double-click on a clip, make no pattern");
        f->ui->setCurrentTool(PlaylistTool::Erase);
        click(*f, 37.5, f->body());
        click(*f, 37.5, f->body());
        check(asked.empty(), "nor does another tool");
    }
}

} // namespace

int main() {
    testADoubleClickOnEmptyGridAsksForAPattern();
    testEscEndsDrawsBox();
    testEraseChosenWhileTheRubberIsHeld();
    testTimeEditsAreHeardWhilePlaying();
    testDeleteTimeInTheMenuDropsTheHighlight();
    testACtrlClickInTheRulerKeepsTheTracks();
    testADragStraightDownHighlightsOneCell();
    testTheRubberAndTheOtherButton();
    testTheOverviewLetsGoOfASelectionBox();
    testAHighlightCutShortLeavesNothingBehind();
    testADragInAClipHighlightsTimeAndShiftDeleteTakesIt();
    testDeleteOnAHighlightLeavesAGap();
    testAHeaderDragStillMovesTheClip();
    testAGridHighlightLeavesTheLoopAlone();
    testAHighlightAcrossTracksSelectsWhatIsWhollyInside();
    testRightClickIsAboutWhatIsUnderIt();
    testDrawMovesAClipFromItsBody();
    testDrawsRightButtonIsTheRubber();
    testTheFirstCellStaysLit();
    testCtrlDragSelectsWithDraw();
    testTheHighlightLeavesClipsTheirColour();
    testEscEndsAHighlightDrag();
    testOnlyARightClickClearsTheLoop();
    testCutAndPasteAStretch();
    testClickOnEmptyGridClearsTheRulerZone();
    testModifiedPressKeepsTheZone();
    testOtherToolsDoNotStartTheGridMarquee();
    testSelectIsTheDefaultAndDrawFallsBackToTheBandWhenItHasNothingToStamp();
    testThePencilDrawsTheOpenPatternFromItsFirstClick();
    testLoopEndsAreGrabbedInTheirLane();
    testEscClearsALoneRulerZone();
    testTheHighlightGivesWayToWhatIsSelectedNext();
    testDeleteTakesEverySelectedTrack();
    testTimelineFollowsTracksMadeElsewhere();
    testBarMovesTheLoop();
    testARowNeverUnclipsTheRuler();
    testShiftClickTakesARangeOfTracks();
    testAnOpenedAutomationLaneIsOnScreen();
    testRightClickInTheSelectionKeepsIt();
    if (g_failures == 0) {
        std::cout << "Timeline grid selection tests passed\n";
        return 0;
    }
    std::cout << g_failures << " timeline grid selection test(s) failed\n";
    return 1;
}

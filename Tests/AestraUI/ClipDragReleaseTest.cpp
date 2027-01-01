// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// A clip-drag release that changed nothing must do nothing.
//
// Owner report (2026-09-23, live): grabbing a pattern clip during playback and
// letting go, without moving it, was "late" and "plays the midi as if I did a
// cut, when I did nothing". The session log showed every release rebuilding all
// 50 track rows and rescheduling all 11 MIDI instances. The reschedule clears the
// scheduler, which drops sounding notes' gates and queued note-offs, and re-queues
// from the UI's lagging playhead.
//
// A release now takes that path only if the clip actually landed somewhere new.
// "Nothing" includes dragging away and back: the model moves live during the
// drag, so the end state is what counts, not whether the pointer moved.
//
// Observables: TrackManager's reschedule counter, the lane component's identity
// (refreshTracks() rebuilds every row), and the undo stack.

#include "../Support/NullRenderer.h"
#include "MixerChannel.h"
#include "NUIComponent.h"
#include "PatternManager.h"
#include "PlaylistModel.h"
#include "TrackManager.h"
#include "TrackManagerUI.h"
#include "TrackManagerUIMath.h"
#include "NUIThemeSystem.h"
#include "TrackUIComponent.h"

#include <algorithm>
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

std::shared_ptr<TrackUIComponent> findLane(const AestraUI::NUIComponent& node) {
    for (const auto& child : node.getChildren()) {
        if (auto lane = std::dynamic_pointer_cast<TrackUIComponent>(child)) {
            return lane;
        }
        if (child) {
            if (auto nested = findLane(*child)) {
                return nested;
            }
        }
    }
    return nullptr;
}

/** @brief A playing timeline with one MIDI clip on one lane, under a real TrackManagerUI. */
struct Fixture {
    std::shared_ptr<TrackManager> trackManager;
    std::shared_ptr<AestraUI::NUIComponent> root;
    std::shared_ptr<TrackManagerUI> manager;
    std::shared_ptr<TrackUIComponent> lane;
    PlaylistLaneID laneId;
    ClipInstanceID clipId;

    bool build() {
        trackManager = std::make_shared<TrackManager>();
        trackManager->setCommandSink([](const AudioQueueCommand&) { return true; });
        auto& patterns = trackManager->getPatternManager();
        auto& playlist = trackManager->getPlaylistModel();

        const PatternID patternId = patterns.createMidiPattern("Drag", 4.0, MidiPayload{});
        laneId = playlist.createLane("Drag Lane");
        clipId = playlist.addClipFromPattern(laneId, patternId, 0.0, 4.0);
        if (!clipId.isValid()) {
            check(false, "fixture could not place a clip");
            return false;
        }

        manager = std::make_shared<TrackManagerUI>(trackManager);
        manager->setBounds(AestraUI::NUIRect(0.0f, 0.0f, 1400.0f, 600.0f));
        root = std::make_shared<AestraUI::NUIComponent>();
        root->setBounds(AestraUI::NUIRect(0.0f, 0.0f, 1400.0f, 600.0f));
        root->addChild(manager);
        manager->refreshTracks();
        lane = findLane(*manager);
        if (!lane) {
            check(false, "TrackManagerUI built no lane component");
            return false;
        }

        // Reschedules only happen while the timeline plays.
        trackManager->play();
        if (!trackManager->isPlaying()) {
            check(false, "the timeline did not start playing");
            return false;
        }
        return true;
    }

    AestraUI::NUIPoint grabPoint() const {
        const auto b = lane->getBounds();
        return AestraUI::NUIPoint(b.x + b.width * 0.5f, b.y + b.height * 0.5f);
    }
    double clipStart() const { return trackManager->getPlaylistModel().getClip(clipId)->startBeat; }
    size_t undoDepth() const { return trackManager->getCommandHistory().getUndoStack().size(); }
};

void expectNothingHappened(Fixture& f, uint64_t reschedulesBefore, size_t undoBefore,
                           const std::shared_ptr<TrackUIComponent>& laneBefore, const std::string& gesture) {
    check(f.trackManager->getTimelineRescheduleCount() == reschedulesBefore,
          gesture + ": playing MIDI was not rescheduled (no cut, no late re-entry)");
    check(findLane(*f.manager) == laneBefore, gesture + ": the track rows were not rebuilt");
    check(f.undoDepth() == undoBefore, gesture + ": no undo step for a move that did not happen");
    check(f.clipStart() == 0.0, gesture + ": the clip is where it started");
}

// The report itself: press on a clip and let go.
void testClickReleaseIsANoOp() {
    Fixture f;
    if (!f.build()) {
        return;
    }
    const uint64_t reschedules = f.trackManager->getTimelineRescheduleCount();
    const size_t undo = f.undoDepth();
    const auto laneBefore = findLane(*f.manager);

    f.manager->startInstantClipDrag(f.lane.get(), f.clipId, f.grabPoint());
    f.manager->finishInstantClipDrag();

    expectNothingHappened(f, reschedules, undo, laneBefore, "click-release");
}

// The drag moves the model live, so away-and-back must still count as nothing.
void testDragAwayAndBackIsANoOp() {
    Fixture f;
    if (!f.build()) {
        return;
    }
    const uint64_t reschedules = f.trackManager->getTimelineRescheduleCount();
    const size_t undo = f.undoDepth();
    const auto laneBefore = findLane(*f.manager);

    f.manager->startInstantClipDrag(f.lane.get(), f.clipId, f.grabPoint());
    // What updateInstantClipDrag does per motion event.
    f.trackManager->getPlaylistModel().moveClip(f.clipId, 8.0, f.laneId);
    f.trackManager->getPlaylistModel().moveClip(f.clipId, 0.0, f.laneId);
    f.manager->finishInstantClipDrag();

    expectNothingHappened(f, reschedules, undo, laneBefore, "drag away and back");
}

// A real move must still reschedule, or the MIDI keeps playing from the old spot.
// This also proves the observables can see a reschedule and a rebuild at all.
void testRealMoveStillReschedules() {
    Fixture f;
    if (!f.build()) {
        return;
    }
    const uint64_t reschedules = f.trackManager->getTimelineRescheduleCount();
    const size_t undo = f.undoDepth();
    const auto laneBefore = findLane(*f.manager);

    f.manager->startInstantClipDrag(f.lane.get(), f.clipId, f.grabPoint());
    f.trackManager->getPlaylistModel().moveClip(f.clipId, 8.0, f.laneId);
    f.manager->finishInstantClipDrag();

    check(f.clipStart() == 8.0, "real move: the clip landed at beat 8");
    check(f.trackManager->getTimelineRescheduleCount() == reschedules + 1,
          "real move: playing MIDI is rescheduled so it plays from the new position");
    check(f.undoDepth() == undo + 1, "real move: one undo step");
    check(findLane(*f.manager) != laneBefore, "real move: the rows are rebuilt (the observable works)");
}


// Bug three: dragging a clip into empty space below the tracks creates a new track.
void testDragClipToEmptyAreaCreatesNewTrack() {
    Fixture f;
    if (!f.build()) {
        return;
    }
    auto& playlist = f.trackManager->getPlaylistModel();
    const PlaylistLaneID originalLane = f.laneId;
    const size_t lanesBefore = playlist.getLaneCount();
    const size_t undo = f.undoDepth();
    const float gridBottom = f.manager->getBounds().bottom();

    // Release in empty grid space below the last track row.
    const auto b = f.lane->getBounds();
    const AestraUI::NUIPoint release(b.x + b.width * 0.5f, gridBottom - 8.0f);

    f.manager->startInstantClipDrag(f.lane.get(), f.clipId, f.grabPoint());
    // production dispatch: a real release event through onMouseEvent
    AestraUI::NUIMouseEvent rel; rel.type = AestraUI::NUIMouseEventType::Up; rel.released = true; rel.button = AestraUI::NUIMouseButton::Left; rel.position = release;
    f.manager->onMouseEvent(rel);

    check(playlist.getLaneCount() == lanesBefore + 1, "empty-area drop: a new track is created");
    check(playlist.findClipLane(f.clipId) != originalLane, "empty-area drop: the clip moved off its original lane");
    check(playlist.findClipLane(f.clipId) != PlaylistLaneID{}, "empty-area drop: the clip is on a real lane");
    check(f.undoDepth() == undo + 1, "empty-area drop: one undo step");

    const PlaylistLaneID newLane = playlist.findClipLane(f.clipId);
    f.trackManager->getCommandHistory().undo();
    check(playlist.getLaneCount() == lanesBefore, "undo removes the created track");
    check(playlist.findClipLane(f.clipId) == originalLane, "undo restores the clip to its original lane");
    (void)newLane;
}

// ---- Mute tool (owner, 2026-10-20): one clip goes quiet, its track and its neighbours do not. -------------------------

// Muting one pattern clip: that clip only, one named undo step, playback refreshed while playing, fully undoable.
void testMutingOneClipLeavesTheTrackAndNeighboursAlone() {
    Fixture f;
    if (!f.build()) {
        return;
    }
    auto& playlist = f.trackManager->getPlaylistModel();
    const PatternID other = f.trackManager->getPatternManager().createMidiPattern("Other", 4.0, MidiPayload{});
    const ClipInstanceID neighbour = playlist.addClipFromPattern(f.laneId, other, 8.0, 4.0);
    check(neighbour.isValid(), "a second clip on the same track");

    check(!f.manager->isClipMuted(f.clipId), "a new clip is not muted");
    const uint64_t reschedules = f.trackManager->getTimelineRescheduleCount();
    const size_t undo = f.undoDepth();

    check(f.manager->toggleClipMute(f.clipId) == true, "toggle mutes it and says so");
    check(f.manager->isClipMuted(f.clipId), "the clip is muted");
    check(!f.manager->isClipMuted(neighbour), "the neighbour on the same track is not");
    check(!playlist.getLane(f.laneId)->muted, "the track is not muted: only the clip is");
    check(f.undoDepth() == undo + 1, "one undo step");
    check(f.trackManager->getTimelineRescheduleCount() > reschedules, "playing MIDI is refreshed so the muted clip goes quiet at once");
    check(f.trackManager->getCommandHistory().getUndoStack().back()->getName() == "Mute Clip", "the history says what happened");

    check(f.manager->toggleClipMute(f.clipId) == false, "a second toggle unmutes");
    check(f.trackManager->getCommandHistory().getUndoStack().back()->getName() == "Unmute Clip", "and says so");

    f.trackManager->getCommandHistory().undo();
    check(f.manager->isClipMuted(f.clipId), "undo of the unmute: muted again");
    f.trackManager->getCommandHistory().undo();
    check(!f.manager->isClipMuted(f.clipId), "undo of the mute: audible again");
}

// A sweep sets every clip to one state: asking for the state a clip is already in changes nothing and costs no undo step.
void testSettingTheStateItAlreadyHasIsNotAChange() {
    Fixture f;
    if (!f.build()) {
        return;
    }
    const size_t undo = f.undoDepth();
    check(f.manager->toggleClipMute(f.clipId, true) == true, "set muted");
    check(f.undoDepth() == undo + 1, "one step");
    check(f.manager->toggleClipMute(f.clipId, true) == true, "set muted again");
    check(f.undoDepth() == undo + 1, "no second step for the state it already had");
    check(f.manager->toggleClipMute(ClipInstanceID{}) == false, "no clip, nothing happens");
}

// Placing with Draw: the clip starts in the grid cell the pointer is in, not on the nearest line. Rounding put one placed
// in the right half of a cell on the NEXT cell (the same bug the piano roll had).
void testDrawPlacesInTheCellThePointerIsIn() {
    Fixture f;
    if (!f.build()) {
        return;
    }
    f.manager->setSnapSetting(AestraUI::SnapGrid::Beat);
    f.manager->selectClips({f.clipId}, TrackSelectionIntent::Replace);
    f.manager->copySelectedClip(); // something to stamp
    check(f.manager->canPaintClip(), "a copied clip is something to stamp");

    auto& playlist = f.trackManager->getPlaylistModel();
    const auto startsOf = [&]() {
        std::vector<double> starts;
        for (const auto& clip : playlist.getLane(f.laneId)->clips) starts.push_back(clip.startBeat);
        return starts;
    };
    const auto placedAt = [&](double beat) {
        const size_t before = startsOf().size();
        f.manager->onPaintClip(f.lane.get(), beat);
        const auto after = startsOf();
        return after.size() == before + 1 ? after.back() : -1.0;
    };
    check(placedAt(6.2) == 6.0, "6.2 is in the cell that starts at 6");
    check(placedAt(7.9) == 7.0, "7.9 is still in the cell that starts at 7, not the next one (the reported bug)");
    check(placedAt(9.0) == 9.0, "exactly on a line is that line's cell");
    check(placedAt(11.0 - 1e-12) == 11.0, "a pointer a hair under a line (floating point) stays in that line's cell");
    f.manager->setSnapSetting(AestraUI::SnapGrid::None);
    check(placedAt(13.37) == 13.37, "snap off places exactly where the pointer is");
}

// Dropping a pattern from the browser places it the same way: in the cell the pointer is over, and the preview agrees.
void testDropPlacesInTheCellThePointerIsOver() {
    Fixture f;
    if (!f.build()) {
        return;
    }
    f.manager->setSnapSetting(AestraUI::SnapGrid::Beat);
    auto& playlist = f.trackManager->getPlaylistModel();
    const PatternID dropped = f.trackManager->getPatternManager().createMidiPattern("Dropped", 2.0, MidiPayload{});

    const float controls = AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth;
    const float gridX = f.manager->getBounds().x + controls + kTimelineGridInsetX;
    const float y = f.lane->getBounds().y + f.lane->getBounds().height * 0.5f;
    const float zoom = f.manager->getHorizontalZoom();

    const auto dropAt = [&](double beat) {
        AestraUI::DragData data;
        data.type = AestraUI::DragDataType::Pattern;
        data.displayName = "Dropped";
        data.customData = dropped;
        const AestraUI::NUIPoint at(gridX + static_cast<float>(beat) * zoom, y);
        f.manager->onDragOver(data, at); // the preview first, as a real drag does
        const size_t before = playlist.getLane(f.laneId)->clips.size();
        const auto result = f.manager->onDrop(data, at);
        const auto& clips = playlist.getLane(f.laneId)->clips;
        return result.accepted && clips.size() == before + 1 ? clips.back().startBeat : -1.0;
    };
    check(dropAt(6.2) == 6.0, "a drop at 6.2 lands in the cell that starts at 6");
    check(dropAt(8.9) == 8.0, "a drop at 8.9 stays in the cell that starts at 8 (it used to land on 9)");
}

// One Duplicate key everywhere: Ctrl+D on a selected clip, for a single clip and for a multi-selection. Ctrl+B was the
// timeline's and the Arsenal grid's old spelling; it is gone.
void testCtrlDDuplicatesTheSelectionAndCtrlBDoesNot() {
    Fixture f;
    if (!f.build()) {
        return;
    }
    auto& playlist = f.trackManager->getPlaylistModel();
    const auto clipCount = [&]() { return playlist.getLane(f.laneId)->clips.size(); };
    const auto press = [&](AestraUI::NUIKeyCode code) {
        AestraUI::NUIKeyEvent e;
        e.keyCode = code;
        e.pressed = true;
        e.modifiers = AestraUI::NUIModifiers::Ctrl;
        return f.manager->onKeyEvent(e);
    };
    f.manager->selectClips({f.clipId}, TrackSelectionIntent::Replace);
    const size_t before = clipCount();

    check(!press(AestraUI::NUIKeyCode::B) && clipCount() == before, "Ctrl+B no longer duplicates");
    check(press(AestraUI::NUIKeyCode::D), "Ctrl+D is handled");
    check(clipCount() == before + 1, "and the selected clip is duplicated");
    // The clone is the selection, so pressing again continues the phrase (it did not: the clone's id was read before
    // the command ran, came back invalid, and nothing stayed selected).
    check(press(AestraUI::NUIKeyCode::D), "Ctrl+D again is handled: the clone is selected");
    check(clipCount() == before + 2, "and appends another copy after it");
    std::vector<double> starts;
    for (const auto& clip : playlist.getLane(f.laneId)->clips) starts.push_back(clip.startBeat);
    std::sort(starts.begin(), starts.end());
    check(starts.size() == 3 && starts[0] == 0.0 && starts[1] == 4.0 && starts[2] == 8.0, "the phrase is 0, 4, 8: each copy starts where the last ends");
}

// Revealing a lane (what a finished recording does) moves the view only when the lane is out of sight, and by the least
// that brings it in. It used to put the lane at the top of the screen every time.
void testRevealingALaneDoesNotThrowTheViewAround() {
    Fixture f;
    if (!f.build()) {
        return;
    }
    auto& playlist = f.trackManager->getPlaylistModel();
    std::vector<PlaylistLaneID> lanes{f.laneId};
    for (int i = 0; i < 29; ++i) lanes.push_back(playlist.createLane("Lane " + std::to_string(i)));
    f.manager->refreshTracks();
    f.manager->setVerticalScroll(0.0f);

    f.manager->revealLane(lanes[1]); // already on screen
    check(f.manager->getVerticalScroll() == 0.0f, "a lane that is already visible does not move the view");

    const float before = f.manager->getVerticalScroll();
    f.manager->revealLane(lanes[25]); // far below the fold
    const float after = f.manager->getVerticalScroll();
    check(after > before, "a lane below the screen scrolls down to it");
    f.manager->setVerticalScroll(after);
    f.manager->revealLane(lanes[25]);
    check(f.manager->getVerticalScroll() == after, "and revealing it again changes nothing");
    // It arrives at the bottom edge (the least movement), not at the top of the screen.
    f.manager->setVerticalScroll(0.0f);
    f.manager->revealLane(lanes[25]);
    const float atBottom = f.manager->getVerticalScroll();
    check(atBottom > 0.0f && atBottom < after + 1.0f, "the lane is brought in at the bottom edge (the least movement), not placed at the top");

    f.manager->setVerticalScroll(1000.0f);
    f.manager->revealLane(lanes[0]); // above the screen
    check(f.manager->getVerticalScroll() == 0.0f, "a lane above the screen scrolls up to it");
}

// The tool, its number key, and the default.
void testMuteToolAndShortcuts() {
    Fixture f;
    if (!f.build()) {
        return;
    }
    check(f.manager->getCurrentTool() == PlaylistTool::Select, "the Track Manager starts on Select");
    const auto key = [&](AestraUI::NUIKeyCode code) {
        AestraUI::NUIKeyEvent e;
        e.keyCode = code;
        e.pressed = true;
        f.manager->onKeyEvent(e);
    };
    key(AestraUI::NUIKeyCode::Num4);
    check(f.manager->getCurrentTool() == PlaylistTool::Mute, "4 picks Mute");
    key(AestraUI::NUIKeyCode::Num3);
    check(f.manager->getCurrentTool() == PlaylistTool::Split, "3 picks Split");
    key(AestraUI::NUIKeyCode::Num2);
    check(f.manager->getCurrentTool() == PlaylistTool::Paint, "2 picks Draw");
    key(AestraUI::NUIKeyCode::Num1);
    check(f.manager->getCurrentTool() == PlaylistTool::Select, "1 picks Select");
}

// ---- Letting go outside the clip (owner, 2026-11-08: "sticky cursor, it doesn't let go") -----------------------------
//
// Real events through the tree, as the window sends them. The timeline finished the move itself and returned before
// the lane heard the release, so the lane kept "dragging": the closed hand stuck, and a release over the minimap never
// ended the move at all.

AestraUI::NUIMouseEvent pointer(AestraUI::NUIMouseEventType type, AestraUI::NUIPoint at) {
    AestraUI::NUIMouseEvent e;
    e.type = type;
    e.position = at;
    e.button = type == AestraUI::NUIMouseEventType::Move ? AestraUI::NUIMouseButton::None : AestraUI::NUIMouseButton::Left;
    e.pressed = type == AestraUI::NUIMouseEventType::Down;
    e.released = type == AestraUI::NUIMouseEventType::Up;
    return e;
}

void send(Fixture& f, AestraUI::NUIMouseEventType type, AestraUI::NUIPoint at) {
    AestraUI::NUIComponent::dispatchMouseEvent(f.root.get(), pointer(type, at));
}

AestraUI::NUIPoint clipHeader(Fixture& f) {
    // Clip rects are published by painting, as in ClipEdgeZonesTest.
    Aestra::Testing::NullRenderer renderer;
    f.root->onRender(renderer);
    f.lane->renderStatic(renderer);
    f.lane->renderControlOverlay(renderer);
    const auto& all = f.lane->getAllClipBounds();
    const auto it = all.find(f.clipId);
    if (it == all.end()) {
        check(false, "the lane laid out no rect for the clip");
        return f.grabPoint();
    }
    return {it->second.x + it->second.width * 0.5f, it->second.y + 5.0f};
}

void startDrag(Fixture& f) {
    f.manager->setCurrentTool(PlaylistTool::Select);
    const auto grab = clipHeader(f);
    send(f, AestraUI::NUIMouseEventType::Down, grab);
    send(f, AestraUI::NUIMouseEventType::Move, {grab.x + 20.0f, grab.y});
}

void testLettingGoPastTheTimelineStartReleasesTheClip() {
    // The clip stops at beat 0; the pointer goes on into the track controls, so the release is outside the clip,
    // and the clip ends where it began (no row rebuild to wipe the stale state).
    Fixture f;
    if (!f.build()) {
        return;
    }
    startDrag(f);
    check(f.lane->isDraggingClip() && f.manager->isInstantClipDragActive(), "past start: the drag is live");
    const AestraUI::NUIPoint outside(f.lane->getBounds().x + 20.0f, clipHeader(f).y);
    send(f, AestraUI::NUIMouseEventType::Move, outside);
    send(f, AestraUI::NUIMouseEventType::Up, outside);
    check(!f.manager->isInstantClipDragActive(), "past start: the timeline's move ended");
    check(!f.lane->isDraggingClip(), "past start: the lane let go too (the closed hand stuck on this)");
    check(f.clipStart() == 0.0, "past start: the clip stayed at the start");
}

void testLettingGoOverTheMinimapReleasesTheClip() {
    Fixture f;
    if (!f.build()) {
        return;
    }
    const size_t undo = f.undoDepth();
    startDrag(f);
    const float zoom = f.manager->getHorizontalZoom();
    const auto grab = clipHeader(f);
    send(f, AestraUI::NUIMouseEventType::Move, {grab.x + 8.0f * zoom, grab.y});
    const double landed = f.clipStart();
    check(landed > 0.0, "minimap: the clip moved with the pointer");
    const AestraUI::NUIPoint overMinimap(grab.x + 8.0f * zoom,
                                         f.manager->getBounds().y + kTimelineMinimapTop + kTimelineMinimapHeight * 0.5f);
    send(f, AestraUI::NUIMouseEventType::Up, overMinimap);
    check(!f.manager->isInstantClipDragActive(), "minimap: a release over the minimap ends the move");
    check(f.undoDepth() == undo + 1, "minimap: the move is one undo step");
    const auto lane = findLane(*f.manager);
    check(lane && !lane->isDraggingClip(), "minimap: no lane is left dragging");

    // And nothing follows the pointer afterwards.
    send(f, AestraUI::NUIMouseEventType::Move, {grab.x + 2.0f * zoom, grab.y});
    check(f.clipStart() == landed, "minimap: the clip stays put after the release");
}

void testCancellingTheMoveReleasesTheLane() {
    // Escape mid-drag: the timeline puts the clip back; the lane must not stay "dragging".
    Fixture f;
    if (!f.build()) {
        return;
    }
    startDrag(f);
    f.manager->cancelInstantClipDrag();
    const auto lane = findLane(*f.manager);
    check(lane && !lane->isDraggingClip(), "cancel: no lane is left dragging");
}

} // namespace

// The rows are rebuilt while a clip is held: a dropped sample finishes loading, a recording lands, Ctrl+Z. The release
// told the row the drag had started on, which was gone by then, that it was over (AUD-11).
void testRowsRebuiltDuringTheDrag() {
    for (const bool cancel : {false, true}) {
        Fixture f;
        if (!f.build())
            return;
        f.manager->startInstantClipDrag(f.lane.get(), f.clipId, f.grabPoint());
        std::weak_ptr<TrackUIComponent> pressed = f.lane;
        f.lane.reset();
        f.manager->refreshTracks();
        check(pressed.expired(), "premise: the row the drag started on is gone");
        pressed.reset(); // a weak pointer keeps the row's memory, and AddressSanitizer would see nothing wrong
        if (cancel)
            f.manager->cancelInstantClipDrag();
        else
            f.manager->finishInstantClipDrag();
        check(f.clipStart() == 0.0 && findLane(*f.manager) != nullptr, "the release finishes the drag without it");
    }
}

int main() {
    testClickReleaseIsANoOp();
    testDragAwayAndBackIsANoOp();
    testRealMoveStillReschedules();
    testDragClipToEmptyAreaCreatesNewTrack();
    testMutingOneClipLeavesTheTrackAndNeighboursAlone();
    testSettingTheStateItAlreadyHasIsNotAChange();
    testMuteToolAndShortcuts();
    testRevealingALaneDoesNotThrowTheViewAround();
    testCtrlDDuplicatesTheSelectionAndCtrlBDoesNot();
    testDrawPlacesInTheCellThePointerIsIn();
    testDropPlacesInTheCellThePointerIsOver();
    testLettingGoPastTheTimelineStartReleasesTheClip();
    testLettingGoOverTheMinimapReleasesTheClip();
    testCancellingTheMoveReleasesTheLane();
    testRowsRebuiltDuringTheDrag();

    if (g_failures == 0) {
        std::cout << "Clip drag release tests passed\n";
        return 0;
    }
    std::cout << g_failures << " clip drag release test(s) failed\n";
    return 1;
}

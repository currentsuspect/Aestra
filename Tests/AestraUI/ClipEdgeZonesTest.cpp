// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Where a press on a clip lands: resize, fade, split, or move.
//
// Owner reports (2026-11-07, editing a voice-over):
//   A. "When I hover over that top grid and it changes to that other tool, I want to resize, which
//      should be allowed." An unset fade claimed a 26px zone inward from each edge over the whole body,
//      so the edge only resized in the header band, and under the menu glyph not at all.
//   B. "When you select the cut tool, you cannot move the clips." With Split active a press anywhere on a
//      clip split it, headers and edges included.
//
// Drives a real TrackManager + TrackManagerUI + TrackUIComponent with NullRenderer and real mouse events.

#include "../Support/NullRenderer.h"
#include "NUIThemeSystem.h"
#include "MixerChannel.h"
#include "NUIComponent.h"
#include "PatternManager.h"
#include "PlaylistModel.h"
#include "TrackManager.h"
#include "TrackManagerUI.h"
#include "TrackUIComponent.h"
#include "TimelineClipGeometry.h"

#include <algorithm>
#include <cmath>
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
        if (auto lane = std::dynamic_pointer_cast<TrackUIComponent>(child)) return lane;
        if (child) {
            if (auto nested = findLane(*child)) return nested;
        }
    }
    return nullptr;
}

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

        AudioSlicePayload payload;
        payload.durationSeconds = 4.0;
        const PatternID patternId = patterns.createAudioPattern("Vox", 8.0, payload);
        laneId = playlist.createLane("Vox Lane");
        // Starts at beat 4 so the clip's left edge is well inside the grid, away from the lane's own edge.
        clipId = playlist.addClipFromPattern(laneId, patternId, 4.0, 8.0);
        if (!clipId.isValid()) {
            check(false, "fixture could not place an audio clip");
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
        paint();
        if (lane->getAllClipBounds().empty()) {
            check(false, "painting published no clip bounds");
            return false;
        }
        return true;
    }

    void paint() {
        Aestra::Testing::NullRenderer renderer;
        root->onRender(renderer);
        lane->renderStatic(renderer);
        lane->renderControlOverlay(renderer);
    }

    AestraUI::NUIRect clip() const { return lane->getAllClipBounds().begin()->second; }

    void mouse(AestraUI::NUIMouseEventType type, float x, float y, bool doubleClick = false) {
        AestraUI::NUIMouseEvent e;
        e.doubleClick = doubleClick; // the platform bridge marks the second press of a pair
        e.type = type;
        e.position = AestraUI::NUIPoint(x, y);
        e.button = type == AestraUI::NUIMouseEventType::Move ? AestraUI::NUIMouseButton::None
                                                              : AestraUI::NUIMouseButton::Left;
        e.pressed = type == AestraUI::NUIMouseEventType::Down;
        e.released = type == AestraUI::NUIMouseEventType::Up;
        AestraUI::NUIComponent::dispatchMouseEvent(root.get(), e);
        paint();
    }
    void down(float x, float y) { mouse(AestraUI::NUIMouseEventType::Down, x, y); }
    void doubleClick(float x, float y) {
        down(x, y);
        up(x, y);
        mouse(AestraUI::NUIMouseEventType::Down, x, y, true);
        up(x, y);
    }
    void move(float x, float y) { mouse(AestraUI::NUIMouseEventType::Move, x, y); }
    void up(float x, float y) { mouse(AestraUI::NUIMouseEventType::Up, x, y); }

    const ClipInstance* clipModel() const { return trackManager->getPlaylistModel().getClip(clipId); }
    size_t clipCount() const {
        const auto* l = trackManager->getPlaylistModel().getLane(laneId);
        return l ? l->clips.size() : 0;
    }
    float bodyTop() const {
        const auto c = clip();
        return c.y + ClipPaint::headerBandHeight(c.height);
    }
};

// A1 / A2: the edge strip resizes at body height, hover and press agreeing.
void testEdgeStripResizesInTheBody() {
    for (const bool right : {true, false}) {
        Fixture f;
        if (!f.build()) return;
        const auto c = f.clip();
        const std::string side = right ? "right edge" : "left edge";
        const float x = right ? c.x + c.width - 3.0f : c.x + 3.0f;
        const float y = c.y + c.height * 0.5f;

        f.move(x, y);
        check(f.lane->isHoveringTrimEdge(), side + " mid-height, no fade: hover shows the resize cursor");
        f.down(x, y);
        check(f.lane->isTrimming(), side + " mid-height, no fade: press starts a trim");
        f.up(x, y);
    }
}

// A3: the top corner of the body, just inside the trim strip, still grabs the fade-in.
void testTopCornerGrabsFade() {
    Fixture f;
    if (!f.build()) return;
    const auto c = f.clip();
    const float x = c.x + 14.0f;
    const float y = c.y + 24.0f; // 6px into the fade band, which starts 18px below the clip top
    f.move(x, y);
    check(!f.lane->isHoveringTrimEdge(), "top corner 14px in: not a trim hover");
    f.down(x, y);
    check(!f.lane->isTrimming(), "top corner 14px in: not a trim");
    f.move(x + 40.0f, y);
    f.up(x + 40.0f, y);
    check(f.clipModel() && f.clipModel()->edits.fadeInBeats > 0.0, "top corner 14px in: dragging sets a fade-in");
}

// A drag belongs to the clip until the button comes up, wherever that is (owner, 22 Dec 2026: "sticky fade-in/fade-out").
// The track's own M, S and R sit left of the grid, right where a fade dragged past the far edge is let go: they used to
// take the release, and the fade stayed on the pointer.
void testDragEndsOverTheTrackHeader() {
    for (const bool trim : {false, true}) {
        const std::string what = trim ? "trim" : "fade";
        int stuck = 0, notZero = 0, tried = 0;
        for (float back = 6.0f;; back += 6.0f) {
            Fixture f;
            if (!f.build()) return;
            const auto c = f.clip();
            const auto row = f.lane->getBounds();
            const float x = c.x + (trim ? 3.0f : 14.0f), y = c.y + 24.0f;
            const float headerEnd = row.x + AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth;
            const float to = headerEnd - back;
            if (to <= row.x + 2.0f) break;
            ++tried;
            f.move(x, y);
            f.down(x, y);
            f.move(x + 60.0f, y);
            f.move(to, y);
            f.up(to, y);
            const auto edits = f.clipModel()->edits;
            const double start = f.clipModel()->startBeat;
            f.move(c.x + 90.0f, y);
            f.move(c.x + 120.0f, y);
            if (f.clipModel()->edits.fadeInBeats != edits.fadeInBeats || f.clipModel()->startBeat != start) ++stuck;
            if (!trim && edits.fadeInBeats != 0.0f) ++notZero;
        }
        check(tried > 10, what + ": the header was swept");
        check(stuck == 0, what + ": let go over the track header, it stays let go (" + std::to_string(stuck) + " of " +
                              std::to_string(tried) + " places stuck)");
        check(notZero == 0, what + ": dragged past the far edge, the fade is zero");
    }
}

// The far edge is a place to aim for, not a pixel to hit; and the drag follows the pointer off its row.
void testFadeSnapsToZeroAndFollows() {
    Fixture f;
    if (!f.build()) return;
    const auto c = f.clip();
    const float y = c.y + 24.0f;
    f.down(c.x + 14.0f, y);
    f.move(c.x + 60.0f, y + 220.0f);
    const float far = f.clipModel()->edits.fadeInBeats;
    check(far > 0.0f, "fade: it follows the pointer below its row");
    f.move(c.x + 30.0f, y + 220.0f);
    check(f.clipModel()->edits.fadeInBeats > 0.0f && f.clipModel()->edits.fadeInBeats < far, "fade: and back");
    f.move(c.x + 5.0f, y);
    check(f.clipModel()->edits.fadeInBeats == 0.0f, "fade: near the far edge is zero");
    f.move(c.x + 40.0f, y);
    check(f.clipModel()->edits.fadeInBeats > 0.0f, "fade: and it leaves zero as easily");
    f.up(c.x + 40.0f, y);
    const float kept = f.clipModel()->edits.fadeInBeats;
    f.move(c.x + 100.0f, y);
    check(kept > 0.0f && f.clipModel()->edits.fadeInBeats == kept, "fade: let go, it stays");
    check(f.trackManager->getCommandHistory().getUndoStack().size() == 1, "fade: one drag is one undo step");
}

// An unset fade below the corner band must not grab: that was the body-wide zone.
void testLowerBodyDoesNotGrabFade() {
    Fixture f;
    if (!f.build()) return;
    const auto c = f.clip();
    const float x = c.x + 14.0f;
    const float y = c.y + c.height - 6.0f;
    f.down(x, y);
    f.move(x + 40.0f, y);
    f.up(x + 40.0f, y);
    check(f.clipModel() && f.clipModel()->edits.fadeInBeats == 0.0, "lower body 14px in: no fade is grabbed");
}

// A4: the outermost pixels of the left edge resize even beside the menu glyph.
void testLeftEdgeBesideMenuGlyphResizes() {
    Fixture f;
    if (!f.build()) return;
    const auto c = f.clip();
    const float x = c.x + 2.0f;
    const float y = c.y + 4.0f;
    f.move(x, y);
    check(f.lane->isHoveringTrimEdge(), "left edge outermost px beside the glyph: hover shows resize");
    f.down(x, y);
    check(f.lane->isTrimming(), "left edge outermost px beside the glyph: press starts a trim");
    f.up(x, y);
}

// B1: Split on the body splits.
void testSplitToolSplitsTheBody() {
    Fixture f;
    if (!f.build()) return;
    f.manager->setCurrentTool(PlaylistTool::Split);
    const auto c = f.clip();
    const float x = c.x + c.width * 0.5f;
    f.down(x, f.bodyTop() + 10.0f);
    f.up(x, f.bodyTop() + 10.0f);
    check(f.clipCount() == 2, "split tool, press in the body: the clip is cut in two");
}

// B2: Split on the header drags the clip.
void testSplitToolHeaderMovesTheClip() {
    Fixture f;
    if (!f.build()) return;
    f.manager->setCurrentTool(PlaylistTool::Split);
    const double before = f.clipModel()->startBeat;
    const auto c = f.clip();
    const float x = c.x + c.width * 0.5f;
    const float y = c.y + 4.0f;
    f.down(x, y);
    for (int i = 1; i <= 6; ++i) f.move(x + 25.0f * i, y);
    f.up(x + 150.0f, y);
    check(f.clipCount() == 1, "split tool, press on the header: no split");
    check(f.clipModel() && f.clipModel()->startBeat > before, "split tool, drag on the header: the clip moves");
}

// B3: Split on a trim edge trims.
void testSplitToolEdgeTrims() {
    Fixture f;
    if (!f.build()) return;
    f.manager->setCurrentTool(PlaylistTool::Split);
    const auto c = f.clip();
    const float x = c.x + c.width - 3.0f;
    const float y = c.y + c.height * 0.5f;
    f.down(x, y);
    check(f.lane->isTrimming(), "split tool, press on a trim edge: trim starts");
    check(f.clipCount() == 1, "split tool, press on a trim edge: no split");
    f.up(x, y);
}

// Stretch, Brush, Slip and Erase, in the top row since 26 Dec 2026: picked by a click and used by a drag.
struct StripFixture : Fixture {
    float beat = 0.0f; // pixels
    bool build() {
        if (!Fixture::build()) return false;
        manager->setSnapSetting(AestraUI::SnapGrid::Beat);
        const auto c = clip();
        beat = c.width / 8.0f;
        return beat > 1.0f;
    }
    void pick(int tool) {
        click(manager->toolbarControls()[4 + static_cast<size_t>(tool)]);
    }
    void click(const AestraUI::NUIRect& r) {
        check(r.width > 0.0f, "the control is in the row");
        const float x = r.x + r.width * 0.5f, y = r.y + r.height * 0.5f;
        down(x, y);
        up(x, y);
    }
    float mid() const { return clip().y + clip().height * 0.5f; }
    size_t undoSteps() {
        size_t n = 0;
        for (auto& h = trackManager->getCommandHistory(); h.canUndo() && n < 20; ++n) h.undo();
        return n;
    }
};

void testStripStretch() {
    for (const bool left : {false, true}) {
        StripFixture f;
        if (!f.build()) return check(false, "strip fixture");
        f.pick(0);
        check(f.manager->getCurrentTool() == PlaylistTool::Stretch, "clicking Stretch in the row picks it");
        const auto c = f.clip();
        const float x = left ? c.x + 3.0f : c.x + c.width - 3.0f, to = x + (left ? 4.0f : -4.0f) * f.beat;
        f.down(x, f.mid());
        f.move((x + to) * 0.5f, f.mid());
        check(f.clipModel()->durationBeats == 8.0, "nothing changes until the button comes up");
        f.move(to, f.mid());
        f.up(to, f.mid());
        const auto* clip = f.clipModel();
        check(std::abs(clip->durationBeats - 4.0) < 1e-3 && clip->sourceOffsetSeconds == 0.0 && clip->edits.followTempo,
              "the clip is half as long and still has all its audio");
        check(std::abs(clip->startBeat - (left ? 8.0 : 4.0)) < 1e-3, "the other end has not moved");
        check(f.undoSteps() == 1 && f.clipModel()->durationBeats == 8.0, "one undo step");
    }
    StripFixture f;
    if (!f.build()) return;
    f.pick(0);
    const auto c = f.clip();
    f.down(c.x + 5.0f, f.mid());
    f.up(c.x + 5.0f, f.mid());
    check(f.undoSteps() == 0, "a click without a drag stretches nothing");
    f.click(f.manager->toolbarControls()[8]);
    f.down(c.x + c.width - 3.0f, f.mid());
    f.move(c.x + c.width - 3.0f - 4.0f * f.beat, f.mid());
    f.up(c.x + c.width - 3.0f - 4.0f * f.beat, f.mid());
    check(f.clipModel()->edits.playbackRate == 2.0f && !f.clipModel()->edits.followTempo, "Keep pitch off: Speed changes instead");
}

// At 580 px the follow button and the menu shared pixels, and Keep pitch was gone with no other way to reach it.
void testRowFitsEveryWidth() {
    StripFixture f;
    if (!f.build()) return check(false, "strip fixture");
    f.pick(0);
    for (float width = 420.0f; width <= 1400.0f; width += 5.0f) {
        f.manager->setBounds(AestraUI::NUIRect(0.0f, 0.0f, width, 600.0f));
        f.move(5.0f, 5.0f); // lays the row out
        const auto controls = f.manager->toolbarControls();
        bool apart = true, inside = true, always = true;
        for (size_t i = 0; i < controls.size(); ++i) {
            const auto& a = controls[i];
            if (a.width <= 0.0f) {
                always = always && (i == 8 || i >= 12); // only Keep pitch, Fit song and + Track may move to the menu
                continue;
            }
            inside = inside && a.x >= 0.0f && a.right() <= width;
            for (size_t j = i + 1; j < controls.size(); ++j) {
                const auto& b = controls[j];
                apart = apart && (b.width <= 0.0f || a.right() <= b.x || b.right() <= a.x);
            }
        }
        const std::string at = " at " + std::to_string(static_cast<int>(width)) + " px";
        if (!apart || !inside || !always) check(false, "the row's controls fit without touching" + at);
    }
    const auto wide = f.manager->toolbarControls();
    check(wide[8].width > 0.0f && wide[12].width > 0.0f && wide[13].width > 0.0f, "a wide row shows them all");
}

void testStripBrushAndErase() {
    StripFixture f;
    if (!f.build()) return check(false, "strip fixture");
    const auto c = f.clip();
    f.pick(1);
    f.down(c.x + c.width * 0.5f, f.mid());
    f.move(c.x + f.beat * 20.0f, f.mid());
    check(f.clipCount() == 1, "Brush only shows where copies will go");
    f.up(c.x + f.beat * 20.0f, f.mid());
    check(f.clipCount() == 3, "copies at 12 and 20, none on top of the one pressed");
    f.pick(3);
    f.down(c.x + c.width * 0.5f, f.mid());
    f.move(c.x + c.width * 2.5f, f.mid()); // so fast that the pointer is never seen on the middle clip
    check(f.clipCount() == 3, "Erase waits for the button to come up");
    f.up(c.x + c.width * 2.5f, f.mid());
    check(f.clipCount() == 0, "every clip swept over is gone");
    f.trackManager->getCommandHistory().undo();
    check(f.clipCount() == 3, "one undo brings them all back");

    f.paint();
    f.down(c.x + c.width * 0.5f, f.mid());
    AestraUI::NUIKeyEvent esc;
    esc.keyCode = AestraUI::NUIKeyCode::Escape;
    esc.pressed = true;
    f.manager->onKeyEvent(esc);
    f.up(c.x + c.width * 0.5f, f.mid());
    check(f.clipCount() == 3, "Escape drops the sweep");
}

void testStripSlipAndKeys() {
    StripFixture f;
    if (!f.build()) return check(false, "strip fixture");
    auto& model = f.trackManager->getPlaylistModel();
    model.removeClip(f.clipId);
    const PatternID notes = f.trackManager->getPatternManager().createMidiPattern("Notes", 4.0, MidiPayload{});
    f.clipId = model.addClipFromPattern(f.laneId, notes, 4.0, 8.0);
    f.manager->refreshTracks();
    f.lane = findLane(*f.manager);
    f.paint();
    AestraUI::NUIKeyEvent seven;
    seven.keyCode = AestraUI::NUIKeyCode::Num7;
    seven.pressed = true;
    f.manager->onKeyEvent(seven);
    check(f.manager->getCurrentTool() == PlaylistTool::Slip, "7 picks Slip");
    const float x = f.clip().x + f.clip().width * 0.5f;
    f.down(x, f.mid());
    f.move(x + f.beat, f.mid());
    f.up(x + f.beat, f.mid());
    check(std::abs(f.clipModel()->sourceOffset - 3.0) < 1e-6, "the notes moved one beat later, and go round");
    check(f.clipModel()->startBeat == 4.0 && f.clipModel()->durationBeats == 8.0, "the clip did not move");
    f.trackManager->getCommandHistory().undo();
    check(f.clipModel()->sourceOffset == 0.0, "one undo puts them back");
}

} // namespace

// Live report, 28 Nov 2026: hover a clip's trim edge, then move up into the transport bar. The transport takes those
// moves, so the clip row never hears the pointer leave and its trim hover stays set; the timeline kept painting the
// left-right arrow at the real pointer position for the whole journey along the transport. The window reports every
// pointer move, so a position the timeline did not hear is the signal that its hover is stale (the claim already
// honours it; the paint did not). An active trim owns the pointer wherever it goes.
void testStaleTrimHoverStopsPaintingOverTheTransport() {
    Fixture f;
    if (!f.build()) return;
    const auto c = f.clip();
    const float x = c.x + c.width - 3.0f;
    const float y = c.y + c.height * 0.5f;

    f.manager->setWindowPointerPosition(x, y); // the window reports every move
    f.move(x, y);                              // and this one reaches the timeline
    check(f.lane->isHoveringTrimEdge(), "premise: the pointer is on the clip's trim edge");
    check(f.manager->isTrimCursorShown(), "on the edge the trim arrow is drawn");

    f.manager->setWindowPointerPosition(x, -40.0f); // up into the transport bar: the timeline never hears this move
    check(f.lane->isHoveringTrimEdge(), "premise: the row never heard the pointer leave, so its hover is stale");
    check(!f.manager->isTrimCursorShown(), "a stale trim hover must not keep painting the arrow at the pointer");

    f.manager->setWindowPointerPosition(x, y); // back at the position the timeline last heard
    check(f.manager->isTrimCursorShown(), "back on the edge the arrow returns");

    f.down(x, y);
    check(f.lane->isTrimming(), "premise: a press on the edge starts a trim");
    f.manager->setWindowPointerPosition(x, -40.0f);
    check(f.manager->isTrimCursorShown(), "an active trim keeps its arrow wherever the pointer goes");
    f.up(x, y);
}

// Live report, 28 Nov 2026 (owner's own repro): resize a clip, then go straight up and let go over the transport bar.
// The release never reaches the timeline's tree directly; the trim must still end with it, and the arrow with the trim.
void testTrimReleasedOverTheTransportEndsTheTrim() {
    Fixture f;
    if (!f.build()) return;
    const auto c = f.clip();
    const float x = c.x + c.width - 3.0f;
    const float y = c.y + c.height * 0.5f;

    f.manager->setWindowPointerPosition(x, y);
    f.move(x, y);
    f.down(x, y);
    check(f.lane->isTrimming(), "premise: a press on the edge starts a trim");

    f.manager->setWindowPointerPosition(x, -40.0f); // dragged up into the transport bar
    f.up(x, -40.0f);                                // and released there
    f.manager->onWindowMouseReleased();             // what the window manager does on every left release
    check(!f.lane->isTrimming(), "a release over the transport bar must end the trim");
    check(!f.manager->isTrimCursorShown(), "with the trim over, the timeline must give the arrow back");
}

// Live report, 28 Nov 2026 (second repro, "when you move quickly"): hover a clip edge on track 1, then go straight up
// across the transport. The empty gaps of the transport bar consume no move, so the dispatcher OFFERS it on to the
// timeline, which records every event it is offered as the position it last heard. The window's position and the
// timeline's then agree, the hover looks current, and the arrow stays: being offered a move is not the pointer being
// over the row. The row must drop its edge hover when it is offered a move that is off it.
void testMoveOffTheRowClearsTheEdgeHover() {
    Fixture f;
    if (!f.build()) return;
    const auto c = f.clip();
    const float x = c.x + c.width - 3.0f;
    const float y = c.y + c.height * 0.5f;

    f.manager->setWindowPointerPosition(x, y);
    f.move(x, y);
    check(f.lane->isHoveringTrimEdge(), "premise: the pointer is on the clip's trim edge");

    f.manager->setWindowPointerPosition(x, -40.0f); // the window reports the move
    f.move(x, -40.0f);                              // and the timeline is offered it too (a gap in the transport)
    check(!f.lane->isHoveringTrimEdge(), "a move offered to the row from off it must clear its edge hover");
    check(!f.manager->isTrimCursorShown(), "so the timeline must not paint the trim arrow over the transport");
}

// A double-click on a fade's handle takes the fade off, in one undo step, and does not open the clip editor.
void testDoubleClickClearsAFade() {
    for (const bool in : {true, false}) {
        Fixture f;
        if (!f.build()) return;
        const std::string side = in ? "fade in" : "fade out";
        auto& playlist = f.trackManager->getPlaylistModel();
        ClipEdits edits = f.clipModel()->edits;
        (in ? edits.fadeInBeats : edits.fadeOutBeats) = 2.0f;
        playlist.setClipEdits(f.clipId, edits);
        f.paint();
        int opened = 0;
        f.lane->setOnAudioClipOpenRequested([&](ClipInstanceID) { ++opened; });
        const auto c = f.clip();
        const float px = 2.0f * c.width / 8.0f; // the clip is 8 beats long
        f.doubleClick(in ? c.x + px : c.right() - px, c.y + 24.0f); // on the grip, in the fade band
        const auto fade = [&] { return in ? f.clipModel()->edits.fadeInBeats : f.clipModel()->edits.fadeOutBeats; };
        check(fade() == 0.0f, side + ": a double-click takes it off (got " + std::to_string(fade()) + " beats)");
        check(opened == 0, side + ": and does not open the clip editor");
        check(f.trackManager->getCommandHistory().undo() && std::abs(fade() - 2.0f) < 0.01f, side + ": one undo brings it back");
    }
}

// A double-click on an automation point puts it back at its neutral level (0 dB for volume), keeping its beat.
void testDoubleClickResetsAPoint() {
    Fixture f;
    if (!f.build()) return;
    f.lane->setPlaylistMode(PlaylistMode::Automation);
    f.paint();
    const auto c = f.clip();
    const float x = c.x + c.width * 0.5f, y = c.y + c.height * 0.75f;
    const auto points = [&]() -> std::vector<AutomationPoint> {
        const auto* l = f.trackManager->getPlaylistModel().getLane(f.laneId);
        return l->automationCurves.empty() ? std::vector<AutomationPoint>{} : l->automationCurves.front().getPoints();
    };
    // Adding a point with a quick double press leaves it where it was put: the pair made it, it did not ask for a reset.
    f.doubleClick(x, y);
    check(points().size() == 1, "control: the press added one point");
    if (points().empty()) return;
    const auto placed = points().front();
    check(std::abs(placed.value - 1.0f) > 0.05f, "a point made by a double press stays at the height it was placed");
    f.doubleClick(x, y);
    check(points().size() == 1 && std::abs(points().front().value - 1.0f) < 1e-6f,
          "a double-click on a volume point puts it at 0 dB (got " + std::to_string(points().front().value) + ")");
    check(points().front().beat == placed.beat, "and leaves its beat alone");
    check(f.trackManager->getCommandHistory().undo() && points().size() == 1 && std::abs(points().front().value - placed.value) < 1e-6f,
          "one undo brings its level back");
}

int main() {
    testStripStretch();
    testRowFitsEveryWidth();
    testStripBrushAndErase();
    testStripSlipAndKeys();
    testEdgeStripResizesInTheBody();
    testTopCornerGrabsFade();
    testDragEndsOverTheTrackHeader();
    testFadeSnapsToZeroAndFollows();
    testDoubleClickClearsAFade();
    testDoubleClickResetsAPoint();
    testLowerBodyDoesNotGrabFade();
    testLeftEdgeBesideMenuGlyphResizes();
    testSplitToolSplitsTheBody();
    testSplitToolHeaderMovesTheClip();
    testSplitToolEdgeTrims();
    testStaleTrimHoverStopsPaintingOverTheTransport();
    testTrimReleasedOverTheTransportEndsTheTrim();
    testMoveOffTheRowClearsTheEdgeHover();
    if (g_failures == 0) {
        std::cout << "Clip edge zone tests passed\n";
        return 0;
    }
    std::cout << g_failures << " clip edge zone test(s) failed\n";
    return 1;
}

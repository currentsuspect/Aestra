// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// V8-W2 acceptance: "clip operations are reachable from the clip, not only from
// a panel or shortcut."
//
// The clip context menu shipped without any test, so the v0.8.0 checklist read
// `not started` and the canonical plan still calls it absent. Both were stale,
// and nothing could have caught the menu regressing or losing entries.
//
// This drives the real hierarchy rather than a convenient one. TrackUIComponent
// dynamic_casts to TrackManagerUI for Cut/Copy/Duplicate, so a plain parent
// component would silently drop half the menu and the test would be asserting
// against a configuration that never occurs in the app. TrackManagerUI therefore
// builds its own lane components here, exactly as it does at runtime.
//
// Two further details are load-bearing:
//   - Clip hit-boxes are published only while painting (renderStatic fills
//     m_allClipBounds), so a paint pass through NullRenderer is required before
//     any gesture can land on a clip.
//   - Events go through NUIComponent::dispatchMouseEvent, the public entry the
//     header recommends, which raises g_eventDispatchDepth the way the real
//     runtime does.
//
// With Draw a plain right-click is the fast-path delete, and Shift opens the menu; every other tool opens it without.

#include "../Support/NullRenderer.h"
#include "AutomationLaneEditing.h"
#include "MixerChannel.h"
#include "NUIThemeSystem.h"
#include "TrackManagerUIMath.h"
#include "NUIComponent.h"
#include "NUIContextMenu.h"
#include "PatternManager.h"
#include "PlaylistModel.h"
#include "TrackManager.h"
#include "TrackManagerUI.h"
#include "TrackUIComponent.h"

#include <algorithm>
#include <iostream>
#include <memory>
#include <string>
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

/** @brief Depth-first search for the first lane component in a subtree. */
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

/** @brief Context menus attach to the root, so that is where they surface. */
std::shared_ptr<AestraUI::NUIContextMenu> findVisibleMenu(const AestraUI::NUIComponent& root) {
    for (const auto& child : root.getChildren()) {
        auto menu = std::dynamic_pointer_cast<AestraUI::NUIContextMenu>(child);
        if (menu && menu->isVisible()) {
            return menu;
        }
    }
    return nullptr;
}

std::vector<std::string> itemLabels(const AestraUI::NUIContextMenu& menu) {
    std::vector<std::string> labels;
    for (const auto& item : menu.getItems()) {
        if (item && !item->getText().empty()) {
            labels.push_back(item->getText());
        }
    }
    return labels;
}

bool hasLabel(const std::vector<std::string>& labels, const std::string& wanted) {
    return std::find(labels.begin(), labels.end(), wanted) != labels.end();
}

void reportLabels(const std::vector<std::string>& labels) {
    std::cout << "        menu contained:";
    for (const auto& label : labels) {
        std::cout << " [" << label << ']';
    }
    std::cout << '\n';
}

AestraUI::NUIMouseEvent rightClickAt(const AestraUI::NUIPoint& position, bool withShift) {
    AestraUI::NUIMouseEvent event;
    event.type = AestraUI::NUIMouseEventType::Down;
    event.position = position;
    event.button = AestraUI::NUIMouseButton::Right;
    event.pressed = true;
    if (withShift) {
        event.modifiers = AestraUI::NUIModifiers::Shift;
    }
    return event;
}

/** @brief A real TrackManagerUI over one lane carrying one MIDI clip. */
struct Fixture {
    std::shared_ptr<TrackManager> trackManager;
    std::shared_ptr<AestraUI::NUIComponent> root;
    std::shared_ptr<TrackManagerUI> manager;
    std::shared_ptr<TrackUIComponent> lane;
    ClipInstanceID clipId;
    AestraUI::NUIRect clipBounds{};

    bool build() {
        trackManager = std::make_shared<TrackManager>();
        auto& patterns = trackManager->getPatternManager();
        auto& playlist = trackManager->getPlaylistModel();

        const PatternID patternId = patterns.createMidiPattern("Clip Menu", 4.0, MidiPayload{});
        const PlaylistLaneID laneId = playlist.createLane("Clip Menu Lane");
        clipId = playlist.addClipFromPattern(laneId, patternId, 0.0, 4.0);
        if (!clipId.isValid()) {
            check(false, "fixture could not place a clip on the lane");
            return false;
        }

        manager = std::make_shared<TrackManagerUI>(trackManager);
        manager->setBounds(AestraUI::NUIRect(0.0f, 0.0f, 1400.0f, 600.0f));

        root = std::make_shared<AestraUI::NUIComponent>();
        root->setBounds(AestraUI::NUIRect(0.0f, 0.0f, 1400.0f, 600.0f));
        root->addChild(manager);

        // Lane components are lazy: the constructor defers this to first render.
        manager->refreshTracks();

        lane = findLane(*manager);
        if (!lane) {
            check(false, "TrackManagerUI built no lane component for the playlist lane");
            return false;
        }

        const auto laneBounds = lane->getBounds();
        if (laneBounds.width <= 0.0f || laneBounds.height <= 0.0f) {
            check(false, "the lane component has degenerate bounds, so nothing can be hit-tested");
            std::cout << "        lane bounds: " << laneBounds.x << ',' << laneBounds.y << ' ' << laneBounds.width
                      << 'x' << laneBounds.height << '\n';
            return false;
        }

        // The paint pass is what publishes clip geometry for hit-testing.
        Aestra::Testing::NullRenderer renderer;
        lane->renderStatic(renderer);

        const auto& bounds = lane->getAllClipBounds();
        const auto it = bounds.find(clipId);
        if (it == bounds.end()) {
            check(false, "the paint pass published no bounds for the clip, so no gesture can reach it");
            std::cout << "        published " << bounds.size() << " clip bound(s); lane bounds: " << laneBounds.x << ','
                      << laneBounds.y << ' ' << laneBounds.width << 'x' << laneBounds.height << '\n';
            return false;
        }
        clipBounds = it->second;
        if (clipBounds.width <= 0.0f || clipBounds.height <= 0.0f) {
            check(false, "the clip's published bounds are degenerate");
            return false;
        }
        return true;
    }

    AestraUI::NUIPoint clipCentre() const {
        return AestraUI::NUIPoint(clipBounds.x + clipBounds.width * 0.5f, clipBounds.y + clipBounds.height * 0.5f);
    }
};

// The acceptance criterion itself.
void testShiftRightClickOnClipOpensMenu() {
    Fixture fixture;
    if (!fixture.build()) {
        return;
    }

    check(findVisibleMenu(*fixture.root) == nullptr, "no context menu is open before the gesture");

    const bool handled = AestraUI::NUIComponent::dispatchMouseEvent(
        fixture.lane.get(), rightClickAt(fixture.clipCentre(), /*withShift=*/true));
    check(handled, "Shift+right-click on a clip is consumed by the lane");

    auto menu = findVisibleMenu(*fixture.root);
    check(menu != nullptr, "Shift+right-click on a clip opens a visible context menu on the root");
    if (!menu) {
        return;
    }

    // Delete is the entry the criterion is really about: it must not be
    // shortcut-only. Cut/Copy/Duplicate only appear when the parent really is a
    // TrackManagerUI, which is why the fixture builds the true hierarchy.
    const auto labels = itemLabels(*menu);
    const int before = g_failures;
    check(hasLabel(labels, "Delete clip"), "the clip menu offers Delete Clip");
    check(hasLabel(labels, "Cut"), "the clip menu offers Cut");
    check(hasLabel(labels, "Copy"), "the clip menu offers Copy");
    check(hasLabel(labels, "Duplicate"), "the clip menu offers Duplicate");
    check(hasLabel(labels, "Open in piano roll"), "a MIDI clip's menu offers Open in Piano Roll");
    if (g_failures != before) {
        reportLabels(labels);
    }
}

// Without this, a menu that opened on any click anywhere would satisfy the test
// above while the gesture was not clip-targeted at all.
// Owner, 29 Dec 2026: with Select a plain right click is the menu; Draw keeps FL Studio's delete.
void testPlainRightClickFollowsTheTool() {
    for (const bool draw : {false, true}) {
        Fixture fixture;
        if (!fixture.build()) return;
        fixture.manager->setCurrentTool(draw ? PlaylistTool::Paint : PlaylistTool::Select);
        AestraUI::NUIComponent::dispatchMouseEvent(fixture.lane.get(), rightClickAt(fixture.clipCentre(), /*withShift=*/false));
        const bool alive = fixture.trackManager->getPlaylistModel().getClip(fixture.clipId) != nullptr;
        const bool menu = findVisibleMenu(*fixture.root) != nullptr;
        check(draw ? !alive && !menu : alive && menu, draw ? "Draw: a right click deletes the clip" : "Select: a right click opens the clip's menu");
    }
}

void testGestureIsClipTargeted() {
    Fixture fixture;
    if (!fixture.build()) {
        return;
    }

    // Probe halfway between the clip's right edge and the lane's right edge, so
    // it lands inside the lane by construction rather than by luck. A fixed
    // offset past the clip can overshoot the lane at some zoom levels, and that
    // matters more than it looks: onMouseEvent early-returns unless
    // bounds.contains(event.position), so an out-of-lane probe opens no menu
    // because the click missed the component — not because empty lane space was
    // correctly ignored. Both readings are green, and only one is the test.
    const auto laneBounds = fixture.lane->getBounds();
    const float clipRight = fixture.clipBounds.x + fixture.clipBounds.width;
    const AestraUI::NUIPoint emptySpace(clipRight + (laneBounds.right() - clipRight) * 0.5f,
                                        fixture.clipBounds.y + fixture.clipBounds.height * 0.5f);

    const auto& bounds = fixture.lane->getAllClipBounds();
    const bool overAnyClip =
        std::any_of(bounds.begin(), bounds.end(), [&](const auto& entry) { return entry.second.contains(emptySpace); });

    // The same frame the handler uses: it tests getBounds().contains(position).
    const bool insideLane = laneBounds.contains(emptySpace);
    check(insideLane, "the empty-space probe is inside the lane, so the gesture reaches the handler");
    check(!overAnyClip, "the empty-space probe is genuinely not over any clip");
    if (!insideLane || overAnyClip) {
        // Asserting on a probe that fails its own preconditions would report a
        // pass for a reason the test never meant to exercise.
        std::cout << "        probe " << emptySpace.x << ',' << emptySpace.y << " vs lane " << laneBounds.x << ','
                  << laneBounds.y << ' ' << laneBounds.width << 'x' << laneBounds.height << '\n';
        return;
    }

    AestraUI::NUIComponent::dispatchMouseEvent(fixture.lane.get(), rightClickAt(emptySpace, /*withShift=*/true));
    check(findVisibleMenu(*fixture.root) == nullptr, "Shift+right-click on empty lane space opens no clip menu");
}

// Two clips on top of each other: the number is pressed on the real row, and its menu does what it says.
void testStackNumberMenu() {
    struct Stack : Fixture {
        ClipInstanceID second;
        PlaylistModel& playlist() { return trackManager->getPlaylistModel(); }
        bool open(bool sameLength) {
            if (!build()) return false;
            const auto* first = playlist().getClip(clipId);
            const PlaylistLaneID laneId = playlist().findClipLane(clipId);
            if (!playlist().getLane(laneId)->trackId) trackManager->createTrack(laneId, "Bass");
            second = playlist().addClipFromPattern(laneId, first->patternId, 0.0, sameLength ? 4.0 : 3.0);
            manager->refreshTracks();
            paint();
            if (lane->getStackNumberRects().size() != 1) return false;
            press();
            return findVisibleMenu(*root) != nullptr;
        }
        void paint() {
            lane = findLane(*manager);
            Aestra::Testing::NullRenderer renderer;
            lane->renderStatic(renderer);
        }
        void press() {
            const auto r = lane->getStackNumberRects().begin()->second;
            auto event = rightClickAt({r.x + r.width * 0.5f, r.y + r.height * 0.5f}, false);
            event.button = AestraUI::NUIMouseButton::Left;
            AestraUI::NUIComponent::dispatchMouseEvent(lane.get(), event);
        }
        void choose(const std::string& label) {
            const auto menu = findVisibleMenu(*root);
            for (const auto& item : menu->getItems())
                if (item && item->getText() == label) return item->getOnClick()();
            check(false, "the number's menu has no \"" + label + "\"");
        }
    };
    {
        Stack s;
        const bool opened = s.open(true);
        check(opened, "pressing the number opens its menu");
        if (!opened) return;
        const auto labels = itemLabels(*findVisibleMenu(*s.root));
        check(hasLabel(labels, "2 clips here. Both play."), "it says what is there");
        check(std::count(labels.begin(), labels.end(), "Clip Menu") == 2, "it lists both clips");
        s.choose("Remove the copy");
        check(!s.playlist().getClip(s.clipId) && s.playlist().getClip(s.second), "Remove the copy takes the one under, not the one on top");
        s.trackManager->getCommandHistory().undo();
        check(s.playlist().getClip(s.clipId) != nullptr, "one undo puts it back");
    }
    {
        Stack s;
        if (!s.open(true)) return check(false, "the second menu opens");
        const PlaylistLaneID from = s.playlist().findClipLane(s.second);
        s.choose("Move to a new lane");
        const PlaylistLaneID to = s.playlist().findClipLane(s.second);
        check(to != from && s.playlist().findClipLane(s.clipId) == from, "Move to a new lane moves the top clip only");
        check(s.playlist().getLane(to)->trackId == s.playlist().getLane(from)->trackId, "the new lane is in the same track");
        check(s.playlist().getClip(s.second)->startBeat == 0.0, "it keeps its time");
        s.trackManager->getCommandHistory().undo();
        check(s.playlist().findClipLane(s.second) == from && !s.playlist().getLane(to), "one undo puts it back and takes the lane away");
        s.trackManager->getCommandHistory().redo();
        check(s.playlist().findClipLane(s.second) != from, "redo moves it again");
    }
    {
        Stack s;
        if (!s.open(true)) return check(false, "the menu of a muted lane opens");
        const PlaylistLaneID from = s.playlist().findClipLane(s.clipId);
        // The top clip is first in the lane's list here, so putting it back last would change what is on top.
        s.manager->pickClip(s.clipId);
        s.paint();
        s.press();
        s.playlist().getLane(from)->muted = true;
        s.playlist().getLane(from)->solo = true;
        s.choose("Move to a new lane");
        const PlaylistLaneID to = s.playlist().findClipLane(s.clipId);
        check(to != from && s.playlist().getLane(to)->muted && s.playlist().getLane(to)->solo, "the new lane keeps the old one's mute and solo");
        s.trackManager->getCommandHistory().undo();
        check(s.playlist().getLane(from)->clips.front().id == s.clipId, "undo puts the clip back in its place in the stack");
        s.trackManager->getCommandHistory().redo();
        check(s.playlist().getLane(s.playlist().findClipLane(s.clipId))->muted, "redo mutes the new lane again");
    }
    {
        Stack s;
        if (!s.open(true)) return check(false, "the menu opens with both clips selected");
        s.manager->selectClips({s.clipId, s.second}, TrackSelectionIntent::Replace);
        const auto menu = findVisibleMenu(*s.root);
        std::vector<std::shared_ptr<AestraUI::NUIContextMenuItem>> clips;
        for (const auto& item : menu->getItems())
            if (item && item->getText() == "Clip Menu") clips.push_back(item);
        if (clips.size() == 2) clips[1]->getOnClick()();
        check(clips.size() == 2 && s.lane->isClipHighlighted(s.clipId) && !s.lane->isClipHighlighted(s.second), "choosing a clip selects it alone, at once");
    }
    {
        // Split and the menu button take the clip that shows, not one it covers.
        Stack s;
        if (!s.open(false)) return check(false, "the split stack opens");
        const auto bounds = s.lane->getAllClipBounds().at(s.second);
        s.manager->setCurrentTool(PlaylistTool::Split);
        s.manager->setSnapEnabled(false); // a whole bar is longer than the clip
        auto event = rightClickAt({bounds.x + bounds.width * 0.5f, bounds.y + bounds.height * 0.7f}, false);
        event.button = AestraUI::NUIMouseButton::Left;
        AestraUI::NUIComponent::dispatchMouseEvent(s.lane.get(), event);
        const auto* cut = s.playlist().getClip(s.second);
        check(cut && cut->durationBeats < 3.0 && s.playlist().getClip(s.clipId)->durationBeats == 4.0, "Split cuts the clip on top, not the one under it");
    }
    {
        Stack s;
        if (!s.open(false)) return check(false, "the third menu opens");
        check(!hasLabel(itemLabels(*findVisibleMenu(*s.root)), "Remove the copy"), "clips that differ offer no copy to remove");
    }
}

// ---------------------------------------------------------------------------
// Prompt 1: automation points. A right-click used to delete a point at once;
// it must open a menu instead. Delete/Escape in the automation lane act on
// the point selection. Driven through the real TrackManagerUI + automation
// row, with point screen positions derived from the same grid formula the
// row's own mouse handler uses (TrackManagerUIMath.h), not hard-coded pixels.

std::shared_ptr<TrackUIComponent> findAutomationRow(const AestraUI::NUIComponent& node) {
    for (const auto& child : node.getChildren()) {
        if (auto lane = std::dynamic_pointer_cast<TrackUIComponent>(child)) {
            if (lane->isAutomationRow())
                return lane;
        }
        if (child) {
            if (auto found = findAutomationRow(*child))
                return found;
        }
    }
    return nullptr;
}

AestraUI::NUIKeyEvent keyEvent(AestraUI::NUIKeyCode code) {
    AestraUI::NUIKeyEvent event;
    event.keyCode = code;
    event.pressed = true;
    return event;
}

struct AutomationFixture {
    std::shared_ptr<TrackManager> trackManager;
    std::shared_ptr<AestraUI::NUIComponent> root;
    std::shared_ptr<TrackManagerUI> manager;
    std::shared_ptr<TrackUIComponent> row;
    PlaylistLaneID laneId{};
    ClipInstanceID clipId{};

    bool build() {
        trackManager = std::make_shared<TrackManager>();
        auto& playlist = trackManager->getPlaylistModel();
        laneId = playlist.createLane("Automation Lane");
        {
            const PatternID patternId = trackManager->getPatternManager().createMidiPattern("Auto Lane", 4.0, MidiPayload{});
            clipId = playlist.addClipFromPattern(laneId, patternId, 0.0, 4.0);
        }
        AutomationCurve curve("Volume", AutomationTarget::Volume);
        curve.addPoint(0.0, 0.25f, 24000.0);
        curve.addPoint(2.0, 0.5f, 24000.0);
        curve.addPoint(4.0, 0.75f, 24000.0);
        playlist.getLane(laneId)->automationCurves = {curve};

        manager = std::make_shared<TrackManagerUI>(trackManager);
        manager->setBounds(AestraUI::NUIRect(0.0f, 0.0f, 1400.0f, 600.0f));
        root = std::make_shared<AestraUI::NUIComponent>();
        root->setBounds(AestraUI::NUIRect(0.0f, 0.0f, 1400.0f, 600.0f));
        root->addChild(manager);
        manager->refreshTracks();
        manager->showAutomationLane(laneId, AutomationTarget::Volume);

        row = findAutomationRow(*manager);
        if (!row) {
            check(false, "automation fixture: no automation row was built");
            return false;
        }
        const auto bounds = row->getBounds();
        if (bounds.width <= 0.0f || bounds.height <= 0.0f) {
            check(false, "automation fixture: automation row has degenerate bounds");
            std::cout << "        row bounds: " << bounds.x << ',' << bounds.y << ' ' << bounds.width << 'x'
                      << bounds.height << '\n';
            return false;
        }
        return true;
    }

    const std::vector<AutomationCurve>& curves() {
        return trackManager->getPlaylistModel().getLane(laneId)->automationCurves;
    }

    /// Volume points: value 0..1 over the row height, beat over the grid from gridStartX.
    AestraUI::NUIPoint pointAt(double beat, double volume) const {
        const auto bounds = row->getBounds();
        const float controls =
            std::min(AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth, bounds.width);
        const float gridX = timelineGridStartX(bounds.x, controls);
        return {gridX + static_cast<float>(beat) * manager->getHorizontalZoom(),
                bounds.y + static_cast<float>(1.0 - volume) * bounds.height};
    }

    void leftClickAt(const AestraUI::NUIPoint& at, bool shift) {
        AestraUI::NUIMouseEvent down;
        down.type = AestraUI::NUIMouseEventType::Down;
        down.position = at;
        down.button = AestraUI::NUIMouseButton::Left;
        down.pressed = true;
        down.modifiers = shift ? AestraUI::NUIModifiers::Shift : AestraUI::NUIModifiers::None;
        AestraUI::NUIComponent::dispatchMouseEvent(row.get(), down);
        AestraUI::NUIMouseEvent up = down;
        up.type = AestraUI::NUIMouseEventType::Up;
        up.pressed = false;
        up.released = true;
        AestraUI::NUIComponent::dispatchMouseEvent(row.get(), up);
    }
};

void testAutomationPointRightClickOpensMenu() {
    AutomationFixture fixture;
    if (!fixture.build())
        return;
    check(fixture.curves()[0].getPoints().size() == 3, "automation fixture starts with three points");

    const bool handled = AestraUI::NUIComponent::dispatchMouseEvent(
        fixture.row.get(), rightClickAt(fixture.pointAt(2.0, 0.5), /*withShift=*/false));
    check(handled, "right-click on an automation point is consumed by the lane");
    check(fixture.curves()[0].getPoints().size() == 3, "right-click on a point does NOT remove it");
    check(selectedAutomationPointCount(fixture.curves()) == 1, "the right-clicked point becomes the selection");

    auto menu = findVisibleMenu(*fixture.root);
    check(menu != nullptr, "right-click on a point opens a context menu");
    if (!menu)
        return;
    const auto labels = itemLabels(*menu);
    const int before = g_failures;
    check(hasLabel(labels, "Delete Point"), "point menu offers Delete Point");
    check(hasLabel(labels, "Select all points"), "point menu offers Select All Points");
    check(hasLabel(labels, "Straight"), "point menu offers Straight (tension field exists)");
    check(hasLabel(labels, "Smooth"), "point menu offers Smooth (tension field exists)");
    if (g_failures != before)
        reportLabels(labels);

    for (const auto& item : menu->getItems()) {
        if (item && item->getText() == "Delete Point" && item->getOnClick())
            item->getOnClick()();
    }
    check(fixture.curves()[0].getPoints().size() == 2, "Delete Point from the menu removes the point");
    fixture.trackManager->getCommandHistory().undo();
    check(fixture.curves()[0].getPoints().size() == 3, "ONE undo restores the point deleted from the menu");
}

void testAutomationEscapeClearsPointSelection() {
    AutomationFixture fixture;
    if (!fixture.build())
        return;
    fixture.leftClickAt(fixture.pointAt(0.0, 0.25), /*shift=*/false);
    fixture.leftClickAt(fixture.pointAt(2.0, 0.5), /*shift=*/true);
    check(selectedAutomationPointCount(fixture.curves()) == 2, "click + Shift-click selects two automation points");

    const bool handled = fixture.manager->onKeyEvent(keyEvent(AestraUI::NUIKeyCode::Escape));
    check(handled, "Escape in automation mode is consumed");
    check(selectedAutomationPointCount(fixture.curves()) == 0, "Escape clears the automation point selection");
    check(fixture.curves()[0].getPoints().size() == 3, "Escape removes no points");
}

void testAutomationDeleteKeyRemovesSelectedPoints() {
    AutomationFixture fixture;
    if (!fixture.build())
        return;
    // Selection is model state; arrange it directly, then drive the real key path.
    auto& points = fixture.trackManager->getPlaylistModel().getLane(fixture.laneId)->automationCurves[0].getPoints();
    points[1].selected = true;
    points[2].selected = true;

    const bool handled = fixture.manager->onKeyEvent(keyEvent(AestraUI::NUIKeyCode::Delete));
    check(handled, "Delete in automation mode is consumed");
    check(fixture.curves()[0].getPoints().size() == 1 && fixture.curves()[0].getPoints()[0].beat == 0.0,
          "Delete removes exactly the selected points");
    fixture.trackManager->getCommandHistory().undo();
    check(fixture.curves()[0].getPoints().size() == 3, "ONE undo restores both points deleted by the key");
    check(!fixture.trackManager->getCommandHistory().canUndo(), "the key deletion was a single history step");
}

// CR round 1: a timeline clip selected first, then automation points
// selected by clicking them — Delete must take the points, because the
// automation gesture cleared the competing clip selection when it took
// ownership. Before the fix the clip branch of onKeyEvent fired instead.
void testAutomationGestureClearsTimelineClipSelection() {
    AutomationFixture fixture;
    if (!fixture.build())
        return;
    check(fixture.clipId.isValid(), "automation fixture placed a timeline clip on the lane");
    // Select the timeline clip through the public key path (Ctrl+A selects all clips).
    {
        AestraUI::NUIKeyEvent ctrlA;
        ctrlA.keyCode = AestraUI::NUIKeyCode::A;
        ctrlA.pressed = true;
        ctrlA.modifiers = AestraUI::NUIModifiers::Ctrl;
        fixture.manager->onKeyEvent(ctrlA);
    }
    fixture.leftClickAt(fixture.pointAt(0.0, 0.25), /*shift=*/false);
    fixture.leftClickAt(fixture.pointAt(2.0, 0.5), /*shift=*/true);
    check(selectedAutomationPointCount(fixture.curves()) == 2, "two automation points selected after the clip");

    fixture.manager->onKeyEvent(keyEvent(AestraUI::NUIKeyCode::Delete));
    check(fixture.curves()[0].getPoints().size() == 1, "Delete removed the automation points, not the clip");
    check(fixture.trackManager->getPlaylistModel().getClip(fixture.clipId) != nullptr,
          "the timeline clip survives a Delete owned by automation");
    fixture.trackManager->getCommandHistory().undo();
    check(fixture.curves()[0].getPoints().size() == 3, "ONE undo restores the deleted points");
}

} // namespace

int main() {
    testPlainRightClickFollowsTheTool();
    testShiftRightClickOnClipOpensMenu();
    testStackNumberMenu();
    testGestureIsClipTargeted();
    testAutomationPointRightClickOpensMenu();
    testAutomationEscapeClearsPointSelection();
    testAutomationDeleteKeyRemovesSelectedPoints();
    testAutomationGestureClearsTimelineClipSelection();
    AestraUI::NUIComponent::clearFocusedComponent();

    if (g_failures == 0) {
        std::cout << "Clip context menu reachability tests passed\n";
        return 0;
    }
    std::cout << g_failures << " clip context menu reachability test(s) failed\n";
    return 1;
}

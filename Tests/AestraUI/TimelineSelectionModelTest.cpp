// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Selection System Spec slice 2: the timeline's tracks and clips live in the one SelectionModel.
// Done when (spec §4): track and clip selection are exclusive with the Arsenal's. Founder, 19 Dec 2026 (decision 6):
// selecting in another surface clears the timeline completely, no greyed sub-selection. Real TrackManagerUI.

#include "../Support/NullRenderer.h"
#include "NUIComponent.h"
#include "NUIThemeSystem.h"
#include "PatternManager.h"
#include "PlaylistModel.h"
#include "SelectionId.h"
#include "SelectionModel.h"
#include "TrackManager.h"
#include "TrackManagerUI.h"
#include "TrackUIComponent.h"

#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace Aestra::Audio;
using Aestra::Reason;
using Aestra::SelectionModel;
using Aestra::SelectionSurface;
using Aestra::SelectMode;

namespace {

int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << "  " << (ok ? "PASS " : "FAIL ") << what << "\n";
    if (!ok) ++g_failures;
}

void collectLanes(const AestraUI::NUIComponent& node, std::vector<TrackUIComponent*>& out) {
    for (const auto& child : node.getChildren()) {
        if (auto lane = std::dynamic_pointer_cast<TrackUIComponent>(child)) out.push_back(lane.get());
        else if (child) collectLanes(*child, out);
    }
}

template <typename Id>
uint64_t key(const Id& id) {
    return Aestra::selectionIdFromUuid(id.low, id.high);
}

} // namespace

int main() {
    auto trackManager = std::make_shared<TrackManager>();
    auto& patterns = trackManager->getPatternManager();
    auto& playlist = trackManager->getPlaylistModel();
    const PatternID pattern = patterns.createMidiPattern("P", 4.0, MidiPayload{});
    const PlaylistLaneID laneA = playlist.createLane("A");
    const PlaylistLaneID laneB = playlist.createLane("B");
    const ClipInstanceID clip = playlist.addClipFromPattern(laneA, pattern, 0.0, 4.0);

    auto manager = std::make_shared<TrackManagerUI>(trackManager);
    manager->setBounds({0.0f, 0.0f, 1400.0f, 600.0f});
    auto root = std::make_shared<AestraUI::NUIComponent>();
    root->setBounds({0.0f, 0.0f, 1400.0f, 600.0f});
    root->addChild(manager);
    manager->refreshTracks();

    SelectionModel model;
    manager->setSelectionModel(&model);

    std::vector<TrackUIComponent*> lanes;
    collectLanes(*manager, lanes);
    TrackUIComponent* a = nullptr;
    TrackUIComponent* b = nullptr;
    for (auto* l : lanes) {
        if (l->getLaneId() == laneA) a = l;
        if (l->getLaneId() == laneB) b = l;
    }
    check(a && b && clip.isValid(), "fixture: two lanes and a clip");
    if (!a || !b) return 1;

    std::cout << "[1] selecting a track writes the one model\n";
    manager->selectTrack(a, false);
    const auto& active = model.active();
    check(active && active->surface == SelectionSurface::TracksAndChannels && active->ids.size() == 1 &&
              active->ids.front() == key(laneA),
          "the model holds that track on the tracks surface");

    std::cout << "[2] another surface clears the timeline completely (no greyed sub-selection)\n";
    model.select(SelectionSurface::ArsenalUnits, {42}, SelectMode::Replace, Reason::Click);
    check(!manager->isTrackSelected(a) && !manager->isTrackSelected(b), "no track stays selected");
    check(!a->isSelected(), "the lane component is not drawn selected");

    std::cout << "[3] tracks and clips are two surfaces: a clip clears the tracks\n";
    manager->selectTrack(b, false);
    manager->selectClips({clip}, TrackSelectionIntent::Replace);
    check(!manager->isTrackSelected(b), "selecting a clip clears the selected track");
    check(model.active() && model.active()->surface == SelectionSurface::TimelineClips &&
              model.active()->primary == key(clip),
          "the model holds the clip, primary");
    manager->selectTrack(a, false);
    check(!(model.active() && model.active()->surface == SelectionSurface::TimelineClips),
          "selecting a track replaces the clip selection");

    std::cout << "[4] clearing empties the model\n";
    manager->clearSelection();
    check(!model.active().has_value(), "no active selection after clearing the tracks");

    std::cout << "[5] the model drives the timeline back (another view selects the same surface)\n";
    model.select(SelectionSurface::TracksAndChannels, {key(laneB)}, SelectMode::Replace, Reason::Programmatic);
    check(manager->isTrackSelected(b) && !manager->isTrackSelected(a), "the timeline mirrors the model's track");
    model.clear(Reason::Key);
    check(!manager->isTrackSelected(b), "and clears with it");

    std::cout << "[6] automation points are one selection (slice 4)\n";
    {
        auto* lane = playlist.getLane(laneA);
        check(lane != nullptr, "fixture: lane A");
        if (lane) {
            lane->automationCurves.emplace_back("Volume", AutomationTarget::Volume);
            lane->automationCurves.back().addPoint(0.0, 0.5f, 22050.0);
            lane->automationCurves.back().getPoints().front().selected = true;
        }
        manager->selectTrack(a, false);
        manager->syncAutomationSelection();  // what the next update does
        check(model.active() && model.active()->surface == SelectionSurface::AutomationPoints,
              "a selected point is the one selection, replacing the track");
        check(!manager->isTrackSelected(a), "the track gives way");
        model.select(SelectionSurface::ArsenalUnits, {42}, SelectMode::Replace, Reason::Click);
        check(lane && !lane->automationCurves.back().getPoints().front().selected, "another surface clears the point");
        manager->syncAutomationSelection();
        check(model.active() && model.active()->surface == SelectionSurface::ArsenalUnits, "and it does not take it back");
    }

    std::cout << (g_failures == 0 ? "ALL PASS\n" : "FAILURES: " + std::to_string(g_failures) + "\n");
    return g_failures == 0 ? 0 : 1;
}

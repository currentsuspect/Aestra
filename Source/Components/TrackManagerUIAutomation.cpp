// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// V82-T1 (FD-50 board 8): automation lanes, one row under its own track. "Automate Volume" used to switch the whole
// timeline into an automation view that dimmed every track's clips and drew curves over all of them; now it opens
// one row under that track and the rest of the timeline is untouched. The row is built in refreshTracks() from the
// per-lane state kept here (shown or hidden, which curve); the row itself is TrackUIComponentAutomationRow.cpp.
#include "TrackManagerUI.h"

#include "Commands/AssignUnitToFirstFreeMixerChannelCommand.h"
#include "Models/AutomationPlaces.h"
#include "TrackManager.h"
#include "../AestraCore/include/AestraLog.h"

#include <algorithm>

namespace Aestra {
namespace Audio {

TrackManagerUI::AutomationLaneView& TrackManagerUI::automationLaneView(PlaylistLaneID laneId) {
    for (auto& view : m_automationLanes) {
        if (view.laneId == laneId) return view;
    }
    AutomationLaneView view;
    view.laneId = laneId;
    m_automationLanes.push_back(view);
    return m_automationLanes.back();
}

const TrackManagerUI::AutomationLaneView* TrackManagerUI::findAutomationLaneView(PlaylistLaneID laneId) const {
    for (const auto& view : m_automationLanes) {
        if (view.laneId == laneId) return &view;
    }
    return nullptr;
}

bool TrackManagerUI::isAutomationLaneShown(PlaylistLaneID laneId) const {
    const auto* view = findAutomationLaneView(laneId);
    return view && view->shown;
}

AutomationRef TrackManagerUI::automationLaneTarget(PlaylistLaneID laneId) const {
    const auto* view = findAutomationLaneView(laneId);
    const auto gone = [this](const AutomationRef& ref) { // its bus was undone, or its sound's channel deleted
        return !ref.isKnob() && ref.channel != 0 && m_trackManager && !m_trackManager->getChannelById(ref.channel);
    };
    if (view && view->chosen && !gone(view->target)) return view->target;
    // Nothing picked yet: the curve the lane already has (a pan-only lane edits its pan), else Volume.
    const auto* lane = m_trackManager ? m_trackManager->getPlaylistModel().getLane(laneId) : nullptr;
    if (lane)
        for (const auto& curve : lane->automationCurves)
            if (const auto ref = AutomationRef::of(curve); !gone(ref)) return ref;
    return firstAutomationTarget(laneId, AutomationTarget::Volume);
}

AutomationRef TrackManagerUI::firstAutomationTarget(PlaylistLaneID laneId, AutomationTarget target) const {
    if (!m_trackManager) return target;
    if (const auto* lane = m_trackManager->getPlaylistModel().getLane(laneId)) // the curve it has before a new one
        for (const auto& curve : lane->automationCurves)
            if (curve.getAutomationTarget() == target && (curve.mixerChannelId == 0 || m_trackManager->getChannelById(curve.mixerChannelId)))
                return AutomationRef::of(curve);
    const auto places = automationPlaces(*m_trackManager, laneId);
    return places.empty() ? AutomationRef(target) : automationRefFor(places.front(), target);
}

void TrackManagerUI::automate(PlaylistLaneID laneId, AutomationTarget target) {
    if (!m_trackManager) return;
    const AutomationRef first = firstAutomationTarget(laneId, target);
    const auto places = automationPlaces(*m_trackManager, laneId);
    if (first.channel == 0 && !places.empty() && places.front().unit != 0) return automatePlace(laneId, places.front(), target, false);
    showAutomationLane(laneId, first);
}

void TrackManagerUI::automatePlace(PlaylistLaneID laneId, const AutomationPlace& place, AutomationTarget target, bool all) {
    if (!m_trackManager) return;
    auto& tm = *m_trackManager;
    AutomationRef ref = automationRefFor(place, target);
    std::string said;
    if (all) {
        const auto plan = planAutomateAll(tm, laneId);
        if (!plan.possible) return;
        ref.channel = plan.bus;
        if (plan.bus == 0) {
            auto make = std::make_shared<CreateRoleBusCommand>(tm, plan.plan);
            tm.getCommandHistory().pushAndExecute(make);
            ref.channel = make->busChannelId();
            if (ref.channel == 0) return;
            said = "These sounds have separate channels, so they now go through \"" + plan.plan.name + "\".";
        }
        if (!plan.alsoElsewhere.empty())
            said += (said.empty() ? "" : " ") + plan.alsoElsewhere.front() +
                    (plan.alsoElsewhere.size() == 1 ? " also plays" : " and " + std::to_string(plan.alsoElsewhere.size() - 1) + " more also play") +
                    " on other tracks, and will change there too.";
    } else if (place.unit != 0) {
        const auto* unit = tm.getUnitManager().getUnit(place.unit);
        if (!unit) return;
        const std::string name = unit->name;
        tm.getCommandHistory().pushAndExecute(
            std::make_shared<AssignUnitToFirstFreeMixerChannelCommand>(tm, place.unit, name, unit->color));
        ref.channel = tm.getUnitManager().getUnitMixerChannel(place.unit);
        if (ref.channel == MASTER_MIXER_CHANNEL_ID) return;
        said = name + " went straight to Master. It has its own channel now, so only " + name + " will change.";
    }
    if (!said.empty() && m_onImportFailed) m_onImportFailed(said); // the timeline's one line to the notices
    showAutomationLane(laneId, ref, true);
}

void TrackManagerUI::showAutomationLane(PlaylistLaneID laneId, const AutomationRef& target, bool deferred) {
    auto& view = automationLaneView(laneId);
    const bool changed = !view.shown || view.target != target || view.target.channel != target.channel || !view.chosen ||
                         view.target.rest != target.rest || view.target.name != target.name; // the row holds a copy of these
    view.shown = true;
    view.target = target;
    view.chosen = true;
    if (!changed) return;
    if (deferred) {
        m_needsTrackRefresh = true; // rebuilt on the next paint (TrackManagerUIRender)
        invalidateCache();
        setDirty(true);
        return;
    }
    refreshTracks();
}

void TrackManagerUI::revealAutomationLane(PlaylistLaneID laneId, const AutomationRef& target) {
    const auto* lane = m_trackManager ? m_trackManager->getPlaylistModel().getLane(laneId) : nullptr;
    if (!lane) return;
    if (lane->trackId != 0) expandTrack(lane->trackId);
    showAutomationLane(laneId, target);
    refreshTracks();
    for (size_t i = 0; i < m_trackUIComponents.size(); ++i) {
        const auto& row = m_trackUIComponents[i];
        if (row && row->isAutomationRow() && row->getLaneId() == laneId) return scrollRowIntoView(i);
    }
}

void TrackManagerUI::hideAutomationLane(PlaylistLaneID laneId, bool deferred) {
    auto& view = automationLaneView(laneId);
    if (!view.shown) return;
    view.shown = false; // the curve stays on the lane; the track row marks it (setHasHiddenAutomation)
    if (deferred) {
        m_needsTrackRefresh = true;
        invalidateCache();
        setDirty(true);
        return;
    }
    refreshTracks();
}

void TrackManagerUI::toggleAutomationForSelectedTracks() {
    std::vector<PlaylistLaneID> lanes;
    for (const auto& row : m_trackUIComponents) {
        if (row && !row->isAutomationRow() && m_trackSelection.contains(row->getLaneId())) {
            lanes.push_back(row->getLaneId());
        }
    }
    if (lanes.empty()) return;
    // One press opens them all, or closes them all when every selected track already shows its lane.
    const bool allShown = std::all_of(lanes.begin(), lanes.end(),
                                      [this](const PlaylistLaneID& id) { return isAutomationLaneShown(id); });
    for (const auto& id : lanes) automationLaneView(id).shown = !allShown;
    refreshTracks();
}

void TrackManagerUI::setPlaylistMode(PlaylistMode mode) {
    m_playlistMode = mode;
    if (!m_trackManager) return;
    for (const auto& id : m_trackManager->getPlaylistModel().getLaneIDs()) {
        automationLaneView(id).shown = mode == PlaylistMode::Automation;
    }
    refreshTracks();
    Log::info(std::string("[TrackManagerUI] Automation lanes ") +
              (mode == PlaylistMode::Automation ? "shown on every track" : "hidden"));
}

std::shared_ptr<TrackUIComponent> TrackManagerUI::makeAutomationRow(const std::shared_ptr<TrackUIComponent>& trackRow,
                                                                    const AutomationRef& target) {
    const PlaylistLaneID laneId = trackRow->getLaneId();
    auto row = std::make_shared<TrackUIComponent>(laneId, nullptr, m_trackManager.get());
    row->setOnCacheInvalidationNeeded([this]() { this->invalidateCache(); });
    row->setOnTrackSelected([this](TrackUIComponent* comp, TrackSelectionIntent intent) { clickTrack(comp, intent); });
    // Prompt 1 rounds (CR): an automation gesture takes ownership of the
    // selection keys, so it clears the competing timeline-clip and marker
    // selections (the track row's plain-click path does the clip half; the
    // marker half is automation's to clear because its Delete branch runs
    // only after theirs).
    row->setOnClipSelected([this](TrackUIComponent*, ClipInstanceID clipId) {
        clearClipSelection();
        selectClip(clipId);
        if (!clipId.isValid())
            selectMarker(0);
    });
    row->setPixelsPerBeat(m_pixelsPerBeat);
    row->setBeatsPerBar(m_beatsPerBar);
    row->setTimelineScrollOffset(m_timelineScrollOffset);
    row->setSnapSetting(m_snapSetting);
    row->setSnapEnabled(m_snapEnabled);
    row->setPlatformBridge(m_window);
    row->setOnEditedAutomationTargetChanged([this, laneId](const AutomationRef& changed) {
        auto& view = automationLaneView(laneId);
        view.target = changed;
        view.chosen = true;
    });
    row->setOnAutomationPlacePicked([this, laneId](const AutomationPlace& place, AutomationTarget picked, bool all) {
        automatePlace(laneId, place, picked, all);
    });
    // Both arrive from inside the row's own handlers, so the rebuild waits for the next paint.
    row->setAutomationRow(
        target, [this, laneId](const AutomationRef& picked) { showAutomationLane(laneId, picked, true); },
        [this, laneId]() { hideAutomationLane(laneId, true); });
    row->updateUI();
    return row;
}

} // namespace Audio
} // namespace Aestra

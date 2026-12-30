// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Selection System Spec slice 2: the timeline's tracks and clips live in the one SelectionModel.
//
// The model is the source of truth. TimelineTrackSelection / TimelineClipSelection stay as the timeline's mirrors, so
// the many places that read them (hit tests, drawing, clip ops) are unchanged. Every mutation pushes the resulting set
// into the model (pushTrackSelection / pushClipSelection); the model's change notification then clears or resyncs the
// mirrors. Selecting anywhere else clears the timeline's selection completely: no greyed sub-selection (founder,
// 19 Dec 2026, spec decision 6). Tracks and clips are two surfaces, so selecting clips clears the tracks and back.

#include "TrackManagerUI.h"
#include "AutomationLaneEditing.h"
#include "ColorRow.h"
#include "TimelineClipPaint.h"
#include "Commands/SetColorCommand.h"
#include "Commands/MacroCommand.h"
#include "Commands/RemoveTrackCommand.h"

#include <algorithm>
#include <cmath>

namespace Aestra {
namespace Audio {

namespace {

template <typename Id>
uint64_t selectionKey(const Id& id) {
    return selectionIdFromUuid(id.low, id.high);
}

} // namespace

// A track and its mixer channel are one selection (spec decision 4): an owned lane is keyed by its routing channel's
// id, the id the mixer writes for that channel (slice 3), so both views select the same model entry. A lane with no
// owning channel is keyed by its own uuid.
uint64_t TrackManagerUI::trackSelectionKey(const PlaylistLaneID& laneId) const {
    if (m_trackManager) {
        if (const uint32_t channelId = m_trackManager->resolveLaneChannelId(laneId); channelId != 0) return channelId;
    }
    return selectionKey(laneId);
}

void TrackManagerUI::setSelectionModel(SelectionModel* model) {
    SelectionModel* next = model ? model : &m_localSelection;
    if (next == m_selectionModel && m_selectionSub) return;
    m_selectionSub.reset();
    m_selectionModel = next;
    m_selectionSub = m_selectionModel->subscribe([this](const SelectionChange&) { onSelectionModelChanged(); });
    // Carry the timeline's current selection onto the model it now uses.
    if (!m_clipSelection.empty()) pushClipSelection(Reason::Programmatic);
    else if (!m_trackSelection.empty()) pushTrackSelection(Reason::Programmatic);
    else onSelectionModelChanged();
}

void TrackManagerUI::clickTrack(TrackUIComponent* track, TrackSelectionIntent intent) {
    if (!track) return;
    if (intent == TrackSelectionIntent::Add && m_trackSelection.contains(m_trackRangeStart)) {
        std::vector<const TrackUIComponent*> rows; // the rows on screen, top to bottom; folded ones are not picked unseen
        for (const auto& row : m_trackUIComponents)
            if (row && row->isVisible() && row->isPrimaryForLane()) rows.push_back(row.get());
        std::stable_sort(rows.begin(), rows.end(), [](const auto* a, const auto* b) { return a->getBounds().y < b->getBounds().y; });
        const auto at = [&](const PlaylistLaneID& id) {
            return std::find_if(rows.begin(), rows.end(), [&](const auto* row) { return row->getLaneId() == id; });
        };
        auto first = at(m_trackRangeStart), last = at(track->getLaneId());
        if (first != rows.end() && last != rows.end()) {
            if (last < first) std::swap(first, last);
            std::vector<PlaylistLaneID> lanes;
            for (auto it = first; it <= last; ++it) lanes.push_back((*it)->getLaneId());
            m_trackSelection.selectAll(lanes);
            syncTrackSelectionView();
            pushTrackSelection(Reason::Click);
            invalidateCache();
            return;
        }
    }
    selectTrack(track, intent);
    m_trackRangeStart = track->getLaneId();
}

void TrackManagerUI::pushTrackSelection(Reason reason) {
    if (m_trackSelection.size() > 0) clearRulerSelection(); // the highlight gives way to what was selected next
    if (!m_selectionModel) return;
    std::vector<uint64_t> ids;
    m_trackSelection.forEachLane([&](const PlaylistLaneID& laneId) { ids.push_back(trackSelectionKey(laneId)); });
    ids.erase(std::unique((std::sort(ids.begin(), ids.end()), ids.begin()), ids.end()), ids.end());
    std::sort(ids.begin(), ids.end());
    const auto& active = m_selectionModel->active();
    m_pushingSelection = true;
    if (ids.empty()) {
        if (active && active->surface == SelectionSurface::TracksAndChannels) m_selectionModel->clear(reason);
    } else {
        m_selectionModel->select(SelectionSurface::TracksAndChannels, ids, SelectMode::Replace, reason);
    }
    m_pushingSelection = false;
    onSelectionModelChanged(); // the other surface's mirror (clips) may need clearing
}

void TrackManagerUI::pushClipSelection(Reason reason) {
    if (m_selectedClipId.isValid() || !m_clipSelection.empty()) clearRulerSelection(); // as above
    if (!m_selectionModel) return;
    std::vector<uint64_t> ids;
    m_clipSelection.forEachClip([&](const ClipInstanceID& clipId) { ids.push_back(selectionKey(clipId)); });
    // The single-select path (selectClip) keeps only m_selectedClipId; it is a selection of one.
    if (ids.empty() && m_selectedClipId.isValid()) ids.push_back(selectionKey(m_selectedClipId));
    std::sort(ids.begin(), ids.end());
    // Replace makes the last id primary: the anchor goes last, so the model's primary is the timeline's anchor.
    const ClipInstanceID anchor = m_clipSelection.empty() ? m_selectedClipId : m_clipSelection.anchor();
    if (anchor.isValid()) {
        const uint64_t a = selectionKey(anchor);
        ids.erase(std::remove(ids.begin(), ids.end(), a), ids.end());
        ids.push_back(a);
    }
    const auto& active = m_selectionModel->active();
    m_pushingSelection = true;
    if (ids.empty()) {
        if (active && active->surface == SelectionSurface::TimelineClips) m_selectionModel->clear(reason);
    } else {
        m_selectionModel->select(SelectionSurface::TimelineClips, ids, SelectMode::Replace, reason);
    }
    m_pushingSelection = false;
    onSelectionModelChanged();
}

void TrackManagerUI::onSelectionModelChanged() {
    if (m_pushingSelection || !m_selectionModel) return;
    const auto& active = m_selectionModel->active();
    const bool tracksActive = active && active->surface == SelectionSurface::TracksAndChannels;
    const bool clipsActive = active && active->surface == SelectionSurface::TimelineClips;
    bool changed = false;

    // Tracks: cleared when another surface owns the selection; resynced when the model holds a different set (a
    // delete pruning ids, an undo, another view selecting the same surface).
    std::vector<PlaylistLaneID> lanes;
    if (tracksActive) {
        for (const auto& trackUI : m_trackUIComponents) {
            if (!trackUI) continue;
            const auto laneId = trackUI->getLaneId();
            if (std::find(active->ids.begin(), active->ids.end(), trackSelectionKey(laneId)) != active->ids.end())
                lanes.push_back(laneId);
        }
    }
    {
        bool same = lanes.size() == m_trackSelection.size();
        for (const auto& laneId : lanes) same = same && m_trackSelection.contains(laneId);
        if (!same) {
            m_trackSelection.selectAll(lanes);
            syncTrackSelectionView();
            changed = true;
        }
    }

    // Clips.
    std::vector<ClipInstanceID> clips;
    ClipInstanceID anchor;
    if (clipsActive && m_trackManager) {
        auto& playlist = m_trackManager->getPlaylistModel();
        for (size_t li = 0; li < playlist.getLaneCount(); ++li) {
            const auto* lane = playlist.getLane(playlist.getLaneId(li));
            if (!lane) continue;
            for (const auto& clip : lane->clips) {
                const uint64_t key = selectionKey(clip.id);
                if (std::find(active->ids.begin(), active->ids.end(), key) == active->ids.end()) continue;
                clips.push_back(clip.id);
                if (key == active->primary) anchor = clip.id;
            }
        }
    }
    {
        bool same = clips.size() == m_clipSelection.size() || (clips.size() == 1 && m_clipSelection.empty() &&
                                                                 m_selectedClipId == clips.front());
        for (const auto& clipId : clips) same = same && (m_clipSelection.contains(clipId) || m_selectedClipId == clipId);
        if (!same || (clips.empty() && (m_selectedClipId.isValid() || !m_clipSelection.empty()))) {
            m_clipSelection.syncFrom(clips, anchor);
            m_selectedClipId = m_clipSelection.anchor();
            for (const auto& trackUI : m_trackUIComponents) {
                if (!trackUI) continue;
                trackUI->setSelectedClipId(m_selectedClipId);
                trackUI->setSelectedClips(m_clipSelection.empty() ? nullptr : &m_clipSelection);
            }
            changed = true;
        }
    }

    // Automation points (slice 4): their selection is a flag on the lane's data, so clearing it touches every lane.
    if (!(active && active->surface == SelectionSurface::AutomationPoints) && !m_syncedAutomationIds.empty() && m_trackManager) {
        auto& playlist = m_trackManager->getPlaylistModel();
        for (size_t li = 0; li < playlist.getLaneCount(); ++li)
            if (auto* lane = playlist.getLane(playlist.getLaneId(li))) clearAutomationPointSelection(lane->automationCurves);
        m_syncedAutomationIds.clear();
        for (const auto& trackUI : m_trackUIComponents) if (trackUI) trackUI->repaint();
        changed = true;
    }

    if (changed) invalidateCache();
}

uint64_t TrackManagerUI::automationPointSelectionKey(const PlaylistLaneID& laneId, int curve, double beat) {
    const auto tick = static_cast<uint64_t>(std::llround(std::max(0.0, beat) * 960.0));
    return selectionIdFromUuid(selectionKey(laneId) ^ static_cast<uint64_t>(curve), tick + 1);
}

void TrackManagerUI::syncAutomationSelection() {
    if (!m_selectionModel || !m_trackManager) return;
    std::vector<uint64_t> ids;
    auto& playlist = m_trackManager->getPlaylistModel();
    for (size_t li = 0; li < playlist.getLaneCount(); ++li) {
        const auto laneId = playlist.getLaneId(li);
        const auto* lane = playlist.getLane(laneId);
        if (!lane) continue;
        for (size_t c = 0; c < lane->automationCurves.size(); ++c)
            for (const auto& p : lane->automationCurves[c].getPoints())
                if (p.selected) ids.push_back(automationPointSelectionKey(laneId, static_cast<int>(c), p.beat));
    }
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    if (ids == m_syncedAutomationIds) return;
    m_syncedAutomationIds = ids;
    const auto& active = m_selectionModel->active();
    m_pushingSelection = true;
    if (!ids.empty())
        m_selectionModel->select(SelectionSurface::AutomationPoints, ids, SelectMode::Replace, Reason::Click);
    else if (active && active->surface == SelectionSurface::AutomationPoints)
        m_selectionModel->clear(Reason::Click);
    m_pushingSelection = false;
    onSelectionModelChanged();  // the tracks and clips give way to the points
}

// A track wears its own colour or, when it has none, its channel's (laneIdentityARGB): what is picked goes to whichever is
// showing. A channel that wore the track's own colour changes with it, so the two still match.
void TrackManagerUI::addTrackColors(AestraUI::NUIContextMenu& menu, PlaylistLaneID laneId) {
    const auto wears = [this](PlaylistLaneID id) {
        const auto* l = m_trackManager ? m_trackManager->getPlaylistModel().getLane(id) : nullptr;
        if (!l) return -1;
        const auto c = ClipPaint::laneIdentity(m_trackManager.get(), *l);
        const auto byte = [](float v) { return static_cast<uint32_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
        return AestraUI::nearestPaletteIndex(0xFF000000u | byte(c.r) << 16 | byte(c.g) << 8 | byte(c.b));
    };
    AestraUI::addColorRow(menu, wears(laneId), [this, laneId](int index) {
        if (!m_trackManager) return;
        auto color = std::make_shared<SetColorCommand>(*m_trackManager, index, AestraUI::paletteIndexToARGB(index));
        std::vector<PlaylistLaneID> rows{laneId};
        if (m_trackSelection.contains(laneId)) rows = selectedTrackRows();
        auto& model = m_trackManager->getPlaylistModel();
        for (const auto& row : rows) {
            const auto* head = model.getLane(row);
            if (!head) continue;
            const auto* track = head->trackId != 0 ? m_trackManager->getTrack(head->trackId) : nullptr;
            const uint32_t channelId = m_trackManager->resolveLaneChannelId(row);
            const auto* channel = m_trackManager->getChannelById(channelId);
            const bool own = !AestraUI::isUnsetTrackColor(head->colorRGBA) || !channel;
            if (channel && (!own || AestraUI::paletteIndexToARGB(channel->getTrackColorIndex()) == head->colorRGBA)) color->channel(channelId);
            for (const auto& id : track ? track->laneIds : std::vector<PlaylistLaneID>{row})
                if (const auto* l = model.getLane(id); l && (own || !AestraUI::isUnsetTrackColor(l->colorRGBA))) color->lane(id);
        }
        m_trackManager->getCommandHistory().pushAndExecute(color);
        invalidateCache();
        scheduleTimelineMinimapRebuild();
    });
}

std::vector<PlaylistLaneID> TrackManagerUI::selectedTrackRows() const {
    std::vector<PlaylistLaneID> rows;
    if (!m_trackManager) return rows;
    std::unordered_set<uint64_t> tracks;
    for (const auto& row : m_trackUIComponents) {
        if (!row || !m_trackSelection.contains(row->getLaneId())) continue;
        const auto* lane = m_trackManager->getPlaylistModel().getLane(row->getLaneId());
        if (!lane) continue;
        const bool isNew = lane->trackId != 0 ? tracks.insert(lane->trackId).second
                                              : std::find(rows.begin(), rows.end(), row->getLaneId()) == rows.end();
        if (isNew) rows.push_back(row->getLaneId());
    }
    return rows;
}

void TrackManagerUI::deleteTrack(PlaylistLaneID rowLane) { deleteTracks({rowLane}); }

bool TrackManagerUI::deleteSelectedTracks() {
    const auto rows = selectedTrackRows();
    if (rows.empty()) return false;
    deleteTracks(rows);
    return true;
}

void TrackManagerUI::deleteTracks(const std::vector<PlaylistLaneID>& rows) {
    if (!m_trackManager || rows.empty()) return;
    const bool one = rows.size() == 1;
    const std::string what = one ? "Delete Track" : "Delete " + std::to_string(rows.size()) + " Tracks";
    const auto executeDelete = [this, rows, what]() {
        auto all = std::make_shared<MacroCommand>(what);
        for (const auto& row : rows) all->addCommand(std::make_shared<RemoveTrackCommand>(*m_trackManager, row));
        m_trackManager->getCommandHistory().pushAndExecute(all);
        refreshTracks();
        invalidateCache();
        scheduleTimelineMinimapRebuild();
    };
    // Tracks that still hold clips are asked about first, as a lane is; empty ones just go.
    size_t clips = 0;
    for (const auto& row : rows) clips += RemoveTrackCommand::clipCount(*m_trackManager, row);
    if (clips > 0 && m_onConfirmDialogRequest) {
        const std::string held = std::to_string(clips) + (clips == 1 ? " clip" : " clips");
        m_onConfirmDialogRequest(what,
                                 one ? "This track holds " + held +
                                           ". Deleting it removes them, its lanes and its mixer channel. This can be undone."
                                     : "These tracks hold " + held +
                                           ". Deleting them removes the clips, their lanes and their mixer channels. This can be undone.",
                                 what, [executeDelete](bool confirmed) {
                                     if (confirmed) executeDelete();
                                 });
        return;
    }
    executeDelete();
}

} // namespace Audio
} // namespace Aestra

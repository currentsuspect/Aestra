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

#include <algorithm>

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

void TrackManagerUI::pushTrackSelection(Reason reason) {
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

    if (changed) invalidateCache();
}

} // namespace Audio
} // namespace Aestra

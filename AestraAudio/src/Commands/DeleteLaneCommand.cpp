// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "Commands/DeleteLaneCommand.h"

#include "Models/TrackManager.h"

#include <algorithm>
#include <sstream>

namespace Aestra {
namespace Audio {

bool onlySoundsWouldStay(TrackManager& manager, const PlaylistLaneID& laneId) {
    auto& model = manager.getPlaylistModel();
    const PlaylistLane* lane = model.getLane(laneId);
    const Track* track = lane && lane->trackId != 0 && lane->soundUnit == 0 ? manager.getTrack(lane->trackId) : nullptr;
    return track && track->laneIds.size() > 1 && std::all_of(track->laneIds.begin(), track->laneIds.end(), [&](const PlaylistLaneID& id) {
               const PlaylistLane* other = model.getLane(id);
               return id == laneId || (other && other->soundUnit != 0);
           });
}

DeleteLaneCommand::DeleteLaneCommand(TrackManager& trackManager, PlaylistLaneID laneId)
    : m_trackManager(trackManager), m_laneId(laneId) {}

void DeleteLaneCommand::execute() {
    if (m_executed) {
        return;
    }
    auto& model = m_trackManager.getPlaylistModel();
    const PlaylistLane* lane = model.getLane(m_laneId);
    if (!lane) {
        return;
    }
    m_lane = *lane;
    m_lane.clips.clear(); // kept in m_clips
    m_name = lane->name;
    m_trackId = lane->trackId;
    m_clips = lane->clips;
    m_playlistIndex = model.getLaneIndex(m_laneId);
    if (m_trackId != 0) {
        if (const Track* track = m_trackManager.getTrack(m_trackId)) {
            // A track's last lane cannot be deleted (UI and command policy):
            // an owned track must keep at least its primary lane.
            if (track->laneIds.size() <= 1 || onlySoundsWouldStay(m_trackManager, m_laneId)) {
                return;
            }
            const auto it = std::find(track->laneIds.begin(), track->laneIds.end(), m_laneId);
            if (it != track->laneIds.end()) {
                m_laneIdsIndex = static_cast<int>(it - track->laneIds.begin());
            }
            m_wasActiveLane = track->activeLaneId == m_laneId;
        }
        if (const Track* t = m_trackManager.getTrack(m_trackId); t && t->compLaneId.isValid()) {
            m_hadComp = true;
            m_wasMaster = t->compLaneId == m_laneId;
            m_compBefore = captureComp(model, *t);
        }
        m_trackManager.detachLaneFromTrack(m_trackId, m_laneId);
    }
    model.removeLane(m_laneId);
    repairComp();
    m_trackManager.requestAudioGraphRebuild(GraphDirtyReason::TimelineChanged);
    m_executed = true;
}

void DeleteLaneCommand::repairComp() {
    if (!m_hadComp) return;
    if (Track* t = m_trackManager.getTrack(m_trackId)) compAfterLaneRemoved(m_trackManager.getPlaylistModel(), *t, m_laneId, m_wasMaster);
}

void DeleteLaneCommand::undo() {
    if (!m_executed) {
        return;
    }
    auto& model = m_trackManager.getPlaylistModel();
    const PlaylistLaneID restored = model.createLaneWithId(m_laneId, m_name);
    if (PlaylistLane* lane = model.getLane(restored)) {
        // All of it, not only its name: mute, solo, level, colour, curves and the sound it is for. What the model keeps
        // itself (place, owner) is set below.
        PlaylistLane back = m_lane;
        back.index = lane->index;
        back.trackId = lane->trackId;
        *lane = std::move(back);
    }
    for (const auto& clip : m_clips) {
        model.addClip(restored, clip);
    }
    if (m_trackId != 0) {
        m_trackManager.attachLaneToTrack(m_trackId, restored);
        if (m_laneIdsIndex >= 0) {
            m_trackManager.moveLaneWithinTrack(m_trackId, restored, static_cast<size_t>(m_laneIdsIndex));
        }
        // detachLaneFromTrack reassigned activeLaneId to lanes.back(); put the
        // deleted lane back in charge when it was active before the delete.
        if (m_wasActiveLane) {
            if (Track* track = m_trackManager.getTrack(m_trackId)) {
                track->activeLaneId = restored;
            }
        }
    }
    if (m_playlistIndex >= 0) {
        model.moveLaneToIndex(restored, static_cast<size_t>(m_playlistIndex));
    }
    if (m_hadComp) {
        if (Track* t = m_trackManager.getTrack(m_trackId)) restoreComp(model, *t, m_compBefore);
    }
    m_trackManager.requestAudioGraphRebuild(GraphDirtyReason::TimelineChanged);
    m_executed = false;
}

void DeleteLaneCommand::redo() {
    if (m_executed) {
        return;
    }
    auto& model = m_trackManager.getPlaylistModel();
    if (m_trackId != 0) {
        m_trackManager.detachLaneFromTrack(m_trackId, m_laneId);
    }
    model.removeLane(m_laneId);
    repairComp();
    m_trackManager.requestAudioGraphRebuild(GraphDirtyReason::TimelineChanged);
    m_executed = true;
}

std::string DeleteLaneCommand::serialize() const {
    std::ostringstream oss;
    oss << "{"
        << "\"type\":\"delete_lane\","
        << "\"lane_id\":\"" << m_laneId.toString() << "\""
        << "}";
    return oss.str();
}

} // namespace Audio
} // namespace Aestra

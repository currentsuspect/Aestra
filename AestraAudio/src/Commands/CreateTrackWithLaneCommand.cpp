// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "Commands/CreateTrackWithLaneCommand.h"

#include "Models/TrackManager.h"

#include <sstream>

namespace Aestra {
namespace Audio {

CreateTrackWithLaneCommand::CreateTrackWithLaneCommand(TrackManager& trackManager, const std::string& name)
    : m_trackManager(trackManager), m_model(trackManager.getPlaylistModel()), m_name(name) {}

void CreateTrackWithLaneCommand::execute() {
    if (m_executed) {
        return;
    }

    // A new track's number is its place among TRACKS, not lanes: recording passes
    // create track-local lanes on existing tracks, so a lane-count would name the
    // next track past what is happening. FD-14: track vs lane are distinct.
    std::string trackName = m_name;
    if (trackName.empty()) {
        trackName = "Track " + std::to_string(m_trackManager.getTracks().size() + 1);
        m_name = trackName; // redo restores the same resolved name (not an empty default)
    }

    // Identity-stable lane restore, same rule as CreateLaneCommand: a
    // CommandTransaction replays execute() after an undo, and its clip member
    // still holds the ORIGINAL lane id — a fresh id would silently drop the
    // clip onto a lane that no longer exists.
    m_laneId = m_model.createLaneWithId(m_laneId, trackName);
    if (!m_laneId.isValid()) {
        return;
    }
    // FD-14 ownership: a track carries its routing, its own channel preserves the pairing. Without one,
    // track->channelId stays MASTER (0), getChannelById() finds no MixerChannel, and record arm is a silent
    // no-op (nothing to capture onto, no monitor channel). The app's other track-creation path does the same.
    auto* channel = m_trackManager.addChannel(trackName);
    m_channelId = channel ? channel->getChannelId() : MASTER_MIXER_CHANNEL_ID;
    m_trackId = m_trackManager.createTrack(m_laneId, trackName, m_channelId);
    if (m_trackId == 0) {
        // Lane created but the track mint failed: roll back so execute() is
        // atomic — no half of the pair may outlive the other.
        if (channel)
            m_trackManager.removeChannelById(m_channelId);
        m_channelId = MASTER_MIXER_CHANNEL_ID;
        m_model.removeLane(m_laneId);
        m_laneId = PlaylistLaneID{};
        return;
    }
    m_executed = true;
}

void CreateTrackWithLaneCommand::undo() {
    if (!m_executed) {
        return;
    }
    if (m_trackId != 0) {
        // Track first: detaches its owned lanes, then the lane itself goes.
        m_trackManager.removeTrack(m_trackId);
        m_trackId = 0;
    }
    if (m_channelId != MASTER_MIXER_CHANNEL_ID) {
        m_trackManager.removeChannelById(m_channelId); // the channel this execute() created; id kept for redo
    }
    m_model.removeLane(m_laneId);
    m_executed = false;
}

void CreateTrackWithLaneCommand::redo() {
    if (m_executed) {
        return;
    }
    m_laneId = m_model.createLaneWithId(m_laneId, m_name);
    if (!m_laneId.isValid()) {
        return;
    }
    // Reuse the same channel id across redo (like the lane id): routing commands recorded after creation store
    // this channel id, so undo+redo must not renumber it (SetMainOutputCommand/AddSendCommand would dangle).
    MixerChannel* channel = m_channelId != MASTER_MIXER_CHANNEL_ID
        ? m_trackManager.addChannelWithId(m_name.empty() ? "Channel" : m_name, m_channelId)
        : m_trackManager.addChannel(m_name.empty() ? "Channel" : m_name);
    m_channelId = channel ? channel->getChannelId() : MASTER_MIXER_CHANNEL_ID;
    m_trackId = m_trackManager.createTrack(m_laneId, m_name, m_channelId);
    m_executed = true;
}

std::string CreateTrackWithLaneCommand::serialize() const {
    std::ostringstream oss;
    oss << "{"
        << "\"type\":\"create_track_lane\","
        << "\"name\":\"" << m_name << "\","
        << "\"lane_id\":\"" << m_laneId.toString() << "\""
        << "}";
    return oss.str();
}

} // namespace Audio
} // namespace Aestra
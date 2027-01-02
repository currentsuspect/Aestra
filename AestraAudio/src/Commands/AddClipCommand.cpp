#include "Commands/AddClipCommand.h"

#include "AestraAudio.h"
#include <sstream>

namespace Aestra {
namespace Audio {

AddClipCommand::AddClipCommand(PlaylistModel& playlist, PlaylistLaneID laneId, const ClipInstance& clip)
    : m_playlist(playlist), m_laneId(laneId), m_clip(clip) {}

void AddClipCommand::execute() {
    if (m_executed)
        return;

    // Ensure unique ID if not already valid
    if (!m_clip.id.isValid()) {
        m_clip.id = ClipInstanceID::generate();
    }

    const ClipInstanceID addedId = m_playlist.addClip(m_laneId, m_clip);
    m_executed = addedId.isValid();
    // The tempo it was added at, for a redo after the tempo changed. A redo inside a transaction comes here too.
    if (m_executed && m_clip.atBpm <= 0.0)
        m_clip.atBpm = m_playlist.getBPM();
}

void AddClipCommand::undo() {
    if (!m_executed)
        return;

    m_playlist.removeClip(m_clip.id);
    m_executed = false;
}

void AddClipCommand::redo() {
    if (m_executed)
        return;

    // Re-add using the exact same ID so it restores state correctly
    const ClipInstanceID addedId = m_playlist.addClip(m_laneId, m_clip);
    m_executed = addedId.isValid();
}

std::string AddClipCommand::serialize() const {
    std::ostringstream oss;
    oss << "{"
        << "\"type\":\"add_clip\","
        << "\"lane_id\":\"" << m_laneId.toString() << "\","
        << "\"clip_id\":\"" << m_clip.id.toString() << "\","
        << "\"start_beat\":" << m_clip.startBeat << ","
        << "\"end_beat\":" << m_clip.endBeat()
        << "}";
    return oss.str();
}

} // namespace Audio
} // namespace Aestra

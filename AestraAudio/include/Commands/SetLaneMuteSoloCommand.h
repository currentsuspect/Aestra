// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Commands/ICommand.h"
#include "Models/TrackManager.h"

#include <string>

namespace Aestra {
namespace Audio {

enum class LaneFlag { Mute, Solo };

/**
 * @brief Mute or solo a timeline lane from its track header, undoably.
 *
 * The mixer (SetMuteCommand) and the Arsenal (SetUnitMuteCommand) already went through the history; the track header
 * wrote the lane directly, so Ctrl+Z skipped it. Every step re-requests the graph rebuild and the pattern-instance
 * refresh: lane mute and solo are baked into the scheduler's instance set, so without both the change is not heard.
 */
class SetLaneMuteSoloCommand : public ICommand {
public:
    SetLaneMuteSoloCommand(TrackManager& trackManager, PlaylistLaneID laneId, LaneFlag flag, bool value)
        : m_trackManager(trackManager), m_laneId(laneId), m_flag(flag), m_value(value) {}

    void execute() override {
        if (m_executed) return;
        PlaylistLane* lane = m_trackManager.getPlaylistModel().getLane(m_laneId);
        if (!lane) return;
        m_previous = flagOf(*lane);
        apply(m_value);
        m_executed = true;
    }

    void undo() override {
        if (!m_executed) return;
        apply(m_previous);
        m_executed = false;
    }

    void redo() override { execute(); }

    std::string getName() const override {
        if (m_flag == LaneFlag::Mute) return m_value ? "Mute Track" : "Unmute Track";
        return m_value ? "Solo Track" : "Unsolo Track";
    }
    size_t getSizeInBytes() const override { return sizeof(*this); }
    bool changesProjectState() const override { return true; }

private:
    bool& flagOf(PlaylistLane& lane) const { return m_flag == LaneFlag::Mute ? lane.muted : lane.solo; }

    void apply(bool value) {
        PlaylistLane* lane = m_trackManager.getPlaylistModel().getLane(m_laneId);
        if (!lane) return;
        flagOf(*lane) = value;
        m_trackManager.requestAudioGraphRebuild(GraphDirtyReason::TimelineChanged);
        m_trackManager.refreshTimelinePatternInstances();
        m_trackManager.markModified();
    }

    TrackManager& m_trackManager;
    PlaylistLaneID m_laneId;
    LaneFlag m_flag;
    bool m_value;
    bool m_previous = false;
    bool m_executed = false;
};

} // namespace Audio
} // namespace Aestra

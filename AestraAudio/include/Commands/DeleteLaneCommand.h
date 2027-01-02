// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "AestraUUID.h"
#include "Commands/CompSync.h"
#include "Commands/ICommand.h"
#include "Models/PlaylistModel.h"

namespace Aestra {
namespace Audio {

class TrackManager;

/// @p laneId is the track's own row and the rest are lanes of split sounds. It stays: its M and S cover them.
bool onlySoundsWouldStay(TrackManager& manager, const PlaylistLaneID& laneId);

/**
 * @brief Delete a lane and its clips (FD-14 phase-5 lane management).
 *
 * Owned take lanes are detached from their Track before removal; unowned
 * lanes are removed outright. Undo restores the lane with its ORIGINAL id,
 * position, and ownership (createLaneWithId + moveLaneToIndex +
 * moveLaneWithinTrack), so an undone deletion is identity-stable AND stays in
 * its playlist/track order. Deleting a lane does not delete its patterns —
 * same policy as Delete Clip.
 */
class DeleteLaneCommand : public ICommand {
public:
    DeleteLaneCommand(TrackManager& trackManager, PlaylistLaneID laneId);
    ~DeleteLaneCommand() override = default;

    void execute() override;
    void undo() override;
    void redo() override;

    std::string getName() const override { return "Delete Lane"; }
    size_t getSizeInBytes() const override { return sizeof(*this) + (m_clips.size() + m_compBefore.clips.size()) * sizeof(ClipInstance); }
    bool changesProjectState() const override { return true; }

    std::string serialize() const override;
    std::string type() const override { return "delete_lane"; }

    static std::shared_ptr<ICommand> deserialize(PlaylistModel& model, const std::string& data);

private:
    void repairComp();
    TrackManager& m_trackManager;
    PlaylistLaneID m_laneId;
    std::string m_name;
    PlaylistLane m_lane; ///< as it was, without its clips
    uint64_t m_trackId{0};
    std::vector<ClipInstance> m_clips;
    int m_playlistIndex{-1};
    int m_laneIdsIndex{-1};
    bool m_wasActiveLane{false};
    // Comping (SPEC-022): the track's comp as it was, so undo gives back the master, the pieces and the mute flags.
    bool m_hadComp{false};
    bool m_wasMaster{false};
    CompSnapshot m_compBefore;
    bool m_executed = false;
};

} // namespace Audio
} // namespace Aestra

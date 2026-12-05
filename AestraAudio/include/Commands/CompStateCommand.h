// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// The comp half of a gesture that already moved something else. Comping (SPEC-022) is stored on the Track — ranges
// keyed by lane id, the master lane, its derived clips and the takes' mutes — so a move that makes the comp follow a
// clip changes state that no clip command owns. This restores a snapshot the caller captured before the gesture, and
// it restores the OTHER snapshot on redo, so the whole thing undoes in one step next to the MoveClipCommand it
// travelled with.

#pragma once

#include "CompSync.h"
#include "ICommand.h"

#include <string>
#include <utility>

namespace Aestra {
namespace Audio {

class CompStateCommand : public ICommand {
public:
    CompStateCommand(PlaylistModel& playlist, TrackManager& tracks, uint64_t trackId, CompSnapshot before, CompSnapshot after)
        : m_playlist(playlist), m_tracks(tracks), m_trackId(trackId), m_before(std::move(before)),
          m_after(std::move(after)) {}

    void execute() override { apply(m_after); }
    void undo() override { apply(m_before); }
    void redo() override { apply(m_after); }

    // Part of a "Move Clip" step: the move is what the user did, and the comp followed it.
    std::string getName() const override { return "Move Clip"; }

    size_t getSizeInBytes() const override { return sizeof(*this); }
    bool changesProjectState() const override { return true; }

    /// The snapshot this command would restore on undo, for callers that want to report the difference.
    const CompSnapshot& before() const { return m_before; }
    const CompSnapshot& after() const { return m_after; }

private:
    void apply(const CompSnapshot& state) {
        if (Track* track = m_tracks.getTrack(m_trackId)) restoreComp(m_playlist, *track, state);
    }

    PlaylistModel& m_playlist;
    TrackManager& m_tracks;
    uint64_t m_trackId;
    CompSnapshot m_before;
    CompSnapshot m_after;
};

} // namespace Audio
} // namespace Aestra

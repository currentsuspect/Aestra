// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// Copy a stretch of song time and paste it somewhere else (owner, 26 Dec 2026): the clips under the timeline's
// selection, on every track, cut to its edges.

#include "Commands/AddClipCommand.h"
#include "Commands/AttachLaneToTrackCommand.h"
#include "Commands/CreateLaneCommand.h"
#include "Commands/MacroCommand.h"
#include "Commands/RemoveClipCommand.h"
#include "Commands/SetCompRangeCommand.h"
#include "Commands/SplitClipCommand.h"
#include "Models/TrackManager.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace Aestra::Audio {

struct TimeCopy {
    struct Piece {
        ClipInstance clip; ///< startBeat counts from the start of the stretch
        PlaylistLaneID lane;
    };
    double lengthBeats = 0.0;
    std::vector<Piece> pieces;

    bool empty() const { return pieces.empty(); }
};

/// The part of `clip` between two beats, reading its notes or audio from the matching place. A cut edge has no fade.
inline ClipInstance clipBetween(ClipInstance clip, double start, double end, double bpm) {
    const double before = std::max(0.0, start - clip.startBeat);
    if (before > 0.0) clip.edits.fadeInBeats = 0.0f;
    if (clip.endBeat() > end) clip.edits.fadeOutBeats = 0.0f;
    const double last = std::min(end, clip.endBeat());
    clip.startBeat += before;
    clip.durationBeats = last - clip.startBeat;
    clip.sourceOffset += before;
    if (clip.durationSeconds > 0.0) { // audio: seconds are what plays, and a varispeed clip reads them faster
        const double secondsPerBeat = 60.0 / std::max(1.0, bpm);
        const double speed = static_cast<double>(clip.edits.effectiveVarispeed());
        clip.sourceOffsetSeconds += before * secondsPerBeat * speed;
        clip.durationSeconds = clip.durationBeats * secondsPerBeat / speed;
    }
    return clip;
}

/// A copied piece at the song's tempo now. Audio keeps its time, so at a faster tempo it needs more beats: it is cut
/// where the piece ended, and never runs into what follows the paste.
inline ClipInstance pieceAtTempo(ClipInstance clip, double bpm) {
    if (clip.atBpm <= 0.0 || clip.atBpm == bpm || clip.durationSeconds <= 0.0 || clip.edits.followTempo)
        return clip;
    const double end = clip.endBeat();
    clip.durationBeats *= bpm / clip.atBpm;
    clip.sourceOffset = clip.sourceOffsetSeconds * bpm / 60.0;
    clip.atBpm = bpm;
    return clipBetween(clip, clip.startBeat, end, bpm);
}

/// What the song has between two beats, on @p only those lanes when any are named. Of a comped track, what is heard: its
/// takes are not copied one by one, unless a take is what was named.
inline TimeCopy copyTime(TrackManager& manager, double start, double end, const std::vector<PlaylistLaneID>& only = {}) {
    TimeCopy copy;
    copy.lengthBeats = end - start;
    const double bpm = manager.getPlaylistModel().getBPM();
    manager.getPlaylistModel().withLanes([&](const std::vector<PlaylistLane>& lanes) {
        for (const auto& lane : lanes) {
            const auto named = [&](PlaylistLaneID id) { return std::find(only.begin(), only.end(), id) != only.end(); };
            if (!only.empty() && !named(lane.id)) continue;
            const Track* track = manager.getTrack(lane.trackId);
            if (track && track->compLaneId.isValid() && track->compLaneId != lane.id && (only.empty() || named(track->compLaneId))) continue;
            for (const auto& clip : lane.clips) {
                if (clip.startBeat >= end - 1e-6 || clip.endBeat() <= start + 1e-6) continue;
                copy.pieces.push_back({clipBetween(clip, start, end, bpm), lane.id});
                copy.pieces.back().clip.startBeat -= start;
            }
        }
        return 0;
    });
    return copy;
}

/// Puts a copied stretch down at `atBeat`, every clip on the track it came from, as one undo step. On those tracks it
/// takes the place of what was there; the other tracks are left alone. A comped track gets it as a new take, played there.
class PasteTimeCommand final : public ICommand {
public:
    PasteTimeCommand(TrackManager& manager, TimeCopy copy, double atBeat)
        : m_manager(manager), m_copy(std::move(copy)), m_at(std::max(0.0, atBeat)), m_macro("Paste") {}

    void execute() override {
        if (m_executed) return redo();
        m_executed = true;
        std::vector<PlaylistLaneID> lanes;
        for (const auto& piece : m_copy.pieces)
            if (std::find(lanes.begin(), lanes.end(), piece.lane) == lanes.end()) lanes.push_back(piece.lane);
        for (const auto& lane : lanes) pasteOn(lane);
    }
    void undo() override { m_macro.undo(); }
    void redo() override { m_macro.redo(); }

    std::string getName() const override { return "Paste"; }
    size_t getSizeInBytes() const override { return sizeof(*this) + m_macro.getSizeInBytes(); }
    bool changesProjectState() const override { return true; }
    /// False when none of the tracks it came from are there any more.
    bool isUndoable() const override { return !m_macro.empty(); }

private:
    void run(std::shared_ptr<ICommand> command) {
        command->execute();
        m_macro.addCommand(std::move(command));
    }

    void pasteOn(PlaylistLaneID laneId) {
        auto& playlist = m_manager.getPlaylistModel();
        const PlaylistLane* lane = playlist.getLane(laneId);
        if (!lane) return;
        const Track* track = m_manager.getTrack(lane->trackId);
        const uint64_t trackId = track ? track->trackId : 0;
        const bool comped = track && track->compLaneId.isValid();
        const double end = m_at + m_copy.lengthBeats;
        PlaylistLaneID target = laneId;
        if (comped) {
            auto create = std::make_shared<CreateLaneCommand>(playlist, lane->name);
            run(create);
            target = create->getLaneId();
            run(std::make_shared<AttachLaneToTrackCommand>(m_manager, trackId, target));
        } else {
            makeRoom(laneId, end);
        }
        for (const auto& piece : m_copy.pieces) {
            if (piece.lane != laneId) continue;
            ClipInstance clip = pieceAtTempo(piece.clip, playlist.getBPM());
            clip.id = ClipInstanceID::generate();
            clip.startBeat += m_at;
            run(std::make_shared<AddClipCommand>(playlist, target, clip));
        }
        if (comped) run(std::make_shared<SetCompRangeCommand>(m_manager, trackId, m_at, end, target));
    }

    void makeRoom(PlaylistLaneID laneId, double end) {
        auto& playlist = m_manager.getPlaylistModel();
        const auto clips = [&] { return playlist.getLane(laneId)->clips; }; // a copy: the commands change the lane
        for (const double edge : {m_at, end})
            for (const auto& clip : clips())
                if (clip.startBeat < edge - 1e-6 && clip.endBeat() > edge + 1e-6)
                    run(std::make_shared<SplitClipCommand>(playlist, clip.id, edge));
        for (const auto& clip : clips())
            if (clip.startBeat >= m_at - 1e-6 && clip.endBeat() <= end + 1e-6) run(std::make_shared<RemoveClipCommand>(playlist, clip.id));
    }

    TrackManager& m_manager;
    TimeCopy m_copy;
    double m_at;
    MacroCommand m_macro;
    bool m_executed{false};
};

} // namespace Aestra::Audio

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "CommandTransaction.h"
#include "MoveClipCommand.h"
#include "SetClipEditsCommand.h"
#include "TrimClipCommand.h"
#include "../Models/SourceManager.h"
#include "../Models/TempoFollow.h"
#include "../Models/TrackManager.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Aestra {
namespace Audio {

/**
 * @brief What the timeline's Stretch, Slip and Brush tools do to clips, apart from any screen. Each is one undo step.
 */
namespace ClipTools {

constexpr double kMinBeats = 0.1; ///< the shortest a clip may be made, as when trimming

/// The clip as Stretch would leave it. The same part of the recording is heard, over a new length.
struct Stretched {
    ClipEdits edits;
    double startBeat = 0.0, beats = 0.0;
};

/**
 * @brief Work out a stretch: drag one end of @p clip to @p beat, the other end staying where it is.
 *
 * Keeping the pitch, the clip is told how many beats its audio is, which is what Follow tempo runs on: it goes on being
 * that many beats when the song's tempo changes. Otherwise its Speed changes, and its pitch with it. A recording plays
 * at a quarter to four times its speed, so a drag beyond that stops at the limit.
 */
inline Stretched stretch(const ClipInstance& clip, bool leftEnd, double beat, bool keepPitch, double songBpm) {
    const double end = clip.startBeat + clip.durationBeats;
    double wanted = std::max(kMinBeats, leftEnd ? end - std::max(0.0, beat) : beat - clip.startBeat);
    Stretched made{clip.edits, clip.startBeat, clip.durationBeats};
    const double by = clip.durationBeats / wanted; // how much faster it has to play
    if (keepPitch) {
        const double rate = clip.edits.tempoStretch * by;
        made.edits.followTempo = true;
        made.edits.tempoBpm = static_cast<float>(songBpm / std::clamp(rate, static_cast<double>(TempoFollow::kMinStretch),
                                                                      static_cast<double>(TempoFollow::kMaxStretch)));
        made.edits.tempoStretch = TempoFollow::stretchAt(made.edits.tempoBpm, songBpm);
    } else {
        made.edits.playbackRate = std::clamp(static_cast<float>(clip.edits.playbackRate * by), 0.25f, 4.0f);
    }
    // The length comes from the speed it ended up with, so the clip never ends early or runs past its audio.
    made.beats = clip.durationBeats * clip.edits.effectiveVarispeed() / made.edits.effectiveVarispeed();
    if (leftEnd) made.startBeat = std::max(0.0, end - made.beats);
    return made;
}

/// Stretch an audio clip by one of its ends. False when nothing changed, or it is not audio.
inline bool stretchClip(TrackManager& tracks, const ClipInstanceID& id, bool leftEnd, double beat, bool keepPitch) {
    PlaylistModel& playlist = tracks.getPlaylistModel();
    const ClipInstance* clip = playlist.getClip(id);
    if (!clip || !playlist.isAudioClip(*clip) || !(playlist.getBPM() > 0.0)) return false;
    const Stretched to = stretch(*clip, leftEnd, beat, keepPitch, playlist.getBPM());
    if (std::abs(to.beats - clip->durationBeats) < 1e-6) return false;

    const double start = clip->startBeat;
    auto& history = tracks.getCommandHistory();
    history.beginTransaction(std::make_shared<CommandTransaction>("Stretch Clip"));
    // Edits first: the trim works its seconds out from the clip's speed. Only its end is trimmed, and then it is moved:
    // trimming the start would skip into the recording.
    history.pushAndExecute(std::make_shared<SetClipEditsCommand>(playlist, id, to.edits));
    history.pushAndExecute(std::make_shared<TrimClipCommand>(playlist, id, -1.0, start + to.beats));
    if (to.startBeat != start) history.pushAndExecute(std::make_shared<MoveClipCommand>(playlist, id, to.startBeat));
    history.commitTransaction();
    tracks.markModified();
    return true;
}

/**
 * @brief Where Brush puts copies while the pointer is held from beat @p from to beat @p to: end to end in both
 * directions from the first, leaving out any that would land on a clip already in @p lane.
 */
inline std::vector<double> brushStarts(const std::vector<ClipInstance>& lane, double beats, double from, double to) {
    std::vector<double> starts;
    if (!(beats > 1e-6) || !std::isfinite(from) || !std::isfinite(to)) return starts;
    const long steps = static_cast<long>(std::floor((to - from) / beats));
    for (long n = 0;; n += steps < 0 ? -1 : 1) {
        const double start = from + static_cast<double>(n) * beats;
        const bool taken = std::any_of(lane.begin(), lane.end(), [&](const ClipInstance& c) {
            return start < c.endBeat() - 1e-6 && start + beats > c.startBeat + 1e-6;
        });
        if (start >= -1e-9 && !taken) starts.push_back(std::max(0.0, start));
        if (n == steps) return starts;
    }
}

/// Moves what is heard inside one clip; its place and length on the timeline stay. Offsets are the model's own pair:
/// seconds into the recording for audio, beats into the pattern for notes.
class SlipClipCommand final : public ICommand {
public:
    SlipClipCommand(PlaylistModel& model, ClipInstanceID id, double seconds, double beats)
        : m_model(model), m_id(id), m_seconds(seconds), m_beats(beats) {}
    void execute() override { if (!m_executed) m_executed = swap(); }
    void undo() override { if (m_executed) m_executed = !swap(); }
    void redo() override { execute(); }
    std::string getName() const override { return "Slip Clip"; }
    size_t getSizeInBytes() const override { return sizeof(*this); }
    bool changesProjectState() const override { return true; }

private:
    bool swap() {
        ClipInstance* clip = m_model.getClip(m_id);
        if (!clip) return false;
        std::swap(clip->sourceOffsetSeconds, m_seconds);
        std::swap(clip->sourceOffset, m_beats);
        return true;
    }
    PlaylistModel& m_model;
    ClipInstanceID m_id;
    double m_seconds, m_beats;
    bool m_executed = false;
};

/// The offsets Slip would leave a clip with.
struct Slipped { double seconds = 0.0, beats = 0.0; };

/**
 * @brief Work out a slip of @p clip's contents by @p beats of the song: positive drags the sound later, as the pointer goes right.
 *
 * Audio stops at either end of its recording, so a slip never brings silence in. A pattern repeats, so its notes go
 * round. Nothing when the clip has nothing to slip.
 */
inline std::optional<Slipped> slip(TrackManager& tracks, const ClipInstance& clip, double beats) {
    const PlaylistModel& playlist = tracks.getPlaylistModel();
    const PatternSource* pattern = tracks.getPatternManager().getPattern(clip.patternId);
    if (!pattern || !std::isfinite(beats)) return std::nullopt;
    double seconds = clip.sourceOffsetSeconds, offset = clip.sourceOffset;
    if (const auto* audio = std::get_if<AudioSlicePayload>(&pattern->payload)) {
        const ClipSource* source = tracks.getSourceManager().getSource(audio->audioSourceId);
        if (!source) return std::nullopt;
        const double rate = clip.edits.effectiveVarispeed(), beat = playlist.beatToSeconds(1.0);
        const double room = source->getDurationSeconds() - clip.durationBeats * beat * rate;
        seconds = std::clamp(seconds - beats * beat * rate, 0.0, std::max({0.0, room, seconds}));
        offset = seconds / beat;
    } else {
        if (!(pattern->lengthBeats > 0.0)) return std::nullopt;
        offset = std::fmod(offset - beats, pattern->lengthBeats);
        if (offset < 0.0) offset += pattern->lengthBeats;
    }
    return Slipped{seconds, offset};
}

/// Slip a clip as one undo step. False when nothing moved.
inline bool slipClip(TrackManager& tracks, const ClipInstanceID& id, double beats) {
    PlaylistModel& playlist = tracks.getPlaylistModel();
    const ClipInstance* clip = playlist.getClip(id);
    const auto to = clip ? slip(tracks, *clip, beats) : std::nullopt;
    if (!to || (std::abs(to->seconds - clip->sourceOffsetSeconds) < 1e-9 && std::abs(to->beats - clip->sourceOffset) < 1e-9))
        return false;
    tracks.getCommandHistory().pushAndExecute(std::make_shared<SlipClipCommand>(playlist, id, to->seconds, to->beats));
    tracks.markModified();
    return true;
}

} // namespace ClipTools
} // namespace Audio
} // namespace Aestra

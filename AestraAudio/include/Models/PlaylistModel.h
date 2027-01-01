// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <atomic>

#include "../AestraUUID.h"
#include "Playback/PatternRepeat.h"
#include "AudioPiecesRuntime.h"
#include "ClipInstance.h"
#include "CrossfadeResolve.h"
#include "PatternManager.h"
#include "PlaylistRuntimeSnapshot.h"
#include "SourceManager.h"
#include "TempoFollow.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <unordered_map>
#include <vector>

namespace Aestra {
namespace Audio {

/**
 * @brief A single lane (row) in the playlist
 */
struct PlaylistLane {
    /** @brief Stable lane identifier. */
    PlaylistLaneID id;
    /** @brief User-facing lane name. */
    std::string name;
    /** @brief Zero-based lane index. */
    int index = 0;
    /** @brief Clips currently placed on the lane. */
    std::vector<ClipInstance> clips;
    /** @brief Owning Track's stable id (FD-14). 0 = unowned/legacy until the
     *  loader migration assigns ownership. Never derived from lane index. */
    uint64_t trackId{0};

    /** @brief Lane volume multiplier. */
    float volume{1.0f};
    /** @brief Lane pan value. */
    float pan{0.0f};
    /** @brief Lane mute state. */
    bool muted{false};
    /** @brief Lane solo state. */
    bool solo{false};
    /** @brief Lane color shown in the UI. */
    uint32_t colorRGBA{0xFFFFFFFF};
    /** @brief Automation curves attached to the lane. */
    std::vector<AutomationCurve> automationCurves;

    /** @brief Construct an empty lane. */
    PlaylistLane() = default;
    /** @brief Construct a lane with an explicit display index. */
    explicit PlaylistLane(int idx) : index(idx) { id = PlaylistLaneID::generate(); }
};

struct MidiClipPlaybackInstance {
    ClipInstanceID clipId; ///< Which clip this is: keeps its scheduler slot across a live reschedule.
    PatternID patternId;
    double startBeat{0.0};
    double sourceOffsetBeats{0.0};
    double durationBeats{0.0};
    /// The pattern's length when scheduled: a clip longer than it repeats it every this many beats (V82-T3).
    double patternLengthBeats{0.0};

    bool isValid() const { return patternId.isValid() && durationBeats > 0.0; }
    double patternStartBeat() const { return startBeat - sourceOffsetBeats; }
    double endBeat() const { return startBeat + durationBeats; }
};

/**
 * @brief Where in a pattern the arrangement playhead is, via the clip playing that pattern.
 *
 * The piano roll's X axis is pattern-local; the transport reports arrangement beats. During
 * timeline playback the panel used to park its playhead at 0 because it resolved no clip
 * (SPEC 3 §2.1). This resolves one: the first clip of @p pattern whose span contains
 * @p arrangementBeat. The result is measured from the clip's pattern start (clip start - source
 * offset), the same origin the pattern scheduler emits that clip's notes from, and wraps every
 * pattern length as the clip repeats its pattern (V82-T3), so the playhead sits on what is audible.
 * Nothing when no clip of the pattern is under the playhead.
 */
inline std::optional<double> patternLocalBeatAt(const std::vector<MidiClipPlaybackInstance>& instances,
                                                PatternID pattern, double arrangementBeat) {
    for (const auto& instance : instances) {
        if (instance.patternId == pattern && instance.isValid() && arrangementBeat >= instance.startBeat &&
            arrangementBeat < instance.endBeat()) {
            const double local = arrangementBeat - instance.patternStartBeat();
            return instance.patternLengthBeats > 0.0 ? std::fmod(local, instance.patternLengthBeats) : local;
        }
    }
    return std::nullopt;
}

/**
 * @brief The instance of @p pattern a pattern-local beat should land in.
 *
 * The instance containing @p hintArrangementBeat (the playhead now); failing that, the one
 * containing @p secondHintArrangementBeat (where the playhead was last in this pattern — it
 * can go stale when that clip is deleted, so it is only a fallback); failing that, the one
 * containing @p thirdHintArrangementBeat (the clip the editor was opened from). Nothing when
 * no hint is inside a clip of this pattern — callers must not guess a different clip than
 * the one being edited.
 */
inline const MidiClipPlaybackInstance*
patternInstanceForHint(const std::vector<MidiClipPlaybackInstance>& instances, PatternID pattern,
                       double hintArrangementBeat, std::optional<double> secondHintArrangementBeat = std::nullopt,
                       std::optional<double> thirdHintArrangementBeat = std::nullopt) {
    const auto containing = [&instances, pattern](double beat) {
        for (const auto& instance : instances) {
            if (instance.patternId == pattern && instance.isValid() && beat >= instance.startBeat &&
                beat < instance.endBeat()) {
                return &instance;
            }
        }
        return static_cast<const MidiClipPlaybackInstance*>(nullptr);
    };
    if (const auto* found = containing(hintArrangementBeat)) {
        return found;
    }
    if (secondHintArrangementBeat) {
        if (const auto* found = containing(*secondHintArrangementBeat)) {
            return found;
        }
    }
    return thirdHintArrangementBeat ? containing(*thirdHintArrangementBeat) : nullptr;
}

/**
 * @brief Inverse of patternLocalBeatAt: the song beat of a pattern-local beat, inside the
 *        instance picked by patternInstanceForHint.
 *
 * The forward mapping measures from the clip's pattern start and wraps every pattern
 * length, so the inverse jumps by whole pattern lengths to the first repetition that can
 * enter the clip (a source-offset clip starts mid-pattern, so local beat 0 can sit several
 * passes later — a loader offset can exceed any fixed try count, so the pass count is
 * calculated, not searched). Nothing when that candidate still misses the clip (a short
 * clip that cannot hold the beat) or when no hint picks an instance.
 */
inline std::optional<double>
arrangementBeatForPatternBeat(const std::vector<MidiClipPlaybackInstance>& instances, PatternID pattern,
                              double localBeat, double hintArrangementBeat,
                              std::optional<double> secondHintArrangementBeat = std::nullopt,
                              std::optional<double> thirdHintArrangementBeat = std::nullopt) {
    const auto* instance = patternInstanceForHint(instances, pattern, hintArrangementBeat, secondHintArrangementBeat,
                                                  thirdHintArrangementBeat);
    if (!instance) {
        return std::nullopt;
    }
    const double base = instance->patternStartBeat() + localBeat;
    const double len = instance->patternLengthBeats;
    if (!(len > 0.0)) {
        return (base >= instance->startBeat && base < instance->endBeat()) ? std::optional<double>(base) : std::nullopt;
    }
    // The calculated candidate can land a rounding hair below the clip start (0.1 - 8 + 8
    // is 0.09999999999999964 in doubles); validate the next repetition too before refusing.
    const double first = base + std::ceil((instance->startBeat - base) / len) * len;
    for (const double candidate : {first, first + len}) {
        if (candidate >= instance->startBeat && candidate < instance->endBeat()) {
            return candidate;
        }
    }
    return std::nullopt;
}

/**
 * @brief A pattern-local loop zone [start, end) as song beats, in the hinted instance.
 *
 * The start goes through arrangementBeatForPatternBeat; the end keeps the zone's length
 * from there, clamped to the clip's end (a zone ending at the pattern's end can map past a
 * shorter clip). Nothing when the zone's start has no landing spot, or clamping empties it.
 */
inline std::optional<std::pair<double, double>>
arrangementLoopZoneBeatAt(const std::vector<MidiClipPlaybackInstance>& instances, PatternID pattern, double localStart,
                          double localEnd, double hintArrangementBeat,
                          std::optional<double> secondHintArrangementBeat = std::nullopt,
                          std::optional<double> thirdHintArrangementBeat = std::nullopt) {
    const auto* instance = patternInstanceForHint(instances, pattern, hintArrangementBeat, secondHintArrangementBeat,
                                                  thirdHintArrangementBeat);
    if (!instance) {
        return std::nullopt;
    }
    const auto start = arrangementBeatForPatternBeat(instances, pattern, localStart, hintArrangementBeat,
                                                     secondHintArrangementBeat, thirdHintArrangementBeat);
    if (!start) {
        return std::nullopt;
    }
    const double end = std::min(instance->endBeat(), *start + std::max(0.0, localEnd - localStart));
    if (!(end > *start)) {
        return std::nullopt;
    }
    return std::make_pair(*start, end);
}

/**
 * @brief Prune a MIDI pattern to a temporal region, making it a truthful
 *        self-contained pattern (#786).
 *
 * Drops notes fully outside [regionStart, regionStart + regionBeats),
 * re-anchors straddling notes at the region start, clamps tails to the region
 * end, and rebases the result to local origin (the pattern's lengthBeats
 * becomes the region length). Without this, a split's second half carried the
 * whole original pattern and only the engine's playback filter kept it honest
 * — the editor showed notes/units that could never sound.
 *
 * @return true when the pattern was pruned (valid MIDI pattern).
 */
inline bool prunePatternToRegion(PatternManager* patternManager, PatternID patternId, double regionStart,
                                 double regionBeats) {
    if (!patternManager) {
        return false;
    }
    auto* pattern = patternManager->getPattern(patternId);
    if (!pattern || !pattern->isMidi() || regionBeats <= 0.0) {
        return false;
    }
    const double regionEnd = regionStart + regionBeats;
    auto& notes = pattern->getMidiNotes();
    std::vector<MidiNote> kept;
    kept.reserve(notes.size());
    // A clip longer than its pattern plays it again and again, so the region can lie in a later pass, or span several.
    const double length = pattern->lengthBeats;
    const bool repeats = PatternRepeat::repeats(length, regionEnd);
    const auto passes = PatternRepeat::inSource(length, regionStart, regionEnd);
    for (int64_t pass = passes.first; pass <= passes.last; ++pass) {
        const double passStart = repeats ? static_cast<double>(pass) * length : 0.0;
        for (MidiNote note : notes) {
            if (repeats && note.startBeat >= length) continue; // past the pattern's end: never heard
            note.startBeat += passStart;
            const double noteEnd = note.startBeat + note.durationBeats;
            if (noteEnd <= regionStart || note.startBeat >= regionEnd) {
                continue;
            }
            if (note.startBeat < regionStart) {
                note.startBeat = regionStart;
                note.durationBeats = noteEnd - regionStart;
            }
            if (note.startBeat + note.durationBeats > regionEnd) {
                note.durationBeats = regionEnd - note.startBeat;
            }
            note.startBeat -= regionStart;
            kept.push_back(note);
        }
    }
    notes = std::move(kept);
    pattern->lengthBeats = regionBeats;
    return true;
}

/**
 * @brief Multi-lane playlist model with undo/redo support
 *
 * This is the canonical data model for the playlist (arrangement view).
 * All mutations should go through public methods to enable command tracking.
 */
class PlaylistModel {
public:
    /** @brief Callback type fired whenever a clip changes. */
    using ClipChangedCallback = std::function<void(const ClipInstanceID&)>;

    /** @brief Construct an empty playlist model. */
    PlaylistModel() = default;

    /**
     * @brief Create a new playlist lane.
     * @param name Optional user-facing lane name.
     * @return Identifier of the created lane.
     */
    PlaylistLaneID createLane(const std::string& name = "") {
        return createLaneWithId(PlaylistLaneID{}, name);
    }

    /**
     * @brief Create a lane restoring a serialized identity (#446).
     *
     * A valid, unused requested ID becomes the lane's ID; an invalid or taken
     * one falls back to the generated ID so old files keep loading.
     * @param requestedId Serialized lane ID to restore (invalid = generate).
     * @param name Lane display name.
     * @return The created lane's ID.
     */
    PlaylistLaneID createLaneWithId(const PlaylistLaneID& requestedId, const std::string& name = "") {
        std::unique_lock<std::shared_mutex> lock(m_mutex);

        PlaylistLane lane(static_cast<int>(m_lanes.size()));
        lane.name = name.empty() ? "Track " + std::to_string(lane.index + 1) : name;
        if (requestedId.isValid() && m_laneMap.find(requestedId) == m_laneMap.end()) {
            lane.id = requestedId;
        }

        PlaylistLaneID id = lane.id;
        m_lanes.push_back(std::move(lane));
        m_laneMap[id] = m_lanes.size() - 1;

        return id;
    }

    /**
     * @brief Put a removed lane back whole: its id, its clips (each found by id again), its curves, and its place.
     *
     * Writing a saved lane over a new one through getLane() leaves its clips unknown to getClip and removeClip.
     * The lane comes back unowned; restoring its Track claims it.
     * @param at The place it had, or -1 for last.
     */
    PlaylistLaneID restoreLane(const PlaylistLane& saved, int at) {
        const PlaylistLaneID id = createLaneWithId(saved.id, saved.name);
        {
            std::unique_lock<std::shared_mutex> lock(m_mutex);
            auto& lane = m_lanes[m_laneMap[id]];
            const int index = lane.index;
            lane = saved;
            lane.id = id;
            lane.index = index;
            lane.trackId = 0;
            for (auto& clip : lane.clips) {
                m_clipLaneMap[clip.id] = id;
                setStretchUnlocked(clip);
                if (clip.edits.followTempo && clip.durationSeconds > 0.0)
                    clip.durationSeconds = beatToSeconds(clip.durationBeats) / clip.edits.effectiveVarispeed();
                bringToThisTempoUnlocked(clip);
            }
        }
        if (at >= 0) moveLaneToIndex(id, static_cast<size_t>(at));
        return id;
    }

    /**
     * @brief Get a mutable lane by identifier.
     * @param id Lane identifier to look up.
     * @return Pointer to the lane, or nullptr when missing.
     */
    PlaylistLane* getLane(const PlaylistLaneID& id) {
        std::unique_lock<std::shared_mutex> lock(m_mutex);
        auto it = m_laneMap.find(id);
        if (it == m_laneMap.end())
            return nullptr;
        return &m_lanes[it->second];
    }

    /**
     * @brief Run a read-only visitor over all lanes under the lane lock.
     *
     * FD-16 automation-presence aggregation uses this; keeps m_lanes private
     * without copying lane data per query.
     */
    template <typename Fn>
    auto withLanes(Fn&& fn) const {
        std::shared_lock<std::shared_mutex> lock(m_mutex);
        return fn(m_lanes);
    }

    /**
     * @brief Get the number of playlist lanes.
     * @return Lane count.
     */
    size_t getLaneCount() const {
        std::unique_lock<std::shared_mutex> lock(m_mutex);
        return m_lanes.size();
    }

    /** @brief Return whether any unmuted Playlist lane is currently soloed. */
    bool hasAudibleSoloLane() const {
        std::shared_lock<std::shared_mutex> lock(m_mutex);
        return std::any_of(m_lanes.begin(), m_lanes.end(),
                           [](const PlaylistLane& lane) { return lane.solo && !lane.muted; });
    }

    // === Clip Management ===

    /**
     * @brief Add a clip to a lane
     * @param laneId Target lane
     * @param clip Clip to add (ID will be generated if invalid)
     * @param at Place among the lane's clips; past the end adds it last. Later clips draw over earlier ones, so undoing
     *           a delete gives the place clipIndex() read, or the clip comes back on top of the ones that covered it.
     * @return The clip's ID
     */
    ClipInstanceID addClip(const PlaylistLaneID& laneId, const ClipInstance& clip, size_t at = SIZE_MAX) {
        std::unique_lock<std::shared_mutex> lock(m_mutex);

        auto it = m_laneMap.find(laneId);
        if (it == m_laneMap.end())
            return ClipInstanceID();

        ClipInstance newClip = clip;
        if (!newClip.id.isValid()) {
            newClip.id = ClipInstanceID::generate();
        }
        setStretchUnlocked(newClip);
        if (newClip.edits.followTempo && newClip.durationSeconds > 0.0) // its length is in beats (setBPM)
            newClip.durationSeconds = beatToSeconds(newClip.durationBeats) / newClip.edits.effectiveVarispeed();
        bringToThisTempoUnlocked(newClip);

        auto& clips = m_lanes[it->second].clips;
        clips.insert(clips.begin() + static_cast<std::ptrdiff_t>(std::min(at, clips.size())), newClip);
        m_clipLaneMap[newClip.id] = laneId;

        notifyClipChanged(newClip.id);
        return newClip.id;
    }

    /** @brief The clip's place among its lane's clips, SIZE_MAX if it is not there. */
    size_t clipIndex(const ClipInstanceID& clipId) const {
        std::shared_lock<std::shared_mutex> lock(m_mutex);
        const auto laneIt = m_clipLaneMap.find(clipId);
        const auto idx = laneIt == m_clipLaneMap.end() ? m_laneMap.end() : m_laneMap.find(laneIt->second);
        if (idx == m_laneMap.end()) return SIZE_MAX;
        const auto& clips = m_lanes[idx->second].clips;
        for (size_t i = 0; i < clips.size(); ++i)
            if (clips[i].id == clipId) return i;
        return SIZE_MAX;
    }

    /**
     * @brief Remove a clip by ID
     * @param clipId Clip identifier to erase.
     */
    void removeClip(const ClipInstanceID& clipId) {
        std::unique_lock<std::shared_mutex> lock(m_mutex);

        auto laneIt = m_clipLaneMap.find(clipId);
        if (laneIt == m_clipLaneMap.end())
            return;

        auto laneIdxIt = m_laneMap.find(laneIt->second);
        if (laneIdxIt == m_laneMap.end())
            return;

        auto& clips = m_lanes[laneIdxIt->second].clips;
        clips.erase(
            std::remove_if(clips.begin(), clips.end(), [&clipId](const ClipInstance& c) { return c.id == clipId; }),
            clips.end());

        m_clipLaneMap.erase(clipId);
        notifyClipChanged(clipId);
    }

    /**
     * @brief Get a clip by ID
     * @return Pointer to clip, or nullptr if not found
     */
    ClipInstance* getClip(const ClipInstanceID& clipId) {
        std::unique_lock<std::shared_mutex> lock(m_mutex);

        auto laneIt = m_clipLaneMap.find(clipId);
        if (laneIt == m_clipLaneMap.end())
            return nullptr;

        auto laneIdxIt = m_laneMap.find(laneIt->second);
        if (laneIdxIt == m_laneMap.end())
            return nullptr;

        for (auto& clip : m_lanes[laneIdxIt->second].clips) {
            if (clip.id == clipId)
                return &clip;
        }

        return nullptr;
    }

    /**
     * @brief Replace the editable playback properties for one clip instance.
     *
     * The mutation stays behind PlaylistModel's lock and emits the normal clip
     * change notification so the immutable audio graph is rebuilt off-thread.
     */
    bool setClipEdits(const ClipInstanceID& clipId, const ClipEdits& edits) {
        {
            std::unique_lock<std::shared_mutex> lock(m_mutex);
            auto* clip = getClipInternal(clipId);
            if (!clip) {
                return false;
            }
            clip->edits = edits;
            setStretchUnlocked(*clip);
            // #746 canonical invariant: durationSeconds == beatToSeconds(
            // durationBeats) / effectiveVarispeed. A rate/pitch edit that
            // skips this leaves the serializer's canonical field stale and
            // every reload re-derives a distorted span (a fitted clip at 0.5x
            // reloaded at double length). Mirror the trim/split discipline;
            // the field is audio-specific.
            if (isAudioClipUnlocked(*clip)) {
                clip->durationSeconds = beatToSeconds(clip->durationBeats) / clip->edits.effectiveVarispeed();
            }
        }
        notifyClipChanged(clipId);
        return true;
    }

    /** Replace the source pattern referenced by one clip instance. */
    bool setClipPattern(const ClipInstanceID& clipId, PatternID patternId) {
        if (!patternId.isValid()) {
            return false;
        }
        {
            std::unique_lock<std::shared_mutex> lock(m_mutex);
            auto* clip = getClipInternal(clipId);
            if (!clip) {
                return false;
            }
            clip->patternId = patternId;
            clip->sourceId = patternId.value;
        }
        notifyClipChanged(clipId);
        return true;
    }

    /**
     * @brief Find which lane a clip belongs to
     * @param clipId Clip identifier to resolve.
     * @return Owning lane identifier, or an invalid identifier when missing.
     */
    PlaylistLaneID findClipLane(const ClipInstanceID& clipId) const {
        std::unique_lock<std::shared_mutex> lock(m_mutex);

        auto it = m_clipLaneMap.find(clipId);
        if (it == m_clipLaneMap.end())
            return PlaylistLaneID();
        return it->second;
    }

    /**
     * @brief Check if a pattern ID is referenced by any clip in the playlist
     * @param patternId Pattern identifier to query.
     * @return True when any clip references the pattern.
     */
    bool isPatternUsed(PatternID patternId) const {
        std::shared_lock<std::shared_mutex> lock(m_mutex);
        for (const auto& lane : m_lanes) {
            for (const auto& clip : lane.clips) {
                if (clip.patternId == patternId)
                    return true;
            }
        }
        return false;
    }

    /**
     * @brief Set the duration of a clip
     * @param clipId Clip identifier to update.
     * @param duration New clip duration in beats.
     */
    void setClipDuration(const ClipInstanceID& clipId, double duration) {
        bool changed = false;
        {
            std::unique_lock<std::shared_mutex> lock(m_mutex);
            auto* clip = getClipInternal(clipId);
            if (!clip) {
                return;
            }

            clip->durationBeats = duration;
            if (isAudioClipUnlocked(*clip) && duration > 0.0) {
                clip->durationSeconds = beatToSeconds(duration) / clip->edits.effectiveVarispeed(); // #746
            }
            changed = true;
        }

        if (changed) {
            notifyClipChanged(clipId);
        }
    }

    /** @brief Where a clip sits and what it reads, for an undo step to put back with restoreClipSpan(). */
    ClipSpan clipSpan(const ClipInstanceID& clipId) const {
        std::shared_lock<std::shared_mutex> lock(m_mutex);
        ClipSpan span;
        if (const auto* clip = const_cast<PlaylistModel*>(this)->getClipInternal(clipId)) {
            span = {clip->startBeat,    clip->durationBeats,       clip->durationSeconds,
                    clip->sourceOffset, clip->sourceOffsetSeconds, m_bpm};
        }
        return span;
    }

    /**
     * @brief Put a clip back where clipSpan() found it, at the song's tempo now.
     *
     * The tempo can have changed since, and a tempo change is not an undo step. So an audio clip gets its length back in
     * seconds and its beats follow, as setBPM() would have left it; a clip that follows the tempo, and a pattern clip,
     * get their beats back.
     */
    void restoreClipSpan(const ClipInstanceID& clipId, const ClipSpan& span) {
        if (!(span.bpm > 0.0))
            return; // never captured
        {
            std::unique_lock<std::shared_mutex> lock(m_mutex);
            auto* clip = getClipInternal(clipId);
            if (!clip)
                return;
            clip->startBeat = span.startBeat;
            clip->durationBeats = span.durationBeats;
            clip->durationSeconds = span.durationSeconds;
            clip->sourceOffset = span.sourceOffset;
            clip->sourceOffsetSeconds = span.sourceOffsetSeconds;
            if (span.bpm != m_bpm && span.durationSeconds > 0.0 && isAudioClipUnlocked(*clip)) {
                if (!clip->edits.followTempo)
                    clip->durationBeats = span.durationBeats * m_bpm / span.bpm;
                else
                    clip->durationSeconds = beatToSeconds(clip->durationBeats) / clip->edits.effectiveVarispeed();
                clip->sourceOffset = secondsToBeatsUnlocked(span.sourceOffsetSeconds);
            }
        }
        notifyClipChanged(clipId);
    }

    /**
     * @brief Set the start beat of a clip
     * @param clipId Clip identifier to update.
     * @param startBeat New clip start beat.
     */
    void setClipStartBeat(const ClipInstanceID& clipId, double startBeat) {
        auto* clip = getClip(clipId);
        if (clip) {
            clip->startBeat = startBeat;
            notifyClipChanged(clipId);
        }
    }

    /**
     * @brief Move a clip to a new position (and optionally new lane)
     * @param clipId Clip to move
     * @param newStartBeat New start position
     * @param newLaneId New lane (optional, stays in current lane if invalid)
     */
    void moveClip(const ClipInstanceID& clipId, double newStartBeat,
                  const PlaylistLaneID& newLaneId = PlaylistLaneID()) {
        std::unique_lock<std::shared_mutex> lock(m_mutex);

        auto* clip = getClipInternal(clipId);
        if (!clip)
            return;

        // Store clip data
        ClipInstance clipCopy = *clip;
        clipCopy.startBeat = newStartBeat;

        // Check if we need to move to a different lane
        if (newLaneId.isValid()) {
            auto oldLaneIt = m_clipLaneMap.find(clipId);
            if (oldLaneIt != m_clipLaneMap.end() && oldLaneIt->second != newLaneId) {
                // Remove from old lane
                auto oldLaneIdxIt = m_laneMap.find(oldLaneIt->second);
                if (oldLaneIdxIt != m_laneMap.end()) {
                    auto& oldClips = m_lanes[oldLaneIdxIt->second].clips;
                    oldClips.erase(std::remove_if(oldClips.begin(), oldClips.end(),
                                                  [&clipId](const ClipInstance& c) { return c.id == clipId; }),
                                   oldClips.end());
                }

                // Add to new lane
                auto newLaneIdxIt = m_laneMap.find(newLaneId);
                if (newLaneIdxIt != m_laneMap.end()) {
                    m_lanes[newLaneIdxIt->second].clips.push_back(clipCopy);
                    m_clipLaneMap[clipId] = newLaneId;
                }

                notifyClipChanged(clipId);
                return;
            }
        }

        // Just update position
        clip->startBeat = newStartBeat;
        notifyClipChanged(clipId);
    }

    /**
     * @brief Split a clip at the given beat position
     * @param clipId Clip to split
     * @param splitBeat Beat position to split at
     * @return ID of the newly created clip (second part)
     */
    ClipInstanceID splitClip(const ClipInstanceID& clipId, double splitBeat) {
        std::unique_lock<std::shared_mutex> lock(m_mutex);

        auto* clip = getClipInternal(clipId);
        if (!clip)
            return ClipInstanceID();

        if (splitBeat <= clip->startBeat || splitBeat >= clip->endBeat()) {
            return ClipInstanceID(); // Invalid split position
        }

        auto laneIt = m_clipLaneMap.find(clipId);
        if (laneIt == m_clipLaneMap.end())
            return ClipInstanceID();

        auto laneIdxIt = m_laneMap.find(laneIt->second);
        if (laneIdxIt == m_laneMap.end())
            return ClipInstanceID();

        // Create new clip for second part
        ClipInstance newClip;
        newClip.id = ClipInstanceID::generate();
        newClip.name = clip->name;
        newClip.startBeat = splitBeat;
        newClip.durationBeats = clip->endBeat() - splitBeat;
        // Clone the pattern so split halves are independent (not instanced)
        // Per design philosophy: "Everything is independent by default"
        bool rebased = false;
        if (m_patternManager) {
            PatternID clonedId = m_patternManager->clonePattern(clip->patternId);
            if (clonedId.isValid()) {
                newClip.patternId = clonedId;
                // Prune + rebase the clone to its region so the second half is
                // a truthful, self-contained pattern (#786): notes fully
                // outside the region are dropped (no ghost units), straddling
                // notes re-anchor at the cut and are clamped to the region
                // end, and the pattern starts at its own origin. Without this
                // the clone carries the whole original pattern and only the
                // engine's region filter keeps playback honest — the editor
                // shows content the scheduler can never play.
                rebased = prunePatternToRegion(m_patternManager, clonedId,
                                               clip->sourceOffset + (splitBeat - clip->startBeat), newClip.durationBeats);
            } else {
                newClip.patternId = clip->patternId; // fallback: share if clone fails
            }
        } else {
            newClip.patternId = clip->patternId;
        }
        newClip.colorRGBA = clip->colorRGBA;
        newClip.sourceId = newClip.patternId.value; // legacy mirror of the referent; never read (F8/F9)
        // A rebased pattern starts at its own origin; the shared-pattern
        // fallback keeps the region-shifted offset (engine filter semantics).
        newClip.sourceOffset = rebased ? 0.0 : (clip->sourceOffset + (splitBeat - clip->startBeat));
        newClip.sourceOffsetSeconds = clip->sourceOffsetSeconds;
        newClip.edits = clip->edits;
        newClip.edits.fadeInBeats = 0.0f; // Clear fades at split point

        newClip.atBpm = m_bpm;

        // Trim original clip
        clip->durationBeats = splitBeat - clip->startBeat;
        clip->edits.fadeOutBeats = 0.0f;
        if (isAudioClipUnlocked(*clip)) {
            // Source-domain invariants under varispeed (#746): the second half
            // must start at splitOffsetSeconds * varispeed into the source and
            // both halves keep durationSeconds == beatToSeconds(durationBeats)
            // / varispeed, matching what the renderer reads.
            const double splitOffsetSeconds = beatToSeconds(splitBeat - clip->startBeat);
            const double varispeed = static_cast<double>(clip->edits.effectiveVarispeed());
            newClip.sourceOffsetSeconds = clip->sourceOffsetSeconds + splitOffsetSeconds * varispeed;
            clip->durationSeconds = beatToSeconds(clip->durationBeats) / varispeed;
            newClip.durationSeconds = beatToSeconds(newClip.durationBeats) / varispeed;
        }

        // Add new clip
        m_lanes[laneIdxIt->second].clips.push_back(newClip);
        m_clipLaneMap[newClip.id] = laneIt->second;

        notifyClipChanged(clipId);
        notifyClipChanged(newClip.id);

        return newClip.id;
    }

    // === Callbacks ===

    void setClipChangedCallback(ClipChangedCallback callback) { m_clipChangedCallback = std::move(callback); }

    // === Runtime Snapshot ===

    /**
     * @brief Build a runtime snapshot for audio rendering
     * @param patterns Pattern manager for MIDI patterns
     * @param sources Source manager for audio data
     * @return Runtime snapshot (nullptr if empty)
     */
    std::unique_ptr<PlaylistRuntimeSnapshot> buildRuntimeSnapshot(const PatternManager& patterns,
                                                                  const SourceManager& sources) const {
        // Use shared_lock for readers (audio thread) - allows concurrent reads
        std::shared_lock<std::shared_mutex> lock(m_mutex);

        if (m_lanes.empty()) {
            return nullptr;
        }

        auto snapshot = std::make_unique<PlaylistRuntimeSnapshot>();
        snapshot->lanes.reserve(m_lanes.size());
        snapshot->bpm = std::max(m_bpm, 1.0);
        snapshot->projectSampleRate = m_projectSampleRate;

        const double samplesPerBeat = (m_projectSampleRate * 60.0) / snapshot->bpm;

        const bool anyLaneSolo = std::any_of(m_lanes.begin(), m_lanes.end(),
                                             [](const PlaylistLane& lane) { return lane.solo && !lane.muted; });

        for (const auto& lane : m_lanes) {
            LaneRuntimeInfo laneInfo;
            laneInfo.clips.reserve(lane.clips.size());

            const bool laneAudible = !lane.muted && (!anyLaneSolo || lane.solo);

            for (const auto& clip : lane.clips) {
                ClipRuntimeInfo clipInfo;
                clipInfo.startTime = static_cast<uint64_t>(clip.startBeat * samplesPerBeat);
                clipInfo.duration = static_cast<uint64_t>(clip.durationBeats * samplesPerBeat);
                clipInfo.sourceStart = getClipSourceStartSamples(clip);
                clipInfo.gainLinear = std::isfinite(clip.edits.gainLinear) ? clip.edits.gainLinear : 1.0f;
                clipInfo.pan =
                    std::isfinite(clip.edits.pan) ? std::clamp(clip.edits.pan, -1.0f, 1.0f) : 0.0f;
                clipInfo.playbackRate = clip.edits.timeRate();
                std::shared_ptr<const AudioBufferData> reversedStretched;
                clipInfo.pitchSemitones =
                    std::isfinite(clip.edits.pitchSemitones)
                        ? std::clamp(clip.edits.pitchSemitones, ClipEdits::kMinPitchSemitones,
                                     ClipEdits::kMaxPitchSemitones)
                        : 0.0f;
                // Own fades, with any crossfade the clip takes part in laid over them (FD-94).
                const ResolvedFades fades = resolveClipFades(lane.clips, clip);
                clipInfo.fadeInSamples = static_cast<uint64_t>(fades.fadeInBeats * samplesPerBeat);
                clipInfo.fadeOutSamples = static_cast<uint64_t>(fades.fadeOutBeats * samplesPerBeat);
                clipInfo.fadeInShape = static_cast<uint8_t>(fades.fadeInShape);
                clipInfo.fadeOutShape = static_cast<uint8_t>(fades.fadeOutShape);
                clipInfo.isAudioClip = true;

                if (!laneAudible || clip.edits.muted) {
                    continue;
                }

                // Resolve audio data through pattern → AudioSlicePayload → source
                const AudioPieceList* pieces = nullptr; // a sliced clip plays as its pieces (AudioPiecesRuntime.h)
                const ClipSource* pieceSource = nullptr;
                if (clip.patternId.isValid()) {
                    auto* pattern = patterns.getPattern(clip.patternId);
                    if (pattern && pattern->isAudio()) {
                        clipInfo.mixerChannelId = pattern->getMixerChannelId();
                        auto& audioPayload = std::get<AudioSlicePayload>(pattern->payload);
                        if (auto* source = sources.getSource(audioPayload.audioSourceId)) {
                            if (audioPayload.pieces.active()) {
                                pieces = &audioPayload.pieces;
                                pieceSource = source;
                            }
                            // Phase 4 (F1): prefer the anti-aliased filtered copy when
                            // this clip is DOWNSAMPLED into the session and the copy is
                            // ready; otherwise the original buffer (pre-Phase-4 path).
                            // The filtered copy has its own sample rate (the source's, or the
                            // project's when stored decimated), read from the buffer just below,
                            // so the timing math is identical either way.
                            auto renderBuffer = source->getFilteredBufferFor(
                                static_cast<uint32_t>(m_projectSampleRate));
                            if (!renderBuffer) {
                                renderBuffer = source->getSharedBuffer();
                            }
                            // A clip that follows the tempo plays its stretched copy once that is made; until
                            // then the resampled original, which is in time but moves in pitch.
                            const auto* copy = source->getStretchedCopy(clip.edits.tempoStretch);
                            if (clip.edits.tempoStretch != 1.0f && copy && copy->audio) {
                                renderBuffer = copy->audio;
                                reversedStretched = copy->reversed;
                                clipInfo.playbackRate *= copy->speed / clip.edits.tempoStretch;
                            }
                            clipInfo.audioData = const_cast<AudioBufferData*>(renderBuffer.get());
                            clipInfo.sharedAudioData = renderBuffer;
                            if (clipInfo.audioData) {
                                clipInfo.sourceSampleRate = clipInfo.audioData->sampleRate;
                                clipInfo.sourceChannels = clipInfo.audioData->numChannels;
                            }
                        }
                    } else if (pattern && pattern->isMidi()) {
                        clipInfo.isAudioClip = false;
                    }
                }

                if (pieces && clipInfo.isValid()) {
                    AudioPiecesRuntime::appendSegments(clipInfo, *pieces, *pieceSource, m_projectSampleRate,
                                                       laneInfo.clips, reversedStretched);
                    continue;
                }
                laneInfo.clips.push_back(clipInfo);
            }

            // Automation rides the same snapshot as clips — this copy is what
            // connects drawn/loaded curves to the render graph. It was missing
            // entirely, so automation persisted and displayed but never played.
            laneInfo.automationCurves = lane.automationCurves;

            snapshot->lanes.push_back(std::move(laneInfo));
        }

        return snapshot;
    }

    /**
     * @brief Get the project sample rate
     */
    double getProjectSampleRate() const {
        return m_projectSampleRate;
    }

    /**
     * @brief Resolve a clip's source start in project-rate samples.
     *
     * This is shared by the live renderer and the timeline waveform preview so
     * split/trim offsets cannot make audio and visuals start at different source
     * positions. The legacy beat-domain offset remains the fallback for older
     * clips that do not have canonical audio duration metadata.
     */
    uint64_t getClipSourceStartSamples(const ClipInstance& clip) const {
        constexpr uint64_t kMaxSampleOffset = std::numeric_limits<uint64_t>::max();
        const auto toSampleOffset = [kMaxSampleOffset](double offset, double scale) -> uint64_t {
            if (!std::isfinite(offset) || offset <= 0.0 || !std::isfinite(scale) || scale <= 0.0) {
                return 0;
            }

            const long double scaled = static_cast<long double>(offset) * static_cast<long double>(scale);
            if (scaled >= static_cast<long double>(kMaxSampleOffset)) {
                return kMaxSampleOffset;
            }
            return static_cast<uint64_t>(scaled);
        };

        const double bpm = std::max(m_bpm, 1.0);
        const double samplesPerBeat = (m_projectSampleRate * 60.0) / bpm;
        const uint64_t canonicalSourceStart =
            clip.durationSeconds > 0.0 ? toSampleOffset(clip.sourceOffsetSeconds, m_projectSampleRate)
                                       : toSampleOffset(clip.sourceOffset, samplesPerBeat);
        const uint64_t instanceSourceStart = toSampleOffset(clip.edits.sourceStart, 1.0);
        return instanceSourceStart > kMaxSampleOffset - canonicalSourceStart
                   ? kMaxSampleOffset
                   : canonicalSourceStart + instanceSourceStart;
    }

    /**
     * @brief Set the project sample rate
     */
    void setProjectSampleRate(double rate) {
        if (rate > 0) m_projectSampleRate = rate;
    }

    /// Call @p visit with every clip on every lane.
    template <typename Visit> void forEachClip(Visit&& visit) const {
        std::shared_lock<std::shared_mutex> lock(m_mutex);
        for (const auto& lane : m_lanes)
            for (const auto& clip : lane.clips) visit(clip);
    }

    /**
     * @brief Set BPM
     */
    void setBPM(double bpm) {
        if (!std::isfinite(bpm) || bpm <= 0.0) {
            return;
        }

        std::vector<ClipInstanceID> changedClips;
        {
            std::unique_lock<std::shared_mutex> lock(m_mutex);
            m_bpm = bpm;
            for (auto& lane : m_lanes) {
                for (auto& clip : lane.clips) {
                    clip.atBpm = m_bpm;
                    if (!isAudioClipUnlocked(clip) || clip.durationSeconds <= 0.0) {
                        continue;
                    }
                    const bool stretched = setStretchUnlocked(clip);
                    if (clip.edits.followTempo) { // same beats, so other seconds
                        if (!stretched)
                            continue;
                        clip.durationSeconds = beatToSeconds(clip.durationBeats) / clip.edits.effectiveVarispeed();
                        clip.sourceOffset = secondsToBeatsUnlocked(clip.sourceOffsetSeconds);
                        changedClips.push_back(clip.id);
                        continue;
                    }
                    // durationSeconds is source-domain (#746), so the time the clip occupies on the timeline is that
                    // times its varispeed. Leaving the factor out flattened every stretched clip on each project
                    // load, which sets the tempo it already has.
                    const double newDurationBeats = secondsToBeatsUnlocked(
                        clip.durationSeconds * static_cast<double>(clip.edits.effectiveVarispeed()));
                    const double newSourceOffsetBeats = secondsToBeatsUnlocked(clip.sourceOffsetSeconds);
                    if (std::abs(newDurationBeats - clip.durationBeats) > 1.0e-9 ||
                        std::abs(newSourceOffsetBeats - clip.sourceOffset) > 1.0e-9) {
                        clip.durationBeats = newDurationBeats;
                        clip.sourceOffset = newSourceOffsetBeats;
                        changedClips.push_back(clip.id);
                    }
                }
            }
        }

        for (const auto& clipId : changedClips) {
            notifyClipChanged(clipId);
        }
    }

    /**
     * @brief Get BPM
     */
    double getBPM() const { return m_bpm; }

    double beatToSeconds(double beats) const {
        if (m_bpm <= 0.0) {
            return 0.0;
        }
        return beats * 60.0 / m_bpm;
    }

    double secondsToBeats(double seconds) const {
        return seconds * m_bpm / 60.0;
    }

    bool isAudioClip(const ClipInstance& clip) const {
        std::shared_lock<std::shared_mutex> lock(m_mutex);
        return isAudioClipUnlocked(clip);
    }

    double getTotalDurationBeats() const {
        std::shared_lock<std::shared_mutex> lock(m_mutex);
        double maxBeat = 0.0;
        for (const auto& lane : m_lanes) {
            for (const auto& clip : lane.clips) {
                maxBeat = std::max(maxBeat, clip.endBeat());
            }
        }
        return maxBeat;
    }

    /**
     * @brief Set pattern manager reference
     */
    void setPatternManager(PatternManager* pm) { m_patternManager = pm; }

    /**
     * @brief Get lane ID by index
     */
    PlaylistLaneID getLaneId(size_t index) const {
        std::unique_lock<std::shared_mutex> lock(m_mutex);
        if (index < m_lanes.size()) {
            return m_lanes[index].id;
        }
        return PlaylistLaneID();
    }

    /**
     * @brief Add a clip from a pattern
     */
    ClipInstanceID addClipFromPattern(const PlaylistLaneID& laneId, PatternID patternId, double startBeat,
                                      double durationBeats) {
        std::unique_lock<std::shared_mutex> lock(m_mutex);

        auto it = m_laneMap.find(laneId);
        if (it == m_laneMap.end())
            return ClipInstanceID();

        ClipInstance clip;
        clip.id = ClipInstanceID::generate();
        clip.startBeat = startBeat;
        clip.durationBeats = durationBeats;
        clip.patternId = patternId;
        clip.sourceId = patternId.value; // Store pattern ID in sourceId for now
        clip.atBpm = m_bpm;
        if (m_patternManager) {
            const auto* pattern = m_patternManager->getPattern(patternId);
            if (pattern && pattern->isAudio()) {
                clip.edits = ClipEdits::forNewAudioClip();
                const auto& payload = std::get<AudioSlicePayload>(pattern->payload);
                if (payload.durationSeconds > 0.0) {
                    clip.durationSeconds = payload.durationSeconds;
                } else {
                    clip.durationSeconds = beatToSeconds(durationBeats);
                }
            }
        }

        m_lanes[it->second].clips.push_back(clip);
        m_clipLaneMap[clip.id] = laneId;

        notifyClipChanged(clip.id);
        return clip.id;
    }

    /**
     * @brief Get all lane IDs
     */
    std::vector<PlaylistLaneID> getLaneIDs() const {
        std::unique_lock<std::shared_mutex> lock(m_mutex);
        std::vector<PlaylistLaneID> ids;
        ids.reserve(m_lanes.size());
        for (const auto& lane : m_lanes) {
            ids.push_back(lane.id);
        }
        return ids;
    }

    std::vector<MidiClipPlaybackInstance> collectMidiClipInstances(const PatternManager& patterns) const {
        std::shared_lock<std::shared_mutex> lock(m_mutex);
        std::vector<MidiClipPlaybackInstance> instances;
        const bool anyLaneSolo = std::any_of(m_lanes.begin(), m_lanes.end(),
                                             [](const PlaylistLane& lane) { return lane.solo && !lane.muted; });
        for (const auto& lane : m_lanes) {
            if (lane.muted || (anyLaneSolo && !lane.solo)) {
                continue;
            }
            for (const auto& clip : lane.clips) {
                if (clip.edits.muted) {
                    continue;
                }
                if (!clip.patternId.isValid()) {
                    continue;
                }
                const auto* pattern = patterns.getPattern(clip.patternId);
                if (!pattern || !pattern->isMidi()) {
                    continue;
                }

                MidiClipPlaybackInstance instance;
                instance.clipId = clip.id;
                instance.patternId = clip.patternId;
                instance.startBeat = clip.startBeat;
                instance.sourceOffsetBeats = clip.sourceOffset;
                instance.durationBeats = clip.durationBeats;
                instance.patternLengthBeats = pattern->lengthBeats;
                if (instance.isValid()) {
                    instances.push_back(instance);
                }
            }
        }
        return instances;
    }

    /**
     * @brief Scoped batch update (no-op for now)
     */
    struct BatchUpdateScope {
        ~BatchUpdateScope() {}
    };

    BatchUpdateScope scopedBatchUpdate() { return BatchUpdateScope{}; }

    /**
     * @brief Remove a lane by ID
     * @param laneId Lane to remove
     * @return true if removed, false if not found
     */
    bool removeLane(const PlaylistLaneID& laneId) {
        std::unique_lock<std::shared_mutex> lock(m_mutex);

        auto it = m_laneMap.find(laneId);
        if (it == m_laneMap.end())
            return false;

        size_t laneIdx = it->second;

        // Remove all clips in this lane from the clip lane map
        for (const auto& clip : m_lanes[laneIdx].clips) {
            m_clipLaneMap.erase(clip.id);
        }

        // Remove the lane
        m_lanes.erase(m_lanes.begin() + laneIdx);

        // Rebuild lane map with correct indices. PlaylistLane::index is
        // display metadata consumed by the track-number marker and the
        // automation-curve default channel pairing; after an erasure it must
        // stay positional or a later lane reads a stale index (wrong channel,
        // colliding numbers — #816 follow-up).
        m_laneMap.clear();
        for (size_t i = 0; i < m_lanes.size(); ++i) {
            m_lanes[i].index = static_cast<int>(i);
            m_laneMap[m_lanes[i].id] = i;
        }

        return true;
    }

    /**
     * @brief Playlist row position of a lane (-1 when missing).
     */
    int getLaneIndex(const PlaylistLaneID& laneId) const {
        std::shared_lock<std::shared_mutex> lock(m_mutex);
        auto it = m_laneMap.find(laneId);
        return it == m_laneMap.end() ? -1 : static_cast<int>(it->second);
    }

    /**
     * @brief Move an existing lane to a playlist position.
     *
     * Undo position fidelity for lane deletion (DeleteLaneCommand): the lane
     * keeps its id, clips, and ownership, and lands back where it was instead
     * of appending at the end. Also maintains PlaylistLane::index across the
     * affected span (display numbering and channel lookups read it).
     * Out-of-range targets clamp. Returns false when the lane is missing.
     */
    bool moveLaneToIndex(const PlaylistLaneID& laneId, size_t targetIndex) {
        std::unique_lock<std::shared_mutex> lock(m_mutex);
        auto it = m_laneMap.find(laneId);
        if (it == m_laneMap.end() || m_lanes.empty()) {
            return false;
        }
        const size_t from = it->second;
        targetIndex = std::min(targetIndex, m_lanes.size() - 1);
        if (from == targetIndex) {
            return true;
        }

        PlaylistLane lane = std::move(m_lanes[from]);
        m_lanes.erase(m_lanes.begin() + from);
        m_lanes.insert(m_lanes.begin() + targetIndex, std::move(lane));

        // Keep .index truthful across the span the lane traveled.
        const size_t lo = std::min(from, targetIndex);
        const size_t hi = std::max(from, targetIndex);
        for (size_t i = lo; i <= hi; ++i) {
            m_lanes[i].index = static_cast<int>(i);
        }

        m_laneMap.clear();
        for (size_t i = 0; i < m_lanes.size(); ++i) {
            m_laneMap[m_lanes[i].id] = i;
        }
        return true;
    }

    /**
     * @brief Clear all lanes and clips
     */
    void clear() {
        std::unique_lock<std::shared_mutex> lock(m_mutex);
        m_lanes.clear();
        m_laneMap.clear();
        m_clipLaneMap.clear();
        ++m_contentGeneration;
    }

    /// Bumps every time the whole playlist is cleared: New Project and every project load. Work started before
    /// (a render, an export) compares it to know its project is gone, even when a reload restores the same clip IDs.
    uint64_t contentGeneration() const { return m_contentGeneration.load(); }

private:
    std::atomic<uint64_t> m_contentGeneration{0};
    std::vector<PlaylistLane> m_lanes;
    std::unordered_map<PlaylistLaneID, size_t> m_laneMap;
    std::unordered_map<ClipInstanceID, PlaylistLaneID> m_clipLaneMap;
    mutable std::shared_mutex m_mutex;
    ClipChangedCallback m_clipChangedCallback;
    double m_bpm{120.0};
    double m_projectSampleRate{48000.0}; // Default, configurable
    PatternManager* m_patternManager{nullptr};

    bool isAudioClipUnlocked(const ClipInstance& clip) const {
        if (!m_patternManager || !clip.patternId.isValid()) {
            return false;
        }
        const auto* pattern = m_patternManager->getPattern(clip.patternId);
        return pattern && pattern->isAudio();
    }

    /// Bring a clip's stretch up to date with the song's tempo. True when it follows the tempo and that changed it.
    bool setStretchUnlocked(ClipInstance& clip) const {
        const float before = clip.edits.tempoStretch;
        clip.edits.tempoStretch = clip.edits.followTempo ? TempoFollow::stretchAt(clip.edits.tempoBpm, m_bpm) : 1.0f;
        return clip.edits.followTempo && clip.edits.tempoStretch != before;
    }

    double secondsToBeatsUnlocked(double seconds) const {
        return seconds * m_bpm / 60.0;
    }

    /// A clip read from the model before a tempo change and put back after it (an undo step keeps such copies) still has
    /// the old tempo's beats: an audio clip keeps its time, as setBPM() would have left it.
    void bringToThisTempoUnlocked(ClipInstance& clip) const {
        if (clip.atBpm > 0.0 && clip.atBpm != m_bpm && clip.durationSeconds > 0.0 && !clip.edits.followTempo &&
            isAudioClipUnlocked(clip)) {
            clip.durationBeats *= m_bpm / clip.atBpm;
            clip.sourceOffset = secondsToBeatsUnlocked(clip.sourceOffsetSeconds);
        }
        clip.atBpm = m_bpm;
    }

    ClipInstance* getClipInternal(const ClipInstanceID& clipId) {
        auto laneIt = m_clipLaneMap.find(clipId);
        if (laneIt == m_clipLaneMap.end())
            return nullptr;

        auto laneIdxIt = m_laneMap.find(laneIt->second);
        if (laneIdxIt == m_laneMap.end())
            return nullptr;

        for (auto& clip : m_lanes[laneIdxIt->second].clips) {
            if (clip.id == clipId)
                return &clip;
        }

        return nullptr;
    }

    void notifyClipChanged(const ClipInstanceID& clipId) {
        if (m_clipChangedCallback) {
            m_clipChangedCallback(clipId);
        }
    }
};

} // namespace Audio
} // namespace Aestra

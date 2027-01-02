// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "../AestraUUID.h"
#include "PatternSource.h" // For PatternID

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>

namespace Aestra {
namespace Audio {

/** New audio clips start at unity: what you drop in is the level of the file. Headroom is the mixer's job (the mix
 *  bus is 32-bit float), not a hidden cut on every clip. */
constexpr float DEFAULT_AUDIO_CLIP_GAIN_DB = 0.0f;
constexpr float DEFAULT_AUDIO_CLIP_GAIN_LINEAR = 1.0f;

/**
 * @brief Unique identifier for a clip instance
 */
struct ClipInstanceID : public AestraUUID {
    ClipInstanceID() = default;
    ClipInstanceID(const AestraUUID& other) : AestraUUID(other) {}

    static ClipInstanceID generate() { return ClipInstanceID(AestraUUID::generate()); }

    bool isValid() const { return low != 0 || high != 0; }

    /**
     * @brief Parse the toString() representation.
     * @return The parsed ID, or an invalid (zero) ID when the string doesn't
     *         parse — callers mint a fresh ID for invalid ones, which keeps
     *         old project files (without clip ids) loading fine while saved
     *         ids stay stable across load cycles (#446).
     */
    static ClipInstanceID fromString(const std::string& str) {
        AestraUUID parsed;
        if (AestraUUID::tryParse(str, parsed)) {
            return ClipInstanceID(parsed);
        }
        return ClipInstanceID();
    }
};

/**
 * @brief Unique identifier for a playlist lane (track row)
 */
struct PlaylistLaneID : public AestraUUID {
    PlaylistLaneID() = default;
    PlaylistLaneID(const AestraUUID& other) : AestraUUID(other) {}

    static PlaylistLaneID generate() { return PlaylistLaneID(AestraUUID::generate()); }

    bool isValid() const { return low != 0 || high != 0; }
};

/** The shape of a fade ramp. EqualPower keeps loudness steady across a crossfade between different recordings;
 *  Linear (equal gain) suits two cuts of the same recording. */
enum class FadeShape : uint8_t { Linear = 0, EqualPower = 1 };

/**
 * @brief Clip edits (user modifications to clip content)
 */
struct ClipEdits {
    static constexpr float kMinPitchSemitones = -24.0f;
    static constexpr float kMaxPitchSemitones = 24.0f;

    float fadeInBeats = 0.0f;
    float fadeOutBeats = 0.0f;
    /** Clip level, linear. The only gain field: the render path, the editor
     *  display and the serializer all read this one. */
    float gainLinear = 1.0f;
    float pan = 0.0f;
    bool muted = false;
    float playbackRate = 1.0f;
    /** Musical pitch offset in semitones, independent of Speed. Rendered as
     *  2^(st/12) folded into the same varispeed ratio as playbackRate; pitch
     *  up plays faster/shorter like any varispeed (#746). */
    float pitchSemitones = 0.0f;
    double sourceStart = 0.0;

    /** Follow tempo: the clip keeps its length in BEATS when the song's tempo changes, by playing its audio stretched
     *  in time (same pitch). tempoBpm is the tempo the audio was made at, 0 when nobody knows; it is kept when the
     *  switch is off, so turning it back on needs no guess. */
    bool followTempo = false;
    float tempoBpm = 0.0f;
    /** How much faster than recorded it plays at the song's tempo now. PlaylistModel keeps this current; nothing else
     *  writes it and it is not saved. Always 1 when the clip does not follow. */
    float tempoStretch = 1.0f;

    /** Crossfade (V83-E10, FD-94). When valid, this clip crossfades from the EARLIER clip with that id on the same
     *  lane across their overlap: this clip's fade-in and that clip's fade-out both become the overlap, in
     *  crossfadeShape. Stored on the later clip; the length is never stored, so it follows the overlap as clips
     *  move. Invalid = no crossfade, and old projects (which have none) play exactly as they did. */
    ClipInstanceID crossfadeFrom;
    FadeShape crossfadeShape = FadeShape::EqualPower;

    /** Musical varispeed control used by the Audio Clip Editor. Pitch and
     *  duration move together because playbackRate is the render authority;
     *  this does not claim independent time-stretching. */
    static float playbackRateFromSemitones(float semitones) noexcept {
        if (!std::isfinite(semitones))
            return 1.0f;
        const float clamped = std::clamp(semitones, kMinPitchSemitones, kMaxPitchSemitones);
        return std::pow(2.0f, clamped / 12.0f);
    }

    static float semitonesFromPlaybackRate(float playbackRate) noexcept {
        if (!std::isfinite(playbackRate) || playbackRate <= 0.0f)
            return 0.0f;
        const float semitones = 12.0f * std::log2(playbackRate);
        return std::clamp(semitones, kMinPitchSemitones, kMaxPitchSemitones);
    }

    /** Combined varispeed factor (Speed x 2^(Pitch/12)), clamped to the render
     *  envelope. Single authority for source-domain offset/duration math in
     *  split, trim and the editor; mirrors ClipRenderKernel::renderClipInto
     *  exactly, so editing math always agrees with what the renderer plays
     *  (#746, split/trim varispeed regression). */
    float effectiveVarispeed() const noexcept { return withPitch(timeRate()); }

    /** Speed with the song-tempo stretch in it, without Pitch: what the clip editor's Speed was before clips could
     *  follow the tempo. */
    float timeRate() const noexcept { return std::clamp(ownRate() * tempoStretch, 0.25f, 4.0f); }

    /** How far the clip's pitch is moved, as a rate: Speed and Pitch move it, following the tempo does not. */
    float pitchRate() const noexcept { return withPitch(ownRate()); }

private:
    float ownRate() const noexcept {
        return std::isfinite(playbackRate) ? std::clamp(playbackRate, 0.25f, 4.0f) : 1.0f;
    }
    float withPitch(float rate) const noexcept {
        const float pitch = std::isfinite(pitchSemitones)
                                ? std::clamp(pitchSemitones, kMinPitchSemitones, kMaxPitchSemitones)
                                : 0.0f;
        return std::clamp(rate * std::pow(2.0f, pitch / 12.0f), 0.25f, 4.0f);
    }

public:
    /**
     * Defaults for a newly created audio clip. The value-initialized defaults
     * above intentionally remain unity for legacy project fields and generic
     * clip construction, so loading an older project cannot change its mix.
     */
    static ClipEdits forNewAudioClip() {
        ClipEdits edits;
        edits.gainLinear = DEFAULT_AUDIO_CLIP_GAIN_LINEAR;
        return edits;
    }

    /**
     * Compares every field. Callers deciding whether an edit needs persisting
     * must not hand-pick fields: a check that named only gain and the fades
     * silently dropped any other baked change.
     */
    bool operator==(const ClipEdits& other) const {
        return fadeInBeats == other.fadeInBeats && fadeOutBeats == other.fadeOutBeats &&
               gainLinear == other.gainLinear && pan == other.pan && muted == other.muted &&
               playbackRate == other.playbackRate && pitchSemitones == other.pitchSemitones &&
               sourceStart == other.sourceStart && crossfadeFrom == other.crossfadeFrom &&
               crossfadeShape == other.crossfadeShape && followTempo == other.followTempo &&
               tempoBpm == other.tempoBpm && tempoStretch == other.tempoStretch;
    }
    bool operator!=(const ClipEdits& other) const { return !(*this == other); }
};

/// Where a clip sat and what it read, and the song's tempo then (0 when never captured): what an undo step keeps.
struct ClipSpan {
    double startBeat = 0.0;
    double durationBeats = 0.0;
    double durationSeconds = 0.0;
    double sourceOffset = 0.0;
    double sourceOffsetSeconds = 0.0;
    double bpm = 0.0;
};

/**
 * @brief Represents a single clip instance on the playlist
 */
struct ClipInstance {
    ClipInstanceID id;
    std::string name;               // Clip name
    PatternID patternId;            // Pattern ID for pattern clips
    uint32_t colorRGBA{0xFFFFFFFF}; // Clip color
    double startBeat = 0.0;
    double durationBeats = 4.0;
    double durationSeconds = 0.0; // Canonical duration for audio clips; MIDI clips remain beat-native.
    double atBpm = 0.0; ///< The tempo its beats belong to, kept by PlaylistModel; 0 on a clip that was never in one. Not saved.
    double sourceOffset = 0.0;        // Beat offset into source material.
    double sourceOffsetSeconds = 0.0; // Canonical audio-source offset; MIDI clips remain beat-native.

    ClipEdits edits;

    // Source reference (audio file, pattern, etc.)
    uint64_t sourceId = 0;

    ClipInstance() = default;

    double endBeat() const { return startBeat + durationBeats; }

    /**
     * @brief Check if a beat position is within this clip
     */
    bool containsBeat(double beat) const { return beat >= startBeat && beat < endBeat(); }
};

} // namespace Audio
} // namespace Aestra

// Hash specializations for std::unordered_map
namespace std {
template <> struct hash<Aestra::Audio::ClipInstanceID> {
    size_t operator()(const Aestra::Audio::ClipInstanceID& id) const noexcept {
        return hash<Aestra::Audio::AestraUUID>()(id);
    }
};

template <> struct hash<Aestra::Audio::PlaylistLaneID> {
    size_t operator()(const Aestra::Audio::PlaylistLaneID& id) const noexcept {
        return hash<Aestra::Audio::AestraUUID>()(id);
    }
};
} // namespace std

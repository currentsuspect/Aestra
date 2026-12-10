// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace Aestra {
namespace Audio {

/**
 * @brief The clip editor's slices: an audio clip played as pieces of its recording, in any order.
 *
 * Non-destructive (owner ruling, 9 Dec 2026): the recording is never rewritten. A piece names a
 * stretch of the source in SOURCE frames and how it plays (forwards or reversed, its own gain and
 * pitch). The list lives on the audio pattern, so every copy of the clip on the timeline follows it.
 * An empty list means "play the source as it always did".
 *
 * Everything here is pure: the editor, the runtime snapshot and the tests share these functions.
 */
struct AudioPiece {
    uint64_t start{0};       ///< first source frame
    uint64_t length{0};      ///< source frames
    bool reversed{false};    ///< plays the stretch backwards
    float gainDb{0.0f};      ///< on top of the clip's gain
    float pitchSemitones{0}; ///< on top of the clip's pitch (tape-style: it also changes the piece's speed)

    uint64_t end() const { return start + length; }
    bool operator==(const AudioPiece& o) const {
        return start == o.start && length == o.length && reversed == o.reversed && gainDb == o.gainDb &&
               pitchSemitones == o.pitchSemitones;
    }
};

/// One limit for piece counts across editing, saving and loading: a list the
/// editor can build must survive a save/load round trip unchanged.
inline constexpr size_t kMaxAudioPieces = 4096;

struct AudioPieceList {
    std::vector<uint64_t> cuts;     ///< slice lines on the source, ascending, strictly inside (0, sourceFrames)
    std::vector<AudioPiece> pieces; ///< play order
    float sliceFadeMs{2.0f};        ///< fade at both ends of every piece, against clicks

    bool active() const { return !pieces.empty(); }
    bool operator==(const AudioPieceList& o) const {
        return cuts == o.cuts && pieces == o.pieces && sliceFadeMs == o.sliceFadeMs;
    }
    bool operator!=(const AudioPieceList& o) const { return !(*this == o); }
};

namespace AudioPieces {

/// The pieces in source order for a set of cuts: [0, c0), [c0, c1) ... [cn, frames).
inline std::vector<AudioPiece> piecesFromCuts(const std::vector<uint64_t>& cuts, uint64_t sourceFrames) {
    std::vector<AudioPiece> out;
    uint64_t at = 0;
    for (uint64_t c : cuts) {
        if (c <= at || c >= sourceFrames)
            continue;
        out.push_back({at, c - at});
        at = c;
    }
    if (sourceFrames > at)
        out.push_back({at, sourceFrames - at});
    return out;
}

/// A fresh list cut at @p cuts (sorted and cleaned), pieces in source order.
inline AudioPieceList sliceAt(std::vector<uint64_t> cuts, uint64_t sourceFrames, float sliceFadeMs = 2.0f) {
    std::sort(cuts.begin(), cuts.end());
    cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
    cuts.erase(std::remove_if(cuts.begin(), cuts.end(), [&](uint64_t c) { return c == 0 || c >= sourceFrames; }),
               cuts.end());
    if (cuts.size() >= kMaxAudioPieces)
        cuts.resize(kMaxAudioPieces - 1);
    AudioPieceList list;
    list.cuts = cuts;
    list.pieces = piecesFromCuts(cuts, sourceFrames);
    list.sliceFadeMs = sliceFadeMs;
    return list;
}

/// Cuts for @p count even pieces.
inline std::vector<uint64_t> evenCuts(uint64_t sourceFrames, int count) {
    std::vector<uint64_t> cuts;
    for (int i = 1; i < count; ++i)
        cuts.push_back(static_cast<uint64_t>(std::llround(static_cast<double>(sourceFrames) * i / count)));
    return cuts;
}

/// Cuts every @p framesPerStep frames (a musical grid).
inline std::vector<uint64_t> gridCuts(uint64_t sourceFrames, double framesPerStep) {
    std::vector<uint64_t> cuts;
    if (!(framesPerStep >= 1.0))
        return cuts;
    for (double p = framesPerStep; p < static_cast<double>(sourceFrames) - 0.5; p += framesPerStep)
        cuts.push_back(static_cast<uint64_t>(std::llround(p)));
    return cuts;
}

/// @p frame moved to the nearest multiple of @p framesPerStep (0 or less = no snap).
inline uint64_t snapToGrid(uint64_t frame, double framesPerStep) {
    if (!(framesPerStep >= 1.0))
        return frame;
    return static_cast<uint64_t>(std::llround(std::round(static_cast<double>(frame) / framesPerStep) * framesPerStep));
}

/**
 * @brief The frame nearest @p frame, within @p window frames, where the signal crosses zero.
 *
 * @p sampleAt(frame) returns a mono value for a frame (the caller sums or picks a channel). A cut on a
 * zero crossing never clicks. With no crossing in the window the frame is returned unchanged.
 */
template <typename SampleAt>
uint64_t nearestZeroCrossing(uint64_t frame, uint64_t window, uint64_t sourceFrames, SampleAt&& sampleAt) {
    const auto crosses = [&](uint64_t f) {
        return f > 0 && f < sourceFrames && ((sampleAt(f - 1) <= 0.0f) != (sampleAt(f) <= 0.0f));
    };
    for (uint64_t r = 0; r <= window; ++r) {
        if (frame >= r && crosses(frame - r))
            return frame - r;
        if (crosses(frame + r))
            return frame + r;
    }
    return frame;
}

/**
 * @brief Add a slice line at @p frame, keeping the play order.
 *
 * Every piece that spans the frame splits in two in place; a reversed piece splits with its halves
 * swapped, so it still plays the same audio in the same order. Both halves keep the piece's gain,
 * pitch and direction. A frame on an existing cut or outside the source changes nothing.
 * @return whether anything changed
 */
inline bool cutAt(AudioPieceList& list, uint64_t frame, uint64_t sourceFrames) {
    if (frame == 0 || frame >= sourceFrames)
        return false;
    if (std::binary_search(list.cuts.begin(), list.cuts.end(), frame))
        return false;
    if (list.pieces.size() >= kMaxAudioPieces)
        return false;
    if (!list.active())
        list.pieces = piecesFromCuts({}, sourceFrames);
    list.cuts.insert(std::upper_bound(list.cuts.begin(), list.cuts.end(), frame), frame);
    std::vector<AudioPiece> out;
    out.reserve(list.pieces.size() + 2);
    for (const auto& p : list.pieces) {
        if (frame > p.start && frame < p.end()) {
            AudioPiece a = p, b = p;
            a.length = frame - p.start;
            b.start = frame;
            b.length = p.end() - frame;
            if (p.reversed) {
                out.push_back(b);
                out.push_back(a);
            } else {
                out.push_back(a);
                out.push_back(b);
            }
        } else {
            out.push_back(p);
        }
    }
    list.pieces = std::move(out);
    return true;
}

/**
 * @brief Remove the slice line at @p cut.
 *
 * Neighbouring pieces that meet at the cut and play on as one stretch (forwards a then b, or both
 * reversed b then a, with the same gain and pitch) join back into one. Pieces that were moved apart
 * stay as they are: removing a line never moves audio.
 */
inline bool removeCut(AudioPieceList& list, uint64_t cut) {
    auto it = std::find(list.cuts.begin(), list.cuts.end(), cut);
    if (it == list.cuts.end())
        return false;
    list.cuts.erase(it);
    std::vector<AudioPiece> out;
    for (const auto& p : list.pieces) {
        if (!out.empty()) {
            AudioPiece& last = out.back();
            const bool same =
                last.reversed == p.reversed && last.gainDb == p.gainDb && last.pitchSemitones == p.pitchSemitones;
            if (same && !p.reversed && last.end() == cut && p.start == cut) {
                last.length += p.length;
                continue;
            }
            if (same && p.reversed && last.start == cut && p.end() == cut) {
                last.start = p.start;
                last.length += p.length;
                continue;
            }
        }
        out.push_back(p);
    }
    list.pieces = std::move(out);
    return true;
}

/// Move the piece at @p from so it lands before the piece now at @p slot (0..size). Returns its new index.
inline size_t movePiece(AudioPieceList& list, size_t from, size_t slot) {
    if (from >= list.pieces.size())
        return from;
    slot = std::min(slot, list.pieces.size());
    if (slot == from || slot == from + 1)
        return from;
    AudioPiece p = list.pieces[from];
    list.pieces.erase(list.pieces.begin() + static_cast<std::ptrdiff_t>(from));
    const size_t to = slot > from ? slot - 1 : slot;
    list.pieces.insert(list.pieces.begin() + static_cast<std::ptrdiff_t>(to), p);
    return to;
}

/// The speed a piece plays at, as the render kernel computes it (rate x 2^(semitones/12), clamped).
inline double varispeed(double clipRate, double clipPitchSemitones, const AudioPiece& p) {
    const double rate = std::clamp(std::isfinite(clipRate) ? clipRate : 1.0, 0.25, 4.0);
    const double semis = std::clamp(clipPitchSemitones + static_cast<double>(p.pitchSemitones), -24.0, 24.0);
    return std::clamp(rate * std::pow(2.0, semis / 12.0), 0.25, 4.0);
}

/// One piece as the engine plays it, in project samples.
struct PieceSegment {
    size_t pieceIndex{0};
    uint64_t startTime{0};   ///< absolute project sample
    uint64_t duration{0};    ///< project samples
    uint64_t sourceStart{0}; ///< project-rate offset into the buffer the piece reads (reversed buffer when reversed)
    bool reversed{false};
    float gainLinear{1.0f};
    float pitchSemitones{0.0f}; ///< clip pitch + piece pitch
};

/**
 * @brief Lay the pieces out from @p clipStart for at most @p clipDuration project samples.
 *
 * The clip plays its pieces one after another from its start; the last one is cut short at the clip's
 * end. A reversed piece reads the reversed copy of the source, where frame f of the source sits at
 * sourceFrames - 1 - f, so its offset there is sourceFrames - end().
 */
inline std::vector<PieceSegment> layout(const AudioPieceList& list, uint64_t sourceFrames, double sourceRate,
                                        double projectRate, uint64_t clipStart, uint64_t clipDuration, double clipRate,
                                        double clipPitchSemitones, float clipGainLinear,
                                        uint64_t skipSamples = 0) {
    std::vector<PieceSegment> out;
    if (!(sourceRate > 0.0) || !(projectRate > 0.0))
        return out;
    const double toProject = projectRate / sourceRate;
    uint64_t t = 0;
    uint64_t skip = skipSamples;
    for (size_t i = 0; i < list.pieces.size() && t < clipDuration; ++i) {
        const AudioPiece& p = list.pieces[i];
        if (p.length == 0 || p.end() > sourceFrames)
            continue;
        const double speed = varispeed(clipRate, clipPitchSemitones, p);
        uint64_t dur = static_cast<uint64_t>(std::llround(static_cast<double>(p.length) * toProject / speed));
        if (dur == 0)
            continue;
        uint64_t sourceAdvance = 0;
        if (skip > 0) {
            if (skip >= dur) {
                skip -= dur;
                continue;
            }
            sourceAdvance = skip;
            dur -= skip;
            skip = 0;
        }
        dur = std::min(dur, clipDuration - t);
        PieceSegment s;
        s.pieceIndex = i;
        s.startTime = clipStart + t;
        s.duration = dur;
        const uint64_t readFrom = p.reversed ? sourceFrames - p.end() : p.start;
        s.sourceStart = static_cast<uint64_t>(std::llround(static_cast<double>(readFrom) * toProject)) + sourceAdvance;
        s.reversed = p.reversed;
        s.gainLinear = clipGainLinear * static_cast<float>(std::pow(10.0, static_cast<double>(p.gainDb) / 20.0));
        s.pitchSemitones = static_cast<float>(clipPitchSemitones) + p.pitchSemitones;
        out.push_back(s);
        t += dur;
    }
    return out;
}

/// Total play length of the pieces in project samples (what a clip needs to hold them all).
inline uint64_t playLength(const AudioPieceList& list, double sourceRate, double projectRate, double clipRate,
                           double clipPitchSemitones) {
    if (!(sourceRate > 0.0))
        return 0;
    uint64_t total = 0;
    for (const auto& p : list.pieces)
        total += static_cast<uint64_t>(
            std::llround(static_cast<double>(p.length) * (projectRate / sourceRate) /
                         varispeed(clipRate, clipPitchSemitones, p)));
    return total;
}

} // namespace AudioPieces
} // namespace Audio
} // namespace Aestra

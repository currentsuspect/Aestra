// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Models/AudioPieces.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <string>

namespace Aestra {
namespace Audio {
namespace AudioPieces {

/**
 * @brief The clip editor's piece actions (CE-2): what the keys and buttons do to a list.
 *
 * Each one edits a copy of the list and says whether anything changed, so the panel can make one
 * SetAudioPiecesCommand per real edit and never an empty undo step. All pure, shared with the tests.
 */

/// A list that plays the whole source as one piece, for acting on a clip that has not been sliced yet.
inline void ensurePieces(AudioPieceList& list, uint64_t sourceFrames) {
    if (!list.active() && sourceFrames > 0)
        list.pieces = piecesFromCuts(list.cuts, sourceFrames);
}

inline bool reversePiece(AudioPieceList& list, size_t index) {
    if (index >= list.pieces.size())
        return false;
    list.pieces[index].reversed = !list.pieces[index].reversed;
    return true;
}

/// A copy of the piece, played right after it.
inline bool duplicatePiece(AudioPieceList& list, size_t index) {
    if (index >= list.pieces.size() || list.pieces.size() >= kMaxAudioPieces)
        return false;
    const AudioPiece copy = list.pieces[index];
    list.pieces.insert(list.pieces.begin() + static_cast<std::ptrdiff_t>(index) + 1, copy);
    return true;
}

/// Take the piece out of the play order. The last piece stays: an empty list would mean "play the whole source".
inline bool removePiece(AudioPieceList& list, size_t index) {
    if (index >= list.pieces.size() || list.pieces.size() <= 1)
        return false;
    list.pieces.erase(list.pieces.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}

/// Swap the piece one place left (-1) or right (+1). Returns its new index (unchanged at an end).
inline size_t nudgePiece(AudioPieceList& list, size_t index, int direction) {
    if (index >= list.pieces.size())
        return index;
    if (direction < 0 && index > 0) {
        std::swap(list.pieces[index], list.pieces[index - 1]);
        return index - 1;
    }
    if (direction > 0 && index + 1 < list.pieces.size()) {
        std::swap(list.pieces[index], list.pieces[index + 1]);
        return index + 1;
    }
    return index;
}

/// A new play order from @p seed. With two or more different pieces the order always changes.
inline bool shufflePieces(AudioPieceList& list, uint32_t seed) {
    if (list.pieces.size() < 2)
        return false;
    const auto before = list.pieces;
    std::mt19937 rng(seed);
    for (int attempt = 0; attempt < 8 && list.pieces == before; ++attempt)
        std::shuffle(list.pieces.begin(), list.pieces.end(), rng);
    return list.pieces != before;
}

/// Back to source order: one forward piece per stretch between the lines, gain and pitch kept per stretch.
inline bool sourceOrder(AudioPieceList& list, uint64_t sourceFrames) {
    AudioPieceList fresh = list;
    fresh.pieces = piecesFromCuts(list.cuts, sourceFrames);
    for (auto& p : fresh.pieces) {
        const auto it = std::find_if(list.pieces.begin(), list.pieces.end(),
                                     [&](const AudioPiece& q) { return q.start == p.start && q.length == p.length; });
        if (it != list.pieces.end()) {
            p.gainDb = it->gainDb;
            p.pitchSemitones = it->pitchSemitones;
        }
    }
    if (fresh == list)
        return false;
    list = std::move(fresh);
    return true;
}

/// Source frames the clip consumes per beat at its own speed (rate x pitch): the grid slicing and snap work in.
inline double sourceFramesPerBeat(double sourceRate, double bpm, double clipRate, double clipPitchSemitones) {
    if (!(sourceRate > 0.0) || !(bpm > 0.0))
        return 0.0;
    return sourceRate * 60.0 / bpm * varispeed(clipRate, clipPitchSemitones, AudioPiece{});
}

/// Where a cut lands: on the snap grid (when on), then on the nearest zero crossing within 5 ms (when on).
template <typename SampleAt>
uint64_t placeCut(uint64_t frame, double snapFramesPerStep, bool zeroCross, double sourceRate, uint64_t sourceFrames,
                  SampleAt&& sampleAt) {
    uint64_t f = snapToGrid(frame, snapFramesPerStep);
    if (zeroCross && sourceRate > 0.0)
        f = nearestZeroCrossing(f, static_cast<uint64_t>(sourceRate * 0.005), sourceFrames, sampleAt);
    return std::min(f, sourceFrames);
}

// --- Where things sit in the editor's two strips --------------------------------------------------------

/// One piece in the "Plays as" strip: where it plays, in output frames at the source's rate from the clip's start.
struct PlaySpan {
    size_t piece{0};
    uint64_t start{0};
    uint64_t length{0};
};

/// Every piece's span, all of them (the clip's end may cut the last ones short; the strip shows that line).
inline std::vector<PlaySpan> playSpans(const AudioPieceList& list, uint64_t sourceFrames, double sourceRate,
                                       double clipRate, double clipPitchSemitones) {
    std::vector<PlaySpan> out;
    const auto segments =
        layout(list, sourceFrames, sourceRate, sourceRate, 0, UINT64_MAX / 4, clipRate, clipPitchSemitones, 1.0f);
    out.reserve(segments.size());
    for (const auto& s : segments)
        out.push_back({s.pieceIndex, s.startTime, s.duration});
    return out;
}

/// The piece under @p x (0..width) of a strip that shows @p axisFrames, or -1.
inline int pieceAtX(const std::vector<PlaySpan>& spans, uint64_t axisFrames, float width, float x) {
    if (axisFrames == 0 || !(width > 0.0f) || x < 0.0f || x >= width)
        return -1;
    const double frame = static_cast<double>(x) / width * static_cast<double>(axisFrames);
    for (const auto& s : spans)
        if (frame >= static_cast<double>(s.start) && frame < static_cast<double>(s.start + s.length))
            return static_cast<int>(s.piece);
    return -1;
}

/// Where a dragged piece lands: the gap between pieces nearest @p x, as a slot 0..pieces (for movePiece).
inline size_t slotAtX(const std::vector<PlaySpan>& spans, uint64_t axisFrames, float width, float x) {
    if (spans.empty() || axisFrames == 0 || !(width > 0.0f))
        return 0;
    const double frame = std::max(0.0, static_cast<double>(x)) / width * static_cast<double>(axisFrames);
    size_t best = 0;
    double bestDistance = std::fabs(frame - static_cast<double>(spans.front().start));
    for (size_t i = 0; i < spans.size(); ++i) {
        const double edge = static_cast<double>(spans[i].start + spans[i].length);
        if (std::fabs(frame - edge) < bestDistance) {
            bestDistance = std::fabs(frame - edge);
            best = spans[i].piece + 1;
        }
    }
    return best;
}

/// The source frame under @p x of the Source strip.
inline uint64_t frameAtX(uint64_t sourceFrames, float width, float x) {
    if (!(width > 0.0f))
        return 0;
    const double f = std::clamp(static_cast<double>(x) / width, 0.0, 1.0) * static_cast<double>(sourceFrames);
    return std::min(sourceFrames, static_cast<uint64_t>(std::llround(f)));
}

/// The slice line within @p tolerancePx of @p x on the Source strip, nearest first; false when none.
inline bool cutNear(const std::vector<uint64_t>& cuts, uint64_t sourceFrames, float width, float x, float tolerancePx,
                    uint64_t& found) {
    if (sourceFrames == 0 || !(width > 0.0f))
        return false;
    float best = tolerancePx;
    bool any = false;
    for (uint64_t c : cuts) {
        const float cx = static_cast<float>(static_cast<double>(c) / static_cast<double>(sourceFrames) * width);
        const float d = std::fabs(cx - x);
        if (d <= best) {
            best = d;
            found = c;
            any = true;
        }
    }
    return any;
}

} // namespace AudioPieces
} // namespace Audio
} // namespace Aestra

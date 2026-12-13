// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Models/AudioPieces.h"
#include "Models/AudioPiecesEdit.h"
#include "Models/ClipSource.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace Aestra {
namespace Audio {
namespace AudioPieces {

/// What the clip editor's Play clip hears: the clip's pieces as stereo audio at the source's rate.
struct RenderedPieces {
    std::vector<float> stereo; ///< interleaved L R
    uint64_t frames{0};
    uint32_t sampleRate{0};
};

/**
 * @brief Render a clip's pieces offline, laid out exactly as the engine lays them out (AudioPieces::layout).
 *
 * The clip plays its pieces from its start for @p clipFrames (output frames at the source's rate),
 * skipping @p skipFrames of piece playback first (a split clip's second half; for an unsliced clip, source
 * frames). Each piece reads its stretch forwards or backwards at the clip's speed times its own pitch, with its gain
 * and the list's slice fades. Pan, the clip's own fades and the mixer are left out: this is the clip, not the mix. An
 * unsliced list plays the whole source as one piece. Linear interpolation: a preview, not a bounce.
 */
inline RenderedPieces renderPieces(const AudioBufferData& src, AudioPieceList list, double clipRate,
                                   double clipPitchSemitones, float clipGainLinear, uint64_t clipFrames,
                                   uint64_t skipFrames = 0) {
    RenderedPieces out;
    if (!src.isValid() || src.numFrames == 0 || clipFrames == 0)
        return out;
    const uint64_t n = src.numFrames;
    const uint32_t ch = src.numChannels;
    const double rate = static_cast<double>(src.sampleRate);
    if (!list.active()) {
        // An unsliced clip plays as it always did: no slice fades, and its skip is a source offset, not piece time.
        list.sliceFadeMs = 0.0f;
        skipFrames = static_cast<uint64_t>(
            std::llround(static_cast<double>(skipFrames) / varispeed(clipRate, clipPitchSemitones, AudioPiece{})));
        ensurePieces(list, n);
    }
    const auto segments = layout(list, n, rate, rate, 0, clipFrames, clipRate, clipPitchSemitones,
                                 std::isfinite(clipGainLinear) ? clipGainLinear : 1.0f, skipFrames);
    uint64_t end = 0;
    for (const auto& s : segments)
        end = std::max(end, s.startTime + s.duration);
    out.sampleRate = src.sampleRate;
    out.frames = end;
    out.stereo.assign(static_cast<size_t>(end) * 2, 0.0f);
    const auto sample = [&](uint64_t frame, uint32_t c) { return src.sampleAt(frame * ch + std::min(c, ch - 1)); };
    const double fade = std::max(0.0, static_cast<double>(list.sliceFadeMs)) * rate / 1000.0;
    for (const auto& s : segments) {
        const AudioPiece& p = list.pieces[s.pieceIndex];
        const double speed = varispeed(clipRate, clipPitchSemitones, p);
        for (uint64_t j = 0; j < s.duration; ++j) {
            const double r = static_cast<double>(s.sourceStart) + static_cast<double>(j) * speed;
            const double pos = s.reversed ? static_cast<double>(n - 1) - r : r;
            if (pos < 0.0 || pos > static_cast<double>(n - 1))
                continue;
            const uint64_t i0 = static_cast<uint64_t>(pos);
            const uint64_t i1 = std::min(n - 1, i0 + 1);
            const float t = static_cast<float>(pos - static_cast<double>(i0));
            float g = s.gainLinear;
            if (fade >= 1.0) {
                const double edge = std::min(static_cast<double>(j) + 1.0, static_cast<double>(s.duration - j));
                g *= static_cast<float>(std::min(1.0, edge / fade));
            }
            float* o = &out.stereo[static_cast<size_t>(s.startTime + j) * 2];
            for (uint32_t c = 0; c < 2; ++c) {
                const float a = sample(i0, c), b = sample(i1, c);
                o[c] = (a + (b - a) * t) * g;
            }
        }
    }
    return out;
}

} // namespace AudioPieces
} // namespace Audio
} // namespace Aestra

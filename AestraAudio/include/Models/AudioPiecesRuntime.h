// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "AudioPieces.h"
#include "ClipSource.h"
#include "PlaylistRuntimeSnapshot.h"

#include <algorithm>
#include <vector>

namespace Aestra {
namespace Audio {
namespace AudioPiecesRuntime {

/**
 * @brief Expand one sliced audio clip into one runtime clip per piece (the clip editor, CE-1).
 *
 * @p base is the clip as the snapshot already resolved it (timing, gain, pan, rate, pitch, fades, buffer,
 * routing). Each piece becomes a copy of it that starts where the piece plays, reads its stretch of the
 * source, carries its own gain and pitch, and fades at both ends by the list's slice fade. A reversed
 * piece reads the source's reversed copy (ClipSource::ensureReversedVariant, built before the snapshot);
 * when that copy is missing the piece is left silent rather than played forwards by mistake.
 * The clip's own fade-in stays on the first piece and its fade-out on the last.
 */
inline void appendSegments(const ClipRuntimeInfo& base, const AudioPieceList& list, const ClipSource& source,
                           double projectSampleRate, std::vector<ClipRuntimeInfo>& out) {
    const uint64_t frames = source.getNumFrames();
    const double sourceRate = static_cast<double>(source.getSampleRate());
    const auto segments = AudioPieces::layout(list, frames, sourceRate, projectSampleRate, base.startTime,
                                              base.duration, base.playbackRate, base.pitchSemitones, base.gainLinear);
    if (segments.empty())
        return;
    const auto reversed = source.getReversedBuffer();
    const uint64_t sliceFade = static_cast<uint64_t>(std::max(0.0f, list.sliceFadeMs) * projectSampleRate / 1000.0);
    for (size_t i = 0; i < segments.size(); ++i) {
        const auto& seg = segments[i];
        ClipRuntimeInfo info = base;
        info.startTime = seg.startTime;
        info.duration = seg.duration;
        info.sourceStart = seg.sourceStart;
        info.gainLinear = seg.gainLinear;
        info.pitchSemitones = seg.pitchSemitones;
        if (seg.reversed) {
            if (!reversed)
                continue;
            info.sharedAudioData = reversed;
            info.audioData = const_cast<AudioBufferData*>(reversed.get());
            info.sourceSampleRate = reversed->sampleRate;
            info.sourceChannels = reversed->numChannels;
        }
        const uint64_t half = seg.duration / 2;
        info.fadeInSamples = std::min(half, i == 0 ? std::max(base.fadeInSamples, sliceFade) : sliceFade);
        info.fadeOutSamples =
            std::min(half, i + 1 == segments.size() ? std::max(base.fadeOutSamples, sliceFade) : sliceFade);
        if (i != 0)
            info.fadeInShape = 0;
        if (i + 1 != segments.size())
            info.fadeOutShape = 0;
        out.push_back(info);
    }
}

} // namespace AudioPiecesRuntime
} // namespace Audio
} // namespace Aestra

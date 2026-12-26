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
 * piece reads the source's reversed copy (ClipSource::ensureReversedVariant, built before the snapshot),
 * preferring the anti-aliased reversed copy when the clip is downsampled; when no reversed copy is
 * ready the piece is left silent rather than played forwards by mistake. The clip's own fades stay
 * anchored to the clip's span across the pieces (fadeIn/OutOffsetSamples), on top of the slice fades.
 * A clip that starts part-way through its source (a split's second half) skips that much piece
 * playback first (base.sourceStart), so it does not replay the pieces from the top.
 */
inline void appendSegments(const ClipRuntimeInfo& base, const AudioPieceList& list, const ClipSource& source,
                           double projectSampleRate, std::vector<ClipRuntimeInfo>& out,
                           const std::shared_ptr<const AudioBufferData>& reversedStretched = nullptr) {
    const uint64_t frames = source.getNumFrames();
    const double sourceRate = static_cast<double>(source.getSampleRate());
    const auto segments = AudioPieces::layout(list, frames, sourceRate, projectSampleRate, base.startTime,
                                              base.duration, base.playbackRate, base.pitchSemitones, base.gainLinear,
                                              base.sourceStart);
    if (segments.empty())
        return;
    const auto reversed = source.getReversedBuffer();
    const auto reversedFiltered =
        source.getReversedFilteredBufferFor(static_cast<uint32_t>(projectSampleRate));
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
            // A clip playing a stretched copy needs that copy reversed; without one the piece still plays in time.
            const auto& buffer = reversedStretched ? reversedStretched : reversedFiltered ? reversedFiltered : reversed;
            if (!buffer)
                continue;
            info.sharedAudioData = buffer;
            info.audioData = const_cast<AudioBufferData*>(buffer.get());
            info.sourceSampleRate = buffer->sampleRate;
            info.sourceChannels = buffer->numChannels;
        }
        const uint64_t clipOffset = seg.startTime - base.startTime;
        const uint64_t clipEndOffset = clipOffset + seg.duration;
        const uint64_t fadeOutRemaining = base.duration > clipEndOffset ? base.duration - clipEndOffset : 0;
        if (base.fadeInSamples > clipOffset) {
            info.fadeInSamples = base.fadeInSamples;
            info.fadeInOffsetSamples = clipOffset;
            info.fadeInShape = base.fadeInShape;
        } else {
            info.fadeInSamples = 0;
            info.fadeInOffsetSamples = 0;
            info.fadeInShape = i == 0 ? base.fadeInShape : 0;
        }
        if (base.fadeOutSamples > fadeOutRemaining) {
            info.fadeOutSamples = base.fadeOutSamples;
            info.fadeOutOffsetSamples = fadeOutRemaining;
            info.fadeOutShape = base.fadeOutShape;
        } else {
            info.fadeOutSamples = 0;
            info.fadeOutOffsetSamples = 0;
            info.fadeOutShape = i + 1 == segments.size() ? base.fadeOutShape : 0;
        }
        info.sliceFadeInSamples = sliceFade;
        info.sliceFadeOutSamples = sliceFade;
        out.push_back(info);
    }
}

} // namespace AudioPiecesRuntime
} // namespace Audio
} // namespace Aestra

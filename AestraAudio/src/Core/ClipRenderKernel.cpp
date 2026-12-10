// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "Core/ClipRenderKernel.h"

#include "Core/MixMath.h"
#include "Models/ClipInstance.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace Aestra {
namespace Audio {
namespace ClipRenderKernel {

ClipRenderState makeClipRenderState(const ClipRuntimeInfo& clipInfo, double projectSampleRate) {
    ClipRenderState clip;
    // ClipRenderState.bufferOwner holds a shared_ptr<AudioBufferData>
    // that extends the buffer's lifetime independently of SourceManager.
    // audioData is extracted from the same buffer as a raw pointer for hot-path use.

    if (clipInfo.isAudio()) {
        clip.audioData = clipInfo.audioData->interleavedData.data();
        clip.bufferOwner = clipInfo.sharedAudioData;
        clip.totalFrames = clipInfo.audioData->numFrames;
        clip.sourceSampleRate = static_cast<double>(clipInfo.sourceSampleRate);
        clip.channels = clipInfo.sourceChannels;
    }

    clip.startSample = clipInfo.startTime;
    clip.endSample = clipInfo.getEndTime();

    // Convert sourceStart (Project Rate) to sampleOffset (Source Rate)
    // Use double precision to prevent audio popping due to sub-sample drift
    if (projectSampleRate > 0.0 && clip.sourceSampleRate > 0.0) {
        clip.sampleOffset =
            static_cast<double>(clipInfo.sourceStart) * (clip.sourceSampleRate / projectSampleRate);
    } else {
        clip.sampleOffset = static_cast<double>(clipInfo.sourceStart);
    }

    clip.gain = clipInfo.gainLinear;
    clip.pan = clipInfo.pan;
    clip.playbackRate = clipInfo.playbackRate;
    clip.pitchSemitones = clipInfo.pitchSemitones;
    clip.fadeInSamples = clipInfo.fadeInSamples;
    clip.fadeOutSamples = clipInfo.fadeOutSamples;
    clip.fadeInShape = clipInfo.fadeInShape;
    clip.fadeOutShape = clipInfo.fadeOutShape;
    clip.fadeInOffsetSamples = clipInfo.fadeInOffsetSamples;
    clip.fadeOutOffsetSamples = clipInfo.fadeOutOffsetSamples;
    clip.sliceFadeInSamples = clipInfo.sliceFadeInSamples;
    clip.sliceFadeOutSamples = clipInfo.sliceFadeOutSamples;
    return clip;
}

ClipRenderResult renderClipInto(const ClipRenderState& clip, uint64_t blockStart, uint64_t blockEnd,
                                double* destination, uint32_t engineSampleRate,
                                Interpolators::InterpolationQuality quality) {
    // Verbatim relocation of the per-clip body of renderClips(). The only
    // changes are mechanical: the loop-carried telemetry flag became this
    // result, and each clip-level `continue` became a return of it. Transport
    // and pattern-mode guards stay at the call site; this never sees them.
    ClipRenderResult result{};

        // Preconditions the call site used to guarantee.
        //
        // AudioEngine::renderGraph() returns early when the engine sample rate
        // is zero, so this body never saw one. As a free function that the
        // consolidation renderer also calls, it has to say so itself: with a
        // zero output rate and a clip whose own rate is unset, ratio becomes
        // 0/0 = NaN, the `phase >= totalFrames` guard is false for NaN, and
        // the frame-count clamp then casts NaN to uint32_t — undefined.
        //
        // A zero-length source is the same class: both existing bounds checks
        // are gated on totalFrames > 0, so it would fall through to the
        // direct-rate branch and read past the buffer.
        if (engineSampleRate == 0 || clip.totalFrames == 0) {
            return result;
        }

        if ((!clip.audioData && !(clip.bufferOwner && clip.bufferOwner->isCompact())) || blockEnd <= clip.startSample ||
            blockStart >= clip.endSample) {
            return result;
        }

        const uint64_t start = std::max(blockStart, clip.startSample);
        const uint64_t end = std::min(blockEnd, clip.endSample);
        const uint32_t localOffset = static_cast<uint32_t>(start - blockStart);
        uint32_t framesToRender = static_cast<uint32_t>(end - start);

        // Sample rate ratio
        const double outputRate = static_cast<double>(engineSampleRate);
        const double srcRate = clip.sourceSampleRate > 0.0 ? clip.sourceSampleRate : outputRate;
        const double playbackRate =
            std::isfinite(clip.playbackRate) ? MixMath::clampD(static_cast<double>(clip.playbackRate), 0.25, 4.0) : 1.0;
        // Pitch folds into the same varispeed envelope as Speed: 2^(st/12)
        // multiplies the rate, and the combined factor stays bounded by the
        // existing 0.25..4.0 clamp so phase advancement stays bounded (#746).
        const double pitchSemitones = std::isfinite(clip.pitchSemitones)
                                          ? MixMath::clampD(static_cast<double>(clip.pitchSemitones), -24.0, 24.0)
                                          : 0.0;
        const double varispeed =
            MixMath::clampD(playbackRate * std::pow(2.0, pitchSemitones / 12.0), 0.25, 4.0);
        const double ratio = (srcRate / outputRate) * varispeed;

        // Source position
        const double outputFrameOffset = static_cast<double>(start - clip.startSample);
        double phase = clip.sampleOffset + outputFrameOffset * ratio;

        // Bounds
        const int64_t totalFrames = static_cast<int64_t>(clip.totalFrames);
        const uint64_t totalFrameCount = static_cast<uint64_t>(totalFrames);
        if (totalFrames > 0 && phase >= static_cast<double>(totalFrames)) {
            return result;
        }
        if (totalFrames > 0) {
            const double remaining = static_cast<double>(totalFrames) - phase;
            const uint32_t maxFrames = static_cast<uint32_t>(remaining / ratio);
            framesToRender = std::min(framesToRender, maxFrames);
        }
        if (framesToRender == 0)
            return result;

        const uint32_t channels = clip.channels;
        const uint32_t stride = channels;

        double* dstBase = destination;
        double* dst = dstBase + static_cast<size_t>(localOffset) * 2;

        const uint64_t clipLength = clip.endSample - clip.startSample;
        const bool anchoredIn = clip.fadeInOffsetSamples > 0 || clip.sliceFadeInSamples > 0;
        const bool anchoredOut = clip.fadeOutOffsetSamples > 0 || clip.sliceFadeOutSamples > 0;
        const uint64_t fadeInLen = anchoredIn
                                       ? std::max<uint64_t>(kClipEdgeFadeSamples, clip.fadeInSamples)
                                       : std::min(clipLength,
                                                  std::max<uint64_t>(kClipEdgeFadeSamples, clip.fadeInSamples));
        const uint64_t fadeOutLen = anchoredOut
                                        ? std::max<uint64_t>(kClipEdgeFadeSamples, clip.fadeOutSamples)
                                        : std::min(clipLength,
                                                   std::max<uint64_t>(kClipEdgeFadeSamples, clip.fadeOutSamples));
        // A ramp is x in [0,1] (0 silent, 1 full). Equal power bends it so two ramps that cross keep their
        // combined power steady: sin for the rising side, and the falling side is the same curve read backwards.
        const auto shapeRamp = [](double x, uint8_t shape) {
            return shape == static_cast<uint8_t>(FadeShape::EqualPower) ? std::sin(x * 1.5707963267948966) : x;
        };
        const auto clipFadeAt = [&clip, fadeInLen, fadeOutLen, &shapeRamp](uint64_t projectSample) {
            double fade = 1.0;
            const uint64_t sinceStart = projectSample - clip.startSample;
            const uint64_t untilEnd = clip.endSample - projectSample;
            if (fadeInLen > 0) {
                const uint64_t pos = sinceStart + clip.fadeInOffsetSamples;
                if (pos < fadeInLen) {
                    fade = std::min(fade, shapeRamp(static_cast<double>(pos) / static_cast<double>(fadeInLen),
                                                    clip.fadeInShape));
                }
            }
            if (fadeOutLen > 0) {
                const uint64_t remaining = untilEnd + clip.fadeOutOffsetSamples;
                if (remaining < fadeOutLen) {
                    fade = std::min(fade, shapeRamp(static_cast<double>(remaining) /
                                                        static_cast<double>(fadeOutLen),
                                                    clip.fadeOutShape));
                }
            }
            if (clip.sliceFadeInSamples > 0 && sinceStart < clip.sliceFadeInSamples) {
                fade = std::min(fade, static_cast<double>(sinceStart) /
                                          static_cast<double>(clip.sliceFadeInSamples));
            }
            if (clip.sliceFadeOutSamples > 0 && untilEnd < clip.sliceFadeOutSamples) {
                fade = std::min(fade, static_cast<double>(untilEnd) /
                                          static_cast<double>(clip.sliceFadeOutSamples));
            }
            return fade;
        };
        // Clip pan is an instance-level stereo balance before the insert.
        // Centre must remain unity so opening the editor cannot change old
        // projects or stack a second -3 dB centre law with the insert pan.
        const double clipPan = MixMath::clampD(static_cast<double>(clip.pan), -1.0, 1.0);
        const double clipGain = static_cast<double>(clip.gain);
        const double clipGainL = clipGain * (clipPan > 0.0 ? 1.0 - clipPan : 1.0);
        const double clipGainR = clipGain * (clipPan < 0.0 ? 1.0 + clipPan : 1.0);

        const double phaseEnd = static_cast<double>(totalFrames);
        const bool directRate = std::abs(ratio - 1.0) < 1e-9;
        // The first source frame the direct-rate path reads; it advances one frame per output frame.
        const uint64_t directStart = static_cast<uint64_t>(phase);
        if (!directRate)
            result.usedSampleRateConversion = true;

        // Mixes @p n output frames. `data` holds source frames [base, base + dataFrames) of the clip's
        // audio as float; for float32 sources that is the whole file (base 0), for compact PCM it is a
        // window converted just for this call. Every index below is relative to `base`, so the arithmetic
        // is the same whichever storage the source uses. `phase` is carried by the caller (accumulated
        // exactly as before) and `first` is the output frame this call starts at.
        const auto mixFrames = [&](const float* data, int64_t dataFrames, int64_t base, uint32_t first, uint32_t n,
                                   double& phase) {
            const uint64_t startHere = start + first;
            double* dstHere = dst + static_cast<size_t>(first) * 2;
            const uint64_t dataFramesU = static_cast<uint64_t>(dataFrames);
            const double rel = static_cast<double>(base);
        // Fast path: matching sample rates - direct copy to double
        if (directRate) {
            const float* src = data + (directStart + first - static_cast<uint64_t>(base)) * stride;
            for (uint32_t i = 0; i < n; ++i) {
                // Micro-fade at clip edges to avoid clicks/crackles.
                const uint64_t projectSample = startHere + i;
                const double fade = clipFadeAt(projectSample);

                // Sanitize clip source reads: a corrupted audio file can
                // contain NaN/Inf that would otherwise poison the mix.
                double sL, sR;
                if (channels == 1) {
                    sL = MixMath::sanitizeMix(static_cast<double>(src[i]));
                    sR = sL;
                } else {
                    sL = MixMath::sanitizeMix(static_cast<double>(src[i * 2]));
                    sR = MixMath::sanitizeMix(static_cast<double>(src[i * 2 + 1]));
                }

                dstHere[i * 2] += sL * clipGainL * fade;
                dstHere[i * 2 + 1] += sR * clipGainR * fade;
            }
        } else {
            // Resampling - use selected quality; phaseEnd (the file's end) is hoisted above

            if (channels == 1) {
                // Mono Resampling — use the same quality interpolators as stereo.
                // The mono path reads a single float per frame, so we duplicate to L/R.
                switch (quality) {
                case Interpolators::InterpolationQuality::Cubic:
                    for (uint32_t i = 0; i < n && phase < phaseEnd; ++i) {
                        const uint64_t projectSample = startHere + i;
                        const double fade = clipFadeAt(projectSample);
                        float sample = 0.0f;
                        uint64_t idx = static_cast<uint64_t>(phase - rel);
                        double frac = (phase - rel) - static_cast<double>(idx);
                        // Catmull-Rom 4-point on mono data
                        float s0 = (idx > 0) ? data[idx - 1] : data[idx];
                        float s1 = data[idx];
                        float s2 = (idx + 1 < dataFramesU) ? data[idx + 1] : data[idx];
                        float s3 = (idx + 2 < dataFramesU) ? data[idx + 2] : s2;
                        double f = frac;
                        sample = static_cast<float>(0.5 * ((2.0 * s1) + (-s0 + s2) * f +
                                                           (2.0 * s0 - 5.0 * s1 + 4.0 * s2 - s3) * f * f +
                                                           (-s0 + 3.0 * s1 - 3.0 * s2 + s3) * f * f * f));
                        const double s = MixMath::sanitizeMix(static_cast<double>(sample));
                        dstHere[i * 2] += s * clipGainL * fade;
                        dstHere[i * 2 + 1] += s * clipGainR * fade;
                        phase += ratio;
                    }
                    return;
                case Interpolators::InterpolationQuality::Sinc8:
                case Interpolators::InterpolationQuality::Sinc16:
                case Interpolators::InterpolationQuality::Sinc32:
                case Interpolators::InterpolationQuality::Sinc64:
                    // Sinc on mono: compute weighted sum, duplicate to L/R
                    for (uint32_t i = 0; i < n && phase < phaseEnd; ++i) {
                        const uint64_t projectSample = startHere + i;
                        const double fade = clipFadeAt(projectSample);
                        double val =
                            Interpolators::sincInterpolateMono(data, dataFramesU, phase - rel, quality);
                        const double v = MixMath::sanitizeMix(static_cast<double>(val));
                        dstHere[i * 2] += v * clipGainL * fade;
                        dstHere[i * 2 + 1] += v * clipGainR * fade;
                        phase += ratio;
                    }
                    return;
                default:
                    // Linear fallback
                    for (uint32_t i = 0; i < n && phase < phaseEnd; ++i) {
                        const uint64_t projectSample = startHere + i;
                        const double fade = clipFadeAt(projectSample);
                        uint64_t idx = static_cast<uint64_t>(phase - rel);
                        double frac = (phase - rel) - static_cast<double>(idx);
                        float s0 = data[idx];
                        float s1 = (idx + 1 < dataFramesU) ? data[idx + 1] : s0;
                        double val = s0 + frac * (s1 - s0);
                        const double v = MixMath::sanitizeMix(static_cast<double>(val));
                        dstHere[i * 2] += v * clipGainL * fade;
                        dstHere[i * 2 + 1] += v * clipGainR * fade;
                        phase += ratio;
                    }
                    return;
                }
            }

            // Select interpolator at block level, not per-sample
            // Block snapshot, matching mono above and every other cached
            // atomic renderGraph() takes once per block (slot map, params,
            // meter snapshots, pattern mode, and this same quality value at
            // its line 2168 read). Loading it again here let stereo observe a
            // different quality from mono inside one block, and potentially a
            // different one per clip — incoherent with the snapshot the
            // context already carries, and unreachable once this body becomes
            // a free kernel that has no engine to load from.
            switch (quality) {
            case Interpolators::InterpolationQuality::Cubic:
                for (uint32_t i = 0; i < n && phase < phaseEnd; ++i) {
                    float outL, outR;
                    Interpolators::CubicInterpolator::interpolate(data, dataFrames, phase - rel, outL, outR);
                    const uint64_t projectSample = startHere + i;
                    const double fade = clipFadeAt(projectSample);
                    dstHere[i * 2] += MixMath::sanitizeMix(static_cast<double>(outL)) * clipGainL * fade;
                    dstHere[i * 2 + 1] += MixMath::sanitizeMix(static_cast<double>(outR)) * clipGainR * fade;
                    phase += ratio;
                }
                break;
            case Interpolators::InterpolationQuality::Sinc8:
                for (uint32_t i = 0; i < n && phase < phaseEnd; ++i) {
                    float outL, outR;
                    Interpolators::Sinc8Interpolator::interpolate(data, dataFrames, phase - rel, outL, outR);
                    const uint64_t projectSample = startHere + i;
                    const double fade = clipFadeAt(projectSample);
                    dstHere[i * 2] += MixMath::sanitizeMix(static_cast<double>(outL)) * clipGainL * fade;
                    dstHere[i * 2 + 1] += MixMath::sanitizeMix(static_cast<double>(outR)) * clipGainR * fade;
                    phase += ratio;
                }
                break;
            case Interpolators::InterpolationQuality::Sinc16:
                for (uint32_t i = 0; i < n && phase < phaseEnd; ++i) {
                    float outL, outR;
                    Interpolators::Sinc16Interpolator::interpolate(data, dataFrames, phase - rel, outL, outR);
                    const uint64_t projectSample = startHere + i;
                    const double fade = clipFadeAt(projectSample);
                    dstHere[i * 2] += MixMath::sanitizeMix(static_cast<double>(outL)) * clipGainL * fade;
                    dstHere[i * 2 + 1] += MixMath::sanitizeMix(static_cast<double>(outR)) * clipGainR * fade;
                    phase += ratio;
                }
                break;
            case Interpolators::InterpolationQuality::Sinc32:
                for (uint32_t i = 0; i < n && phase < phaseEnd; ++i) {
                    float outL, outR;
                    Interpolators::Sinc32Interpolator::interpolate(data, dataFrames, phase - rel, outL, outR);
                    const uint64_t projectSample = startHere + i;
                    const double fade = clipFadeAt(projectSample);
                    dstHere[i * 2] += MixMath::sanitizeMix(static_cast<double>(outL)) * clipGainL * fade;
                    dstHere[i * 2 + 1] += MixMath::sanitizeMix(static_cast<double>(outR)) * clipGainR * fade;
                    phase += ratio;
                }
                break;
            case Interpolators::InterpolationQuality::Sinc64:
                for (uint32_t i = 0; i < n && phase < phaseEnd; ++i) {
                    float outL, outR;
                    Interpolators::Sinc64Interpolator::interpolate(data, dataFrames, phase - rel, outL, outR);
                    const uint64_t projectSample = startHere + i;
                    const double fade = clipFadeAt(projectSample);
                    dstHere[i * 2] += MixMath::sanitizeMix(static_cast<double>(outL)) * clipGainL * fade;
                    dstHere[i * 2 + 1] += MixMath::sanitizeMix(static_cast<double>(outR)) * clipGainR * fade;
                    phase += ratio;
                }
                break;
            }
        }
        };

        // float32 source: the whole file is the window.
        const AudioBufferData* owner = clip.bufferOwner.get();
        if (!owner || !owner->isCompact()) {
            double carried = phase;
            mixFrames(clip.audioData, totalFrames, 0, 0, framesToRender, carried);
            return result;
        }

        // Compact PCM source: convert a window of source frames to float for each slice of output, then run
        // the same arithmetic. The window reaches kWindowMargin frames either side of what the slice reads
        // (more than any interpolator's reach), and is clipped to the file, so the file's start and end
        // clamp exactly as they do for a float32 source. Stack scratch: nothing is allocated here.
        constexpr int64_t kWindowMargin = 128;
        constexpr int64_t kMaxWindowFrames = 8192;
        constexpr uint32_t kMaxSliceFrames = 1024;
        float scratch[kMaxWindowFrames * 2];
        if (channels > 2)
            return result; // tryCompact() never compacts these
        const double perOutput = std::max(ratio, 1.0);
        const uint32_t slice = static_cast<uint32_t>(std::max<double>(
            1.0, std::min<double>(kMaxSliceFrames, (kMaxWindowFrames - 2 * kWindowMargin - 2) / perOutput)));
        double carried = phase;
        for (uint32_t first = 0; first < framesToRender;) {
            if (!directRate && !(carried < phaseEnd))
                break;
            const uint32_t n = std::min(slice, framesToRender - first);
            const double lo = directRate ? static_cast<double>(directStart + first) : carried;
            const double hi = lo + static_cast<double>(n) * ratio;
            const int64_t w0 = std::max<int64_t>(0, static_cast<int64_t>(std::floor(lo)) - kWindowMargin);
            const int64_t w1 = std::min<int64_t>(totalFrames, static_cast<int64_t>(std::ceil(hi)) + kWindowMargin + 1);
            if (w1 <= w0)
                break;
            owner->copyFloats(static_cast<uint64_t>(w0) * channels, static_cast<uint64_t>(w1 - w0) * channels, scratch);
            mixFrames(scratch, w1 - w0, w0, first, n, carried);
            first += n;
        }
    return result;
}

} // namespace ClipRenderKernel
} // namespace Audio
} // namespace Aestra

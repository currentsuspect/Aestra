// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// DenoiseProcessor — SPEC-030 / FD-105: take a clip's audio, run DeepFilterNet's `deep-filter` program on it, hand back
// the cleaned audio with exactly the same length and sample rate.
//
//   region (source rate) -> 48 kHz float -> ~10 s chunks with 0.5 s of extra audio each side, numbered WAVs in a job
//   folder on DISK (never tmpfs) -> ONE `deep-filter -D -a <atten> -o out chunk000.wav chunk001.wav ...` (the model
//   loads once) at low priority -> 16-bit WAVs -> equal-gain crossfades over the overlaps -> back to the source rate,
//   padded or trimmed to the region's length
//
// Why chunks: real speech runs at about 1x realtime on a laptop, so a long clip is minutes of work. Chunks give REAL
// progress (finished output files / total, polled while the helper runs) and bound what is lost if it is stopped. Each
// chunk is denoised with half a second of real audio either side, so the model has warmed up by the time it reaches the
// part that is kept; the join happens in the middle of the overlap.
//
// `-D` removes the model's delay so each chunk stays sample-aligned; it also shortens each output by that delay (1440
// samples at 48 kHz measured with 0.5.6), which only ever falls in a part that is discarded (inside an overlap) or at
// the very end of the clip, where it is padded with silence. The helper is deterministic: the same audio and
// attenuation give the same samples.
//
// Blocking. Call from a worker thread. Nothing here touches project state.

#include "Models/ClipSource.h"

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <string>

namespace Aestra {
namespace Audio {

inline constexpr const char* kDeepFilterVersion = "0.5.6";
inline constexpr float kDefaultDenoiseAttenuationDb =
    12.0f; ///< owner-proven on ep03: over-processing sounds worse than noise
inline constexpr uint32_t kDenoiseModelRate = 48000;

struct DenoiseOptions {
    float attenuationDb = kDefaultDenoiseAttenuationDb; ///< 0..100; clamped
    std::string helperPath;                             ///< the deep-filter executable
    /// 0 = scale with the clip: 60 s + 6 x its duration (real speech is ~1x realtime on a loaded laptop).
    std::chrono::milliseconds timeout{0};
    const std::atomic<bool>* stop = nullptr; ///< set to kill the helper (app shutdown)
    /// Progress 0..1, about four times a second, on the calling thread. @c real is true once it is a count (finished
    /// chunks / chunks); before the first chunk is done it is false and the fraction only creeps (never past one
    /// chunk's share), so the bar is not dead for the first twenty seconds.
    std::function<void(float fraction, bool real)> progress;
    int workers = 0;            ///< helper processes in parallel; 0 = two on machines with four or more cores, else one
    double chunkSeconds = 10.0; ///< 0 = the whole clip as one chunk
    double overlapSeconds = 0.5; ///< extra real audio each side of a chunk
    std::string scratchRoot;     ///< where the job folder goes; empty = jobScratchRoot() (disk)
    int niceness = 10;           ///< the helper runs at low priority so it never starves the audio and UI threads
};

/// 60 s + 6 x @p audioSeconds.
std::chrono::milliseconds denoiseTimeoutFor(double audioSeconds);

struct DenoiseOutcome {
    bool ok = false;
    std::string error;                       ///< one plain sentence when !ok
    std::shared_ptr<AudioBufferData> buffer; ///< same sample rate, channels and frame count as the input
    std::string renderedPath;                ///< WAV written by the caller off the UI thread (DenoiseService), empty until then
};

DenoiseOutcome denoiseBuffer(const AudioBufferData& region, const DenoiseOptions& options);

/// Where the downloaded helper lives: $XDG_DATA_HOME/Aestra/tools/deep-filter-0.5.6[.exe] (the platform's data folder
/// elsewhere). Does not create anything.
std::string denoiseHelperStoragePath();

/// The helper to run, or empty when there is none yet: $AESTRA_DEEPFILTER_PATH if it names an executable file (it skips
/// the download, for tests and development), else the stored copy if present and executable.
std::string denoiseInstalledHelperPath();

/// Convert interleaved audio between sample rates, keeping the first sample on the first sample (no delay): exactly
/// round(frames * dst / src) frames out. Shared by Denoise's 48 kHz round trip.
std::vector<float> resampleInterleaved(const std::vector<float>& in, uint32_t channels, uint32_t srcRate,
                                       uint32_t dstRate);

} // namespace Audio
} // namespace Aestra

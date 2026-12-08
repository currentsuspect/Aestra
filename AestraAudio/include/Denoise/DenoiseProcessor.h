// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// DenoiseProcessor — SPEC-030 / FD-105: take a clip's audio, run DeepFilterNet's `deep-filter` program on it, hand back
// the cleaned audio with exactly the same length and sample rate.
//
//   region (source rate) -> 48 kHz float WAV in a private temp folder -> deep-filter -D -a <atten> -> 16-bit WAV
//   -> float, back to the source rate -> padded/trimmed to the region's length
//
// `-D` removes the model's delay so the result is sample-aligned; it also shortens the output by that delay (1440
// samples at 48 kHz measured with 0.5.6), so the tail is padded with silence to the input length. The helper is
// deterministic: the same audio and attenuation give the same samples.
//
// Blocking. Call from a worker thread. Nothing here touches project state.

#include "Models/ClipSource.h"

#include <atomic>
#include <chrono>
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
    std::chrono::milliseconds timeout = std::chrono::minutes(10);
    const std::atomic<bool>* stop = nullptr; ///< set to kill the helper (app shutdown)
};

struct DenoiseOutcome {
    bool ok = false;
    std::string error;                       ///< one plain sentence when !ok
    std::shared_ptr<AudioBufferData> buffer; ///< same sample rate, channels and frame count as the input
};

DenoiseOutcome denoiseBuffer(const AudioBufferData& region, const DenoiseOptions& options);

/// Where the downloaded helper lives: $XDG_DATA_HOME/Aestra/tools/deep-filter-0.5.6[.exe] (the platform's data folder
/// elsewhere). Does not create anything.
std::string denoiseHelperStoragePath();

/// The helper to run, or empty when there is none yet: $AESTRA_DEEPFILTER_PATH if it names an executable file (it skips
/// the download, for tests and development), else the stored copy if present and executable.
std::string denoiseInstalledHelperPath();

/// Seconds the helper needs for @p audioSeconds of audio, for a progress estimate (measured ~0.025 s per second of
/// audio, plus start-up).
double estimateDenoiseSeconds(double audioSeconds);

/// Convert interleaved audio between sample rates, keeping the first sample on the first sample (no delay): exactly
/// round(frames * dst / src) frames out. Shared by Denoise's 48 kHz round trip.
std::vector<float> resampleInterleaved(const std::vector<float>& in, uint32_t channels, uint32_t srcRate,
                                       uint32_t dstRate);

} // namespace Audio
} // namespace Aestra

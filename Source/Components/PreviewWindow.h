// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace AestraUI {

/**
 * @brief Which seconds of a sound the browser's preview draws (owner, 22 Dec 2026: the seconds that are playing, not
 * the entire thing).
 *
 * Levels are kept at a fixed rate per second, so a place in the picture is a time in the sound whatever its length.
 * They used to be a fixed count stretched over however much was decoded, while the playhead ran over what the engine
 * was playing: the two only agreed for a sound shorter than both.
 */
namespace PreviewWindow {

constexpr double kLevelsPerSecond = 200.0;
/// What a click on a sound plays, and so the most the picture shows at once.
constexpr double kSpanSeconds = 8.0;
/// The most the preview engine decodes for one sound (a seek after the end plays on past the first span).
constexpr double kDecodeSeconds = 60.0;

struct Window {
    double start = 0.0;
    double span = 0.0;
    double timeAt(double fraction) const { return start + std::clamp(fraction, 0.0, 1.0) * span; }
    double fractionOf(double seconds) const { return span > 0.0 ? (seconds - start) / span : 0.0; }
};

/// Peak level per slice, 0..1, averaged across channels.
inline std::vector<float> levels(const std::vector<float>& samples, uint32_t channels, uint32_t sampleRate) {
    std::vector<float> out;
    if (samples.empty() || channels == 0 || sampleRate == 0) return out;
    const size_t frames = samples.size() / channels;
    const double perSlice = sampleRate / kLevelsPerSecond;
    out.assign(static_cast<size_t>(std::ceil(frames / perSlice)), 0.0f);
    for (size_t f = 0; f < frames; ++f) {
        float sum = 0.0f;
        for (uint32_t c = 0; c < channels; ++c) sum += std::abs(samples[f * channels + c]);
        float& slot = out[std::min(out.size() - 1, static_cast<size_t>(f / perSlice))];
        slot = std::max(slot, std::min(1.0f, sum / static_cast<float>(channels)));
    }
    return out;
}

/// The seconds to draw: all of a short sound; of a longer one, one span that keeps the playhead in its middle.
inline Window at(double playhead, double lengthSeconds) {
    if (!(lengthSeconds > 0.0)) return {};
    Window w;
    w.span = std::min(kSpanSeconds, lengthSeconds);
    w.start = std::clamp(playhead - w.span * 0.5, 0.0, lengthSeconds - w.span);
    return w;
}

/// The loudest level between two times; silence outside the sound.
inline float peak(const std::vector<float>& levels, double from, double to) {
    const double last = static_cast<double>(levels.size());
    const auto a = static_cast<size_t>(std::clamp(std::floor(from * kLevelsPerSecond + 1e-6), 0.0, last));
    const auto b = static_cast<size_t>(std::clamp(std::ceil(to * kLevelsPerSecond - 1e-6), 0.0, last));
    float level = 0.0f;
    for (size_t i = a; i < b; ++i) level = std::max(level, levels[i]);
    return level;
}

} // namespace PreviewWindow
} // namespace AestraUI

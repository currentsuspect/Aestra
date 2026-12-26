// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <cmath>

namespace Aestra::Audio {

/**
 * What a mixer track listens to, kept in one saved number (MixerChannel::getInputChannelIndex):
 *   0, 1, 2 …      one hardware input, in the middle
 *   -1             nothing
 *   -2             Auto: every input mixed to one
 *   -3, -4, -5 …   a stereo pair: inputs 1+2, 2+3, 3+4 …
 * Pairs sit below -2 because older versions clamp what they load to -2: they open such a project on Auto and still
 * record, where a large positive number would have pointed them at an input that does not exist.
 */
namespace InputSelection {

inline constexpr int kNone = -1;
inline constexpr int kAuto = -2;
inline constexpr int kHighestInput = 1024;
inline constexpr int kLowestPair = kAuto - 1 - kHighestInput;

/** The pair whose left side is hardware input @p left (0-based); its right side is the next input. */
constexpr int stereoPair(int left) noexcept { return kAuto - 1 - left; }
constexpr bool isStereoPair(int selection) noexcept { return selection < kAuto; }
constexpr int pairLeft(int selection) noexcept { return kAuto - 1 - selection; }

/** What a saved number means: anything outside the ranges above falls back as it always has. */
inline int fromSaved(double saved, int fallback) noexcept {
    if (!std::isfinite(saved)) return fallback;
    if (saved < static_cast<double>(kLowestPair)) return kAuto;
    return saved > static_cast<double>(kHighestInput) ? kHighestInput : static_cast<int>(saved);
}

/** One frame of what @p selection hears, from interleaved hardware input. A pair whose right input is missing (another
 *  interface is plugged in) plays its left on both sides. A sample that is not a number is silence. Realtime-safe. */
struct Frame {
    float left = 0.0f;
    float right = 0.0f;
};
constexpr bool isHeard(int selection, int inputs) noexcept {
    if (inputs <= 0 || selection == kNone) return false;
    if (selection == kAuto) return true;
    return (isStereoPair(selection) ? pairLeft(selection) : selection) < inputs;
}
inline Frame read(const float* frame, int selection, int inputs) noexcept {
    if (!isHeard(selection, inputs)) return {};
    const auto clean = [frame](int ch) { return std::isfinite(frame[ch]) ? frame[ch] : 0.0f; };
    if (selection == kAuto) {
        float sum = 0.0f;
        for (int ch = 0; ch < inputs; ++ch) sum += clean(ch);
        sum *= 1.0f / static_cast<float>(inputs);
        if (!std::isfinite(sum)) sum = 0.0f; // samples can be sound one by one and too big together
        return {sum, sum};
    }
    if (!isStereoPair(selection)) return {clean(selection), clean(selection)};
    const int left = pairLeft(selection);
    return {clean(left), clean(left + 1 < inputs ? left + 1 : left)};
}

} // namespace InputSelection
} // namespace Aestra::Audio

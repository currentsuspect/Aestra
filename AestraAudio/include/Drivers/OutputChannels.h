// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <algorithm>
#include <cstdint>

namespace Aestra {
namespace Audio {

/**
 * @brief Interleaved audio of @p from channels as @p to channels, for an output that is not laid out like the mix.
 *
 * A surround output gets the mix in its first channels, which are front left and right, and silence in the others. A mono
 * one gets the average. Real-time safe.
 */
inline void fitOutputChannels(const float* in, uint32_t from, float* out, uint32_t to, uint32_t frames) {
    for (uint32_t frame = 0; frame < frames; ++frame, in += from, out += to) {
        if (to == 1 && from > 1) {
            float sum = 0.0f;
            for (uint32_t channel = 0; channel < from; ++channel) sum += in[channel];
            out[0] = sum / static_cast<float>(from);
            continue;
        }
        std::copy_n(in, std::min(from, to), out);
        if (to > from) std::fill(out + from, out + to, 0.0f);
    }
}

} // namespace Audio
} // namespace Aestra

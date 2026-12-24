// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// The audio thread's side of delay compensation: a track waiting for slower ones, and one route out of a track (its main
// output or a send) waiting for a slower route out of the same track. Nothing here allocates or locks.

#include "Core/AudioGraphState.h"

#include <atomic>
#include <cstdint>

namespace Aestra::Audio {

/// Delay a whole track, in place, by what the solver published for it. `comp` may be null.
inline void applyTrackCompensation(TrackCompensationState* const comp, double* const audio, uint32_t numFrames) noexcept {
    // Compensation must apply to dry tracks too; those are often the tracks
    // delayed to align with a parallel latent path elsewhere in the graph.
    // The ring is prepared off-RT and only for tracks with a nonzero delay, so a
    // null pointer here means "nothing to compensate" rather than an error.
    //
    // The published unit is one immutable CompensationRingDescriptor behind an
    // atomic pointer (PR #730 follow-up): RT acquire-loads it once per block and
    // reads {buffer, capacity, delay, generation} from it, so publications never
    // interleave into a mixed-generation snapshot. The `delay < capacity` guard
    // stays verbatim: delays at or beyond the old 16384-frame ring pass through
    // uncompensated, and changing that would silently alter mix alignment.
    const CompensationRingDescriptor* desc = comp ? comp->published.load(std::memory_order_acquire) : nullptr;
    if (desc != nullptr && desc->delaySamples > 0 && desc->buffer != nullptr) {
        const uint32_t delay = desc->delaySamples;
        const uint32_t capacity = desc->capacityFrames;
        if (capacity > 0 && delay < capacity) {
            float* const ring = desc->buffer;
            double* dOut = audio;
            uint32_t writePos = comp->compensationWritePos;
            // The ring length is not a power of two, so the wrap is a conditional
            // subtract rather than a mask. `delay < capacity` is checked above,
            // so `writePos + capacity - delay` is always in
            // [capacity - delay, 2 * capacity - delay) and one subtract brings it
            // back inside the ring. The old `% capacity` cost a real division
            // sequence twice per sample, in the one loop that runs for every
            // sample of every track with a delay to compensate.
            for (uint32_t k = 0; k < numFrames; ++k) {
                uint32_t readPos = writePos + capacity - delay;
                if (readPos >= capacity) {
                    readPos -= capacity;
                }

                ring[writePos * 2] = static_cast<float>(dOut[k * 2]);
                ring[writePos * 2 + 1] = static_cast<float>(dOut[k * 2 + 1]);

                dOut[k * 2] = static_cast<double>(ring[readPos * 2]);
                dOut[k * 2 + 1] = static_cast<double>(ring[readPos * 2 + 1]);

                ++writePos;
                if (writePos == capacity) {
                    writePos = 0;
                }
            }
            comp->compensationWritePos = writePos;
        }
    }

    // RT acknowledgement: once this block is done with the descriptor it observed,
    // publish that generation. Control acquire-loads it before reclaiming retired
    // generations, so no buffer is freed while an RT block may still read it.
    // Monotonic (control publishes ascending generations), so a relaxed read suffices.
    if (comp != nullptr) {
        const uint32_t observed = desc ? desc->generation : 0;
        const uint32_t acked = comp->ackedGeneration.load(std::memory_order_relaxed);
        if (observed > acked) {
            comp->ackedGeneration.store(observed, std::memory_order_release);
        }
    }
}

/// The edge when it has a delay to apply and a ring to do it with; null when the route goes straight through.
inline EdgeDelayState* delayInUse(EdgeDelayState* const edge) noexcept {
    if (!edge) return nullptr;
    const uint32_t delay = edge->compensationSamples.load(std::memory_order_acquire);
    const uint32_t mask = edge->capacityMask.load(std::memory_order_acquire);
    // A delay beyond the ring should not happen (it is sized off the audio thread); straight through beats garbage.
    return delay > 0 && delay <= mask && edge->bufferPtr.load(std::memory_order_acquire) ? edge : nullptr;
}

/// Unity gain, for a source whose gain is already in it.
struct UnityGain {
    double next() const noexcept { return 1.0; }
};

/// Add `source` to `dest` through the edge's delay, if it has one. A null source plays silence in and a null dest hears
/// nothing, but the ring keeps moving, so nothing old comes out when the route is heard again.
template <typename GainL, typename GainR>
inline void mixThroughEdge(EdgeDelayState* edge, const double* source, double* dest, uint32_t numFrames, GainL& gainL,
                           GainR& gainR) noexcept {
    edge = delayInUse(edge);
    if (!edge) {
        if (!source || !dest) return;
        for (uint32_t i = 0; i < numFrames; ++i) {
            const double left = gainL.next(), right = gainR.next();
            dest[i * 2] += source[i * 2] * left;
            dest[i * 2 + 1] += source[i * 2 + 1] * right;
        }
        return;
    }
    float* const ring = edge->bufferPtr.load(std::memory_order_acquire);
    const uint32_t mask = edge->capacityMask.load(std::memory_order_acquire);
    const uint32_t delay = edge->compensationSamples.load(std::memory_order_acquire);
    uint32_t writePos = edge->writePos.load(std::memory_order_relaxed);
    for (uint32_t i = 0; i < numFrames; ++i, ++writePos) {
        const double left = gainL.next(), right = gainR.next();
        const uint32_t w = writePos & mask, r = (writePos - delay) & mask;
        ring[w * 2] = source ? static_cast<float>(source[i * 2]) : 0.0f;
        ring[w * 2 + 1] = source ? static_cast<float>(source[i * 2 + 1]) : 0.0f;
        if (!dest) continue;
        dest[i * 2] += static_cast<double>(ring[r * 2]) * left;
        dest[i * 2 + 1] += static_cast<double>(ring[r * 2 + 1]) * right;
    }
    edge->writePos.store(writePos, std::memory_order_release);
}

inline void mixThroughEdge(EdgeDelayState* edge, const double* source, double* dest, uint32_t numFrames) noexcept {
    UnityGain left, right;
    mixThroughEdge(edge, source, dest, numFrames, left, right);
}

} // namespace Aestra::Audio

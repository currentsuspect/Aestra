// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "RealtimeThreadGuard.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace Aestra {
namespace Audio {

/// Mixes one insert effect with the sound that went into it: the slot's dry/wet knob and its on/off switch.
///
/// An effect that reports a delay hands its sound back late, so the dry sound waits the same time; mixed without that,
/// the two cancel at some frequencies. Turning the knob glides and the switch fades, so neither clicks.
///
/// The control thread calls prepare(); one audio thread calls begin() and finish() around the effect.
class EffectSlotBlend {
public:
    /// Control thread. Makes room for @p latency samples and blocks of @p maxBlock frames.
    void prepare(uint32_t latency, uint32_t maxBlock, double sampleRate) {
        const size_t needed = static_cast<size_t>(latency) + std::max(maxBlock, kSmallestBlock);
        const Ring* ring = m_ring.load(std::memory_order_relaxed);
        if (!ring || ring->frames() < needed) {
            auto larger = std::make_unique<Ring>(needed);
            m_ring.store(larger.get(), std::memory_order_release);
            m_rings.push_back(std::move(larger)); // the audio thread may still be on the old one, so it stays
        }
        m_latency.store(latency, std::memory_order_release);
        m_fadeStep.store(static_cast<float>(1.0 / (kFadeSeconds * std::max(1.0, sampleRate))), std::memory_order_relaxed);
    }

    /// Control thread. Runs @p work while the audio thread leaves the effect alone, if the effect is switched off and has
    /// faded out. Should a block arrive meanwhile, it passes the effect by.
    template <class Work> bool whileResting(Work&& work) {
        bool idle = false;
        if (!m_inUse.compare_exchange_strong(idle, true, std::memory_order_acq_rel))
            return false;
        const bool resting = m_resting.load(std::memory_order_acquire);
        if (resting)
            work();
        m_inUse.store(false, std::memory_order_release);
        return resting;
    }

    /// Control thread. The next block starts as the slot is set, with no fade or glide left over from before.
    void restart() noexcept { m_restart.store(true, std::memory_order_release); }

    /// Audio thread, before the effect; finish() must follow when it is true. False when the effect is off and silent: leave @p buffer as it is.
    bool begin(const float* const* buffer, uint32_t channels, uint32_t frames, float mix,
               bool on) noexcept AESTRA_RT_NONBLOCKING {
        if (m_restart.load(std::memory_order_acquire)) {
            m_restart.store(false, std::memory_order_release);
            m_held = 0;
            m_fade = on ? 1.0f : 0.0f;
            m_mix = mix;
        }
        if (!on && m_fade <= 0.0f) {
            m_held = 0;
            m_resting.store(true, std::memory_order_release);
            return false;
        }
        bool idle = false;
        if (!m_inUse.compare_exchange_strong(idle, true, std::memory_order_acq_rel))
            return false; // the control thread is clearing it
        m_resting.store(false, std::memory_order_release);
        Ring* ring = m_ring.load(std::memory_order_acquire);
        if (ring != m_active) {
            m_active = ring;
            m_held = 0;
        }
        m_start = m_position;
        if (ring && frames <= ring->frames()) {
            for (uint32_t ch = 0; ch < std::min(channels, kChannels); ++ch) {
                if (!buffer[ch])
                    continue;
                for (uint32_t i = 0; i < frames; ++i)
                    ring->side[ch][(m_start + i) & ring->mask] = buffer[ch][i];
            }
        }
        return true;
    }

    /// Audio thread, after the effect, which wrote over @p buffer. @p failed: the effect gave nothing
    /// usable, and the caller has silenced @p buffer.
    void finish(float** buffer, uint32_t channels, uint32_t frames, float mix, bool on,
                bool failed) noexcept AESTRA_RT_NONBLOCKING {
        const Ring* ring = m_active;
        const bool plain = on && !failed && m_fade >= 1.0f && m_mix >= kFull && mix >= kFull;
        const uint32_t latency = m_latency.load(std::memory_order_acquire);
        const bool fits = ring && static_cast<size_t>(latency) + frames <= ring->frames();
        const float fadeStep = m_fadeStep.load(std::memory_order_relaxed) * (on ? 1.0f : -1.0f);
        // Switched on, the effect's first sound arrives a latency later. Fading in before that would let it start abruptly.
        const uint32_t wait = on && m_held < latency ? latency - static_cast<uint32_t>(m_held) : 0;
        const auto fadeAfter = [&](uint32_t played) {
            return std::clamp(m_fade + fadeStep * static_cast<float>(played - std::min(played, wait)), 0.0f, 1.0f);
        };
        // Across the block, or over the fade's time if the block is shorter than that.
        const float most = m_fadeStep.load(std::memory_order_relaxed);
        const float mixStep = std::clamp((mix - m_mix) / static_cast<float>(std::max(1u, frames)), -most, most);
        if (!plain && fits) {
            for (uint32_t ch = 0; ch < std::min(channels, kChannels); ++ch) {
                if (!buffer[ch])
                    continue;
                const auto& side = ring->side[ch];
                for (uint32_t i = 0; i < frames; ++i) {
                    const float now = side[(m_start + i) & ring->mask];
                    const float dry = m_held + i >= latency ? side[(m_start + i - latency) & ring->mask] : 0.0f;
                    const float wetGain = m_mix + mixStep * static_cast<float>(i + 1);
                    // A failed effect leaves the dry sound, unless the knob asked for none of it.
                    const float blended = failed ? (mix >= kFull ? 0.0f : dry) : dry * (1.0f - wetGain) + buffer[ch][i] * wetGain;
                    const float t = fadeAfter(i + 1);
                    const float fade = t * t * (3.0f - 2.0f * t); // no corner where it starts or ends
                    buffer[ch][i] = now + (blended - now) * fade;
                }
            }
        }
        const float reached = m_mix + mixStep * static_cast<float>(frames);
        m_mix = std::fabs(mix - reached) < 1.0e-6f ? mix : reached;
        m_fade = fadeAfter(frames);
        m_position += frames;
        m_held = std::min<uint64_t>(m_held + frames, uint64_t{1} << 40);
        m_inUse.store(false, std::memory_order_release);
    }

private:
    static constexpr uint32_t kChannels = 2;
    static constexpr uint32_t kSmallestBlock = 4096;
    static constexpr double kFadeSeconds = 0.005;
    static constexpr float kFull = 0.999f;

    struct Ring {
        explicit Ring(size_t atLeast) {
            size_t size = 1;
            while (size < atLeast)
                size <<= 1;
            mask = size - 1;
            for (auto& channel : side)
                channel.assign(size, 0.0f);
        }
        size_t frames() const noexcept { return mask + 1; }
        size_t mask = 0;
        std::vector<float> side[kChannels];
    };

    std::vector<std::unique_ptr<Ring>> m_rings; // control thread
    std::atomic<Ring*> m_ring{nullptr};
    std::atomic<uint32_t> m_latency{0};
    std::atomic<float> m_fadeStep{1.0f};
    std::atomic<bool> m_resting{false}, m_inUse{false}, m_restart{true};

    // Audio thread only
    Ring* m_active = nullptr;
    uint64_t m_position = 0, m_start = 0;
    uint64_t m_held = 0; // frames of dry sound in the ring since the effect last started
    float m_fade = 1.0f, m_mix = 1.0f;
};

} // namespace Audio
} // namespace Aestra

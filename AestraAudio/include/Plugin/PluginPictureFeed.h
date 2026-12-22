// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "RealtimeThreadGuard.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>

namespace Aestra {
namespace Audio {

/// The sound going into and out of one built-in plugin, for the picture in its open editor.
///
/// EffectChain captures around process(), so a plugin adds nothing to its DSP. The audio thread is the only writer
/// and the UI thread the only reader. With no editor open the cost is one relaxed load per block, and the storage is
/// allocated by the UI thread the first time an editor opens. A read that the writer may have run over is refused
/// rather than returned torn.
class PluginPictureFeed {
public:
    enum Lane : uint32_t { InLeft, InRight, OutLeft, OutRight, kLanes };

    static constexpr uint32_t kFrames = 1u << 14;      ///< ring length: 0.34 s at 48 kHz
    static constexpr uint32_t kMaxCapture = 1u << 12;  ///< most frames one block may add; a longer block keeps its end
    static constexpr uint32_t kMaxRead = kFrames - 2 * kMaxCapture;

    PluginPictureFeed() = default;
    PluginPictureFeed(const PluginPictureFeed&) = delete;
    PluginPictureFeed& operator=(const PluginPictureFeed&) = delete;

    // --- UI thread ---------------------------------------------------------------------------------------------
    void open() {
        if (!m_storage) {
            m_storage = std::make_unique<Storage>();
            m_ring.store(m_storage.get(), std::memory_order_release);
        }
        m_watchers.fetch_add(1, std::memory_order_release);
    }
    void close() { m_watchers.fetch_sub(1, std::memory_order_release); }
    bool isOpen() const noexcept { return m_watchers.load(std::memory_order_relaxed) > 0; }

    /// Frames captured since the plugin was made. The newest frame is position() - 1.
    uint64_t position() const noexcept { return m_position.load(std::memory_order_acquire); }

    /// Copies the @p count frames ending just before @p end. False when they are not (or no longer) held.
    bool read(Lane lane, uint64_t end, uint32_t count, float* out) const noexcept {
        const Storage* ring = m_ring.load(std::memory_order_acquire);
        if (!ring || count > kMaxRead || end < count || end > position())
            return false;
        const uint64_t begin = end - count;
        for (uint32_t i = 0; i < count; ++i)
            out[i] = (*ring)[lane][(begin + i) & kMask].load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        // A block being written now may already have replaced the next kMaxCapture frames.
        return m_position.load(std::memory_order_relaxed) + kMaxCapture <= begin + kFrames;
    }

    double sampleRate() const noexcept { return m_sampleRate.load(std::memory_order_relaxed); }
    void setSampleRate(double rate) noexcept { m_sampleRate.store(rate, std::memory_order_relaxed); }

    // --- Audio thread ------------------------------------------------------------------------------------------
    /// Call before process(), which may write its output over its input. False when nobody is watching.
    bool captureInput(const float* const* in, uint32_t channels, uint32_t frames) noexcept AESTRA_RT_NONBLOCKING {
        if (!isOpen() || !in || channels == 0 || !in[0])
            return false;
        write(InLeft, in[0], frames);
        write(InRight, channels > 1 && in[1] ? in[1] : in[0], frames);
        return true;
    }
    /// Call after process(), only when captureInput() returned true. This makes the block readable.
    void captureOutput(const float* const* out, uint32_t channels, uint32_t frames) noexcept AESTRA_RT_NONBLOCKING {
        if (!out || channels == 0 || !out[0])
            return;
        write(OutLeft, out[0], frames);
        write(OutRight, channels > 1 && out[1] ? out[1] : out[0], frames);
        m_position.store(m_position.load(std::memory_order_relaxed) + std::min(frames, kMaxCapture),
                         std::memory_order_release);
    }

private:
    static constexpr uint32_t kMask = kFrames - 1;
    using Storage = std::array<std::array<std::atomic<float>, kFrames>, kLanes>;

    void write(Lane lane, const float* source, uint32_t frames) noexcept AESTRA_RT_NONBLOCKING {
        Storage* ring = m_ring.load(std::memory_order_acquire);
        if (!ring)
            return;
        const uint32_t count = std::min(frames, kMaxCapture);
        source += frames - count;
        const uint64_t at = m_position.load(std::memory_order_relaxed);
        for (uint32_t i = 0; i < count; ++i)
            (*ring)[lane][(at + i) & kMask].store(source[i], std::memory_order_relaxed);
    }

    std::unique_ptr<Storage> m_storage; ///< owned by the UI thread; freed with the plugin
    std::atomic<Storage*> m_ring{nullptr};
    std::atomic<uint64_t> m_position{0};
    std::atomic<int> m_watchers{0};
    std::atomic<double> m_sampleRate{48000.0};
};

} // namespace Audio
} // namespace Aestra

// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <atomic>
#include <cstdint>

namespace Aestra {
namespace Audio {
namespace Plugins {

/// Is anyone looking at this plugin's analyzer? Recording ten analyzer streams for a closed window was a fifth of the
/// EQ's cost. A reader calls ask() whenever it reads; the audio thread calls take() once per block and records only
/// while the last read is recent. No editor has to remember to switch it on or off.
class AnalyzerDemand {
public:
    static constexpr int32_t kHoldFrames = 48000; ///< About a second of audio after the last read.

    void ask() const noexcept { m_frames.store(kHoldFrames, std::memory_order_relaxed); }

    /// Audio thread, once per block. True when this block is to be recorded.
    bool take(uint32_t frames) noexcept {
        const int32_t left = m_frames.load(std::memory_order_relaxed);
        m_resumed = left > 0 && !m_recording;
        m_recording = left > 0;
        if (m_recording) m_frames.fetch_sub(static_cast<int32_t>(frames), std::memory_order_relaxed);
        return m_recording;
    }

    /// The block just taken is the first after a pause: a half-filled window from before it must not be shown.
    bool resumed() const noexcept { return m_resumed; }

private:
    mutable std::atomic<int32_t> m_frames{kHoldFrames}; ///< Starts on, so a window opened with the plugin has data.
    bool m_recording = true;
    bool m_resumed = false;
};

} // namespace Plugins
} // namespace Audio
} // namespace Aestra

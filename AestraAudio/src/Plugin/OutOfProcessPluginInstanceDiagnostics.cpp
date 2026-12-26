// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// What a sandboxed plugin reports about itself to the log: kept apart from the hand-off (OutOfProcessPluginInstance.cpp, at its size cap).

#include "AestraLog.h"
#include "Plugin/OfflineRenderMode.h"
#include "Plugin/OutOfProcessPluginInstance.h"

#include <chrono>
#include <string>

namespace Aestra {
namespace Audio {

std::string OutOfProcessPluginInstance::editorUnavailableReason() const {
    if (m_crashed.load(std::memory_order_acquire)) return "the plugin was marked crashed";
    if (!m_loaded.load(std::memory_order_acquire)) return "the plugin is not loaded";
    if (!helperRunning()) return "the helper process is not running";
    // The same conditions as hasEditor(), so a healthy plugin with no editor says why.
#if !defined(__linux__) && !defined(_WIN32)
    return "plugin editors are not hosted on this platform yet";
#else
    if (m_info.format != PluginFormat::VST3 && m_info.format != PluginFormat::CLAP) return "only VST3 and CLAP plugins have editors";
    return "the helper is running and the plugin is loaded";
#endif
}

void OutOfProcessPluginInstance::markCrashed() {
    // Said once, on the way in: a plugin that is marked crashed is bypassed and loses its editor for good, and nothing
    // else in the log says it happened (the editor then falls back to the generic one with no reason given).
    if (!m_crashed.exchange(true, std::memory_order_acq_rel)) {
        // resetWatchdog() clears the bypass always, and the crash only while the helper runs with its framing intact.
        Log::warning("[PluginHost] " + m_info.name + " (" + m_info.id + ") marked crashed: " +
                     (helperRunning() ? std::string("helper still running, a block or command failed; it is bypassed until a reset "
                                                    "(which recovers it only while the helper still answers in step) or a reload")
                                      : std::string("helper is no longer running; it is bypassed and its editor is unavailable "
                                                    "until it is reloaded")));
    }
    m_crashed.store(true, std::memory_order_release);
    m_active.store(false, std::memory_order_release);
    m_watchdogBypassed.store(true, std::memory_order_release);
    m_watchdogViolationCount.fetch_add(1, std::memory_order_acq_rel);
}

void OutOfProcessPluginInstance::noticeDeadHelper() {
    // With audio running, the next block fails and says so. With the song stopped nothing was sent, so a plugin that died
    // looked fine until the user pressed play.
    const auto now = std::chrono::steady_clock::now();
    if (now - m_lastAliveCheck < std::chrono::milliseconds(250)) return;
    m_lastAliveCheck = now;
    // A command in flight finds out by itself; do not wait behind it.
    std::unique_lock<std::mutex> lock(m_ipcMutex, std::try_to_lock);
    if (lock.owns_lock() && m_loaded.load(std::memory_order_acquire) && !helperRunning()) markCrashed();
}

void OutOfProcessPluginInstance::reportLostBlocks() {
    // A late block plays dry and an unsent one is skipped: to the ear that is crackle on a quiet DSP meter. Nothing else says
    // which plugin it is or when it started, so say it here, off the audio thread, and only while it is happening.
    const auto now = std::chrono::steady_clock::now();
    if (now - m_lastLostReport < std::chrono::seconds(1)) {
        return;
    }
    m_lastLostReport = now;
    const uint64_t dry = m_dryBlocks.load(std::memory_order_relaxed);
    const uint64_t unsent = m_unsentBlocks.load(std::memory_order_relaxed);
    if (dry != m_reportedDry || unsent != m_reportedUnsent) {
        Log::warning("[PluginHost] " + m_info.name + ": " + std::to_string(dry - m_reportedDry) + " late (dry) and " +
                     std::to_string(unsent - m_reportedUnsent) + " unsent blocks in the last second (chunk " +
                     std::to_string(m_chunkFrames.load(std::memory_order_relaxed)) + " frames, " +
                     (OfflineRenderMode::active() ? "rendering" : "live") + ")");
        m_reportedDry = dry;
        m_reportedUnsent = unsent;
    }
}

} // namespace Audio
} // namespace Aestra

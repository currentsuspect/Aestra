// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// What a sandboxed plugin reports about itself to the log: kept apart from the hand-off (OutOfProcessPluginInstance.cpp, at its size cap).

#include "AestraLog.h"
#include "Plugin/OutOfProcessPluginInstance.h"

#include <string>

namespace Aestra {
namespace Audio {

std::string OutOfProcessPluginInstance::editorUnavailableReason() const {
    if (m_crashed.load(std::memory_order_acquire)) return "the plugin was marked crashed";
    if (!m_loaded.load(std::memory_order_acquire)) return "the plugin is not loaded";
    if (!helperRunning()) return "the helper process is not running";
    return "the helper is running and the plugin is loaded";
}

void OutOfProcessPluginInstance::markCrashed() {
    // Said once, on the way in: a plugin that is marked crashed is bypassed and loses its editor for good, and nothing
    // else in the log says it happened (the editor then falls back to the generic one with no reason given).
    if (!m_crashed.exchange(true, std::memory_order_acq_rel)) {
        Log::warning("[PluginHost] " + m_info.name + " (" + m_info.id + ") marked crashed: helper " +
                     (helperRunning() ? "still running, a block or command failed"
                                                          : "is no longer running") +
                     "; it is bypassed and its editor is unavailable until it is reloaded");
    }
    m_crashed.store(true, std::memory_order_release);
    m_active.store(false, std::memory_order_release);
    m_watchdogBypassed.store(true, std::memory_order_release);
    m_watchdogViolationCount.fetch_add(1, std::memory_order_acq_rel);
}

} // namespace Audio
} // namespace Aestra

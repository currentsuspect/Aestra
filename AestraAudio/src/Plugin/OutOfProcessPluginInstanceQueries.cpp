// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Questions the app asks a sandboxed plugin's helper (its edits, its latency): kept apart from the hand-off
// (OutOfProcessPluginInstance.cpp, at its size cap).

#include "Plugin/OutOfProcessPluginInstance.h"

#include "Plugin/OfflineRenderMode.h"
#include "AestraLog.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <exception>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

namespace Aestra {
namespace Audio {

std::vector<OutOfProcessPluginInstance::ParameterEdit> OutOfProcessPluginInstance::takeEditedParameters() {
    std::vector<ParameterEdit> edits;
    if (!m_editorOpen.load(std::memory_order_acquire)) return edits; // edits only come from the window
    std::string response;
    if (!sendCommand("EDITS", &response) || response.rfind("OK EDITS", 0) != 0) return edits;
    std::istringstream in(response.substr(8));
    std::string token;
    while (in >> token) {
        const size_t colon = token.find(':');
        if (colon == std::string::npos) continue;
        ParameterEdit e;
        e.id = static_cast<uint32_t>(std::strtoul(token.c_str(), nullptr, 10));
        e.value = std::strtof(token.c_str() + colon + 1, nullptr);
        edits.push_back(e);
    }
    return edits;
}

void OutOfProcessPluginInstance::readInitReply(const std::string& response) {
    m_pansNotesTogether.store(response == "OK INIT NOTES-PAN-TOGETHER", std::memory_order_release);
    refreshPluginLatency();
    learnOwnBypass();
}

void OutOfProcessPluginInstance::learnOwnBypass() {
    std::string response;
    unsigned long id = 0;
    float value = 0.0f;
    if (!sendCommand("BYPASS", &response) || std::sscanf(response.c_str(), "OK BYPASS %lu %f", &id, &value) != 2) {
        m_bypassParam.store(-1, std::memory_order_release);
        return;
    }
    {
        std::lock_guard<std::mutex> lock(m_paramCacheMutex);
        m_paramCache[static_cast<uint32_t>(id)] = value;
    }
    m_bypassParam.store(static_cast<int64_t>(id), std::memory_order_release);
}

std::optional<bool> OutOfProcessPluginInstance::ownBypass() const {
    const int64_t id = m_bypassParam.load(std::memory_order_acquire);
    if (id < 0 || m_crashed.load(std::memory_order_acquire)) return std::nullopt;
    std::lock_guard<std::mutex> lock(m_paramCacheMutex);
    const auto it = m_paramCache.find(static_cast<uint32_t>(id));
    return it != m_paramCache.end() && it->second > 0.5f;
}

void OutOfProcessPluginInstance::setOwnBypass(bool bypassed) {
    const int64_t id = m_bypassParam.load(std::memory_order_acquire);
    if (id < 0) return;
    setParameter(static_cast<uint32_t>(id), bypassed ? 1.0f : 0.0f);
    m_bypassAsked = std::chrono::steady_clock::now(); // it takes the value in its own time: the old one is no answer
    std::lock_guard<std::mutex> lock(m_paramCacheMutex);
    m_paramCache[static_cast<uint32_t>(id)] = bypassed ? 1.0f : 0.0f;
}

void OutOfProcessPluginInstance::askOwnBypass() {
    const int64_t id = m_bypassParam.load(std::memory_order_acquire);
    const auto now = std::chrono::steady_clock::now();
    if (id < 0 || now - m_bypassAsked < std::chrono::milliseconds(250)) return;
    m_bypassAsked = now;
    (void)getParameterApproximate(static_cast<uint32_t>(id)); // leaves the answer in m_paramCache
}

bool OutOfProcessPluginInstance::sendBesideAudio(const std::string& command, std::string* response,
                                                 std::chrono::milliseconds timeout) {
    std::lock_guard<std::recursive_mutex> mainThread(m_mainThreadMutex);
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    auto nap = std::chrono::microseconds(50); // most answers are there at once
    std::string answer;
    bool posted = false;
    do {
        {
            if (busyRestoring()) return false; // the restore holds the pipe for as long as it takes
            // A block may be holding the pipe for as long as the plugin takes over it: that wait counts too.
            std::unique_lock<std::mutex> pipe(m_ipcMutex, std::try_to_lock);
            while (!pipe.owns_lock()) {
                if (std::chrono::steady_clock::now() >= deadline) return false;
                std::this_thread::sleep_for(std::chrono::microseconds(100));
                (void)pipe.try_lock();
            }
            const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
            const auto patience = std::clamp(left, std::chrono::milliseconds(1), std::chrono::milliseconds(500));
            if (busyRestoring() || !sendCommandLocked(posted ? "RESULT" : "LATER " + command, &answer, patience)) return false;
        }
        if (!posted) {
            posted = answer == "OK LATER"; // BUSY: an earlier question that was given up on is still being answered
            if (!posted && answer != "BUSY") return false;
            if (posted) continue;
        } else if (answer != "WAIT") {
            if (response) *response = std::move(answer);
            return true;
        }
        std::this_thread::sleep_for(nap);
        nap = std::min(nap * 2, std::chrono::microseconds(3000));
    } while (std::chrono::steady_clock::now() < deadline);
    return false;
}

void OutOfProcessPluginInstance::drainParamQueueToChild() {
    // Worker-thread only. Each change is a single SETPARAM round-trip on the IPC
    // channel this thread owns. Bounded per pass (kMaxParamDrainPerPass) so a big
    // burst against a slow child cannot starve PROCESS; the remainder drains on
    // the next worker iteration, in order.
    ParamChange change;
    for (size_t drained = 0; drained < kMaxParamDrainPerPass; ++drained) {
        bool fromAuto = false;
        if (m_heldEdit) { // the worker stopped before the plugin had taken it
            std::tie(change, fromAuto) = *std::exchange(m_heldEdit, std::nullopt);
        } else if (m_autoQueue.pop(change))
            fromAuto = true;
        else if (!m_paramQueue.pop(change))
            break;
        std::ostringstream command;
        command << "SETPARAM " << change.id << " " << change.value;
        std::string response;
        const bool responded = sendFromWorker(command.str(), response);
        if (responded && response == "BUSY") { // stopping: the next worker sends it first, and a save goes on waiting for it
            m_heldEdit.emplace(change, fromAuto);
            return;
        }
        if (!responded || response.find("OK") != 0) {
            // A dead/unresponsive child fails the whole instance safely; a plugin
            // that rejects one parameter (ERR) is logged but does not crash us.
            if (!helperRunning()) {
                markCrashed();
                return;
            }
            Log::warning("[PluginHost] SETPARAM rejected for " + m_info.name + " (id=" +
                         std::to_string(change.id) + ")");
            if (!responded)
                m_unconfirmedDeliveries.fetch_add(1, std::memory_order_relaxed);
        } else {
            std::lock_guard<std::mutex> lock(m_paramCacheMutex);
            m_paramCache[change.id] = change.value;
        }
        if (fromAuto)
            m_autoDrained.fetch_add(1, std::memory_order_relaxed);
        else
            m_manualDrained.fetch_add(1, std::memory_order_relaxed);
    }
}

bool OutOfProcessPluginInstance::sendFromWorker(const std::string& command, std::string& response) {
    if (busyRestoring()) return false; // the helper is reading samples
    bool sent = false;
    do { // BUSY: the plugin is restarting, so ask again, with the lock free in between
        std::lock_guard<std::mutex> lock(m_ipcMutex);
        sent = sendCommandLocked(command, &response);
    } while (sent && response == "BUSY" && !m_workerStop.load(std::memory_order_acquire));
    return sent;
}

void OutOfProcessPluginInstance::takeLatencyAnswer(const std::string& response) {
    uint32_t latency = 0;
    if (response.rfind("OK LATENCY ", 0) == 0) {
        try {
            // A hostile or broken helper must not be able to claim an absurd delay: more than ten seconds at 192 kHz
            // is not a latency, it is garbage, and PDC would delay every other track by it.
            const unsigned long parsed = std::stoul(response.substr(11));
            latency = static_cast<uint32_t>(std::min<unsigned long>(parsed, 1920000UL));
        } catch (const std::exception&) {
            latency = 0;
        }
    }
    m_pluginLatency.store(latency, std::memory_order_release);
    if (response.size() > 2 && response.compare(response.size() - 2, 2, " P") == 0)
        m_paramListStale.store(true, std::memory_order_release); // read again when next asked for
}

void OutOfProcessPluginInstance::refreshPluginLatency() {
    std::string response;
    if (!sendCommand("LATENCY", &response)) response.clear();
    takeLatencyAnswer(response);
}

void OutOfProcessPluginInstance::pollPluginLatency() {
    // Live, the main thread may be busy with the plugin's window, and the next block will not wait: the answer comes with a
    // later one. An export has no deadline and must come out the same every time, so it waits.
    const bool live = !OfflineRenderMode::active();
    std::string response;
    if (!sendFromWorker(live ? "LATENCYSOON" : "LATENCY", response)) response.clear();
    if (response == "BUSY") return; // stopping: that is no answer, and the delay stays what it was
    m_latencyPending = live && response == "WAIT";
    if (!m_latencyPending) takeLatencyAnswer(response);
}

} // namespace Audio
} // namespace Aestra

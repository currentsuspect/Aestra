// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Restoring a sandboxed plugin's saved state, and switching it on and off around that.
//
// A sampler reads its samples while it restores, which can take many seconds. The app used to wait for it on the UI thread, give
// up after five seconds and mark the plugin crashed: the window hung, the song opened without the instrument, and a save could
// write the plugin's empty state over the song's. So LOADSTATE runs on a thread of its own. Most plugins answer at once, and
// loadState() waits that long and returns their answer; a slower one finishes in the background. Until it has, audio passes
// through, a save gets the state the song came with, and activate(), deactivate() and initialize() are remembered and carried out
// at the end. An offline render waits for it.

#include "AestraLog.h"
#include "Plugin/OutOfProcessPluginInstance.h"

#include <chrono>
#include <string>
#include <thread>
#include <utility>

namespace Aestra {
namespace Audio {

namespace {
using namespace std::chrono_literals;

constexpr auto kAnswersAtOnce = 150ms;  ///< how long the caller waits before the restore goes on in the background
constexpr auto kSwitchTimeout = 5s;     ///< ACTIVATE right after a big restore, on a busy computer

/// The instance this thread is restoring, if any: it alone may talk to the helper until the restore is over.
thread_local const OutOfProcessPluginInstance* t_restoring = nullptr;
} // namespace

bool OutOfProcessPluginInstance::busyRestoring() const {
    return m_restoring.load(std::memory_order_acquire) && t_restoring != this;
}

bool OutOfProcessPluginInstance::loadState(const std::vector<uint8_t>& state) {
    if (state.empty()) {
        return true;
    }
    cancelRestore(); // a newer state replaces one still loading
    if (!helperRunning()) {
        return false;
    }
    std::unique_lock<std::mutex> lock(m_restoreMutex);
    m_songState = state;
    m_restoreFailed = false;
    m_wantActive.reset();
    m_wantPrepare.reset();
    m_restoring.store(true, std::memory_order_release);
    m_restoreThread = std::thread([this, state] { restoreLoop(state); });

    if (!m_restoreDone.wait_for(lock, kAnswersAtOnce, [this] { return !m_restoring.load(std::memory_order_acquire); })) {
        m_restoreInBackground.store(true); // from here on the outcome is the thread's to report
        Log::info("[PluginHost] " + m_info.name + " is still loading its sound; carrying on without waiting for it");
        return true;
    }
    lock.unlock();
    m_restoreThread.join();
    return !m_restoreFailed;
}

void OutOfProcessPluginInstance::restoreLoop(const std::vector<uint8_t>& state) {
    t_restoring = this;
    const auto started = std::chrono::steady_clock::now();
    const bool restored = sendRestoreCommand(state);
    if (restored) learnOwnBypass(); // the song may have left it bypassed

    std::unique_lock<std::mutex> lock(m_restoreMutex);
    const bool cancelled = m_restoreCancel.load(std::memory_order_acquire);
    if (restored) {
        // What the app asked for meanwhile, newest last. Asked again while this thread was busy with it: go round once more.
        while (!cancelled && (m_wantPrepare || m_wantActive)) {
            const auto prepare = std::exchange(m_wantPrepare, std::nullopt);
            const auto active = std::exchange(m_wantActive, std::nullopt);
            lock.unlock();
            if (prepare) {
                while (m_processCalls.load() > 0) std::this_thread::sleep_for(100us); // a block begun before the restore did
                initialize(prepare->sampleRate, prepare->maxBlockSize);
            }
            if (active) *active ? activate() : deactivate();
            lock.lock();
        }
        m_songState.clear(); // the plugin holds it now, and may change it
    } else {
        m_restoreFailed = true;
        // In the background nobody is waiting for the answer: say so, and keep the song's state for the next save. Refused at once,
        // the caller hears it from loadState() and decides (EffectChain keeps the state itself, #1014).
        if (m_restoreInBackground.load() && !cancelled) {
            Log::warning("[PluginHost] " + m_info.name + " did not restore its sound; the song keeps the saved one");
            markCrashed();
        } else {
            m_songState.clear();
        }
    }
    if (restored && m_restoreInBackground.load() && !cancelled) {
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
        Log::info("[PluginHost] " + m_info.name + " finished loading its sound after " + std::to_string(ms) + " ms");
    }
    m_restoreInBackground.store(false); // first: a render that sees "not restoring" must not find this still set
    m_restoring.store(false, std::memory_order_release);
    t_restoring = nullptr;
    m_restoreDone.notify_all();
}

void OutOfProcessPluginInstance::cancelRestore() {
    if (!m_restoreThread.joinable()) {
        return;
    }
    m_restoreCancel.store(true, std::memory_order_release);
    m_restoreThread.join();
    m_restoreCancel.store(false, std::memory_order_release);
}

void OutOfProcessPluginInstance::waitForRestore() const {
    std::unique_lock<std::mutex> lock(m_restoreMutex);
    m_restoreDone.wait(lock, [this] { return !m_restoring.load(std::memory_order_acquire); });
}

bool OutOfProcessPluginInstance::songStateInstead(std::vector<uint8_t>& outState) const {
    std::lock_guard<std::mutex> lock(m_restoreMutex);
    if (m_songState.empty()) {
        return false;
    }
    outState = m_songState;
    return true;
}

bool OutOfProcessPluginInstance::prepareAfterRestore(double sampleRate, uint32_t maxBlockSize) {
    std::lock_guard<std::mutex> lock(m_restoreMutex);
    if (!busyRestoring()) {
        return false;
    }
    m_wantPrepare = WantedPrepare{sampleRate, maxBlockSize};
    return true;
}

bool OutOfProcessPluginInstance::switchAfterRestore(bool on) {
    std::lock_guard<std::mutex> lock(m_restoreMutex);
    if (!busyRestoring()) {
        return false;
    }
    m_wantActive = on;
    return true;
}

void OutOfProcessPluginInstance::activate() {
    if (switchAfterRestore(true)) {
        return;
    }
    std::string response;
    if (sendCommand("ACTIVATE", &response, kSwitchTimeout) && response.find("OK") == 0) {
        m_active.store(true, std::memory_order_release);
        refreshPluginLatency();
    } else {
        markCrashed();
    }
}

void OutOfProcessPluginInstance::deactivate() {
    if (switchAfterRestore(false)) {
        return;
    }
    // The flag goes down under the IPC mutex, before DEACTIVATE is sent, so the worker's "active, then send" transaction
    // (workerLoop) cannot interleave with it.
    std::lock_guard<std::mutex> lock(m_ipcMutex);
    m_active.store(false, std::memory_order_release);
    sendCommandLocked("DEACTIVATE", nullptr);
}

} // namespace Audio
} // namespace Aestra

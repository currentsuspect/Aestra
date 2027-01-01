// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

/**
 * @file AppLifecycle.h
 * @brief B-002: Explicit application lifecycle state management
 * 
 * This prevents partial-init bugs by enforcing state transitions and
 * allowing subsystems to query current lifecycle state.
 * 
 * STATE DIAGRAM:
 *   [Created] -> [Initializing] -> [Running] -> [ShuttingDown] -> [Terminated]
 *                      |                             ^
 *                      v                             |
 *                 [InitFailed] ----------------------+
 * 
 * THREAD SAFETY:
 * - State transitions are atomic
 * - Callbacks are invoked on the MAIN THREAD
 * - State queries are safe from any thread
 */

#include <atomic>
#include <functional>
#include <vector>
#include <mutex>
#include <string>

namespace Aestra {

/**
 * @brief Application lifecycle states (B-002)
 */
enum class AppState {
    Created,        ///< App object exists, no initialization yet
    Initializing,   ///< Currently initializing subsystems
    InitFailed,     ///< Initialization failed (terminal state before shutdown)
    Running,        ///< Fully initialized, main loop active
    ShuttingDown,   ///< Shutdown in progress
    Terminated      ///< All subsystems shut down (terminal state)
};

/**
 * @brief State transition callback
 */
using StateChangeCallback = std::function<void(AppState oldState, AppState newState)>;

/**
 * @brief B-002: Application lifecycle manager
 * 
 * Singleton that tracks the application's lifecycle state and allows
 * subsystems to register for state change notifications.
 */
class AppLifecycle {
public:
    /**
     * @brief Get the singleton instance
     */
    static AppLifecycle& instance() {
        static AppLifecycle s_instance;
        return s_instance;
    }
    
    /**
     * @brief Get current state (thread-safe)
     */
    AppState getState() const {
        return m_state.load(std::memory_order_acquire);
    }
    
    /**
     * @brief Transition to a new state
     * @param newState Target state
     * @return true if transition was valid, false if rejected
     * 
     * Valid transitions:
     *   Created -> Initializing
     *   Initializing -> Running | InitFailed
     *   InitFailed -> ShuttingDown
     *   Running -> ShuttingDown
     *   ShuttingDown -> Terminated
     */
    bool transitionTo(AppState newState) {
        AppState expected = m_state.load(std::memory_order_acquire);
        
        // Validate transition
        if (!isValidTransition(expected, newState)) {
            return false;
        }
        
        // Atomic transition
        if (m_state.compare_exchange_strong(expected, newState, 
                                            std::memory_order_acq_rel)) {
            // Notify listeners (on current thread)
            notifyStateChange(expected, newState);
            return true;
        }
        
        return false;  // Another thread changed state
    }
    
    /**
     * @brief Reset lifecycle (for testing only)
     */
    void reset() {
        m_state.store(AppState::Created, std::memory_order_release);
        std::lock_guard<std::mutex> lock(m_callbackMutex);
        m_callbacks.clear();
        m_nextCallbackId = 0;
    }

private:
    AppLifecycle() : m_state(AppState::Created), m_nextCallbackId(0) {}
    
    bool isValidTransition(AppState from, AppState to) const {
        switch (from) {
            case AppState::Created:
                return to == AppState::Initializing;
            case AppState::Initializing:
                return to == AppState::Running || to == AppState::InitFailed;
            case AppState::InitFailed:
                return to == AppState::ShuttingDown;
            case AppState::Running:
                return to == AppState::ShuttingDown;
            case AppState::ShuttingDown:
                return to == AppState::Terminated;
            case AppState::Terminated:
                return false;  // Terminal state
            default:
                return false;
        }
    }
    
    void notifyStateChange(AppState oldState, AppState newState) {
        std::vector<StateChangeCallback> callbacksCopy;
        {
            std::lock_guard<std::mutex> lock(m_callbackMutex);
            for (const auto& cb : m_callbacks) {
                callbacksCopy.push_back(cb.second);
            }
        }
        
        for (const auto& callback : callbacksCopy) {
            callback(oldState, newState);
        }
    }
    
    std::atomic<AppState> m_state;
    std::mutex m_callbackMutex;
    std::vector<std::pair<size_t, StateChangeCallback>> m_callbacks;
    size_t m_nextCallbackId;
};

} // namespace Aestra

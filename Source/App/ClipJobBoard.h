// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// ClipJobBoard — FD-106: what long clip jobs (Denoise, Bounce in Place) are doing, for the control that was pressed.
//
// A job's worker thread says how far it is; the button, the context-menu row and the clip on the timeline each ask
// "what is clip X doing?" every frame and draw that. Thread-safe; progress is either set outright (a real number, like
// a render's) or ESTIMATED from the time since the phase began (Denoise's processing has no progress output), capped
// below 100% until the job is really done so a slow estimate never claims to be finished.

#include <algorithm>
#include <chrono>
#include <map>
#include <mutex>
#include <string>

namespace Aestra {

struct ClipJobStatus {
    bool active = false;
    float fraction = 0.0f; ///< 0..1
    std::string label;     ///< "Downloading 40%", "Denoising...", "Bouncing..."
};

class ClipJobBoard {
public:
    /// Claim @p key (a clip id string) for a job. False if it already has one: one job per clip at a time.
    bool tryBegin(const std::string& key) {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_jobs.count(key))
            return false;
        Entry e;
        e.start = std::chrono::steady_clock::now();
        m_jobs[key] = e;
        return true;
    }

    /// A phase with a real fraction, set by the job.
    void setFraction(const std::string& key, float fraction, std::string label) {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (auto it = m_jobs.find(key); it != m_jobs.end()) {
            it->second.estimateSeconds = 0.0;
            it->second.fraction = fraction;
            it->second.label = std::move(label);
        }
    }

    /// A phase with no progress output: the fraction is elapsed / @p estimateSeconds, never above @p cap.
    void setEstimated(const std::string& key, double estimateSeconds, std::string label, float cap = 0.95f) {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (auto it = m_jobs.find(key); it != m_jobs.end()) {
            it->second.estimateSeconds = std::max(0.05, estimateSeconds);
            it->second.cap = cap;
            it->second.phaseStart = std::chrono::steady_clock::now();
            it->second.fraction = 0.0f;
            it->second.label = std::move(label);
        }
    }

    void end(const std::string& key) {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_jobs.erase(key);
    }

    ClipJobStatus get(const std::string& key) const {
        std::lock_guard<std::mutex> lock(m_mutex);
        ClipJobStatus s;
        const auto it = m_jobs.find(key);
        if (it == m_jobs.end())
            return s;
        const Entry& e = it->second;
        s.active = true;
        s.label = e.label;
        if (e.estimateSeconds > 0.0) {
            const double elapsed =
                std::chrono::duration<double>(std::chrono::steady_clock::now() - e.phaseStart).count();
            s.fraction = static_cast<float>(std::min<double>(e.cap, elapsed / e.estimateSeconds));
        } else {
            s.fraction = e.fraction;
        }
        return s;
    }

    bool any() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return !m_jobs.empty();
    }

private:
    struct Entry {
        std::chrono::steady_clock::time_point start;
        std::chrono::steady_clock::time_point phaseStart;
        double estimateSeconds = 0.0;
        float cap = 0.95f;
        float fraction = 0.0f;
        std::string label;
    };
    mutable std::mutex m_mutex;
    std::map<std::string, Entry> m_jobs;
};

} // namespace Aestra

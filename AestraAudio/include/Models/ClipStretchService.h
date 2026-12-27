// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "ClipSource.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace Aestra {
namespace Audio {

class PatternManager;
class PlaylistModel;
class SourceManager;

/// @p source played @p stretch times as fast at the same pitch (2 = half as long). Never call it on the audio thread.
/// Null when there is too little audio to stretch.
std::shared_ptr<AudioBufferData> stretchedInTime(const AudioBufferData& source, double stretch, const std::atomic<bool>* stop = nullptr);

/**
 * @brief Keeps a time-stretched copy of each recording a "Follow tempo" clip plays.
 *
 * update() runs where the audio graph is built. It hands finished copies to their ClipSource, drops the ones no clip
 * needs any more and asks for the missing ones; one worker thread makes them. Each call replaces the list of what is
 * still to be made, so dragging the tempo does not leave a copy queued for every value passed. Until a copy is ready the clip plays resampled: in time, but
 * with its pitch moved. The worker only ever touches buffers it was given, never the project.
 */
class ClipStretchService {
public:
    /// @p onReady is called from the worker after each copy; it may only touch atomics.
    explicit ClipStretchService(std::function<void()> onReady) : m_onReady(std::move(onReady)) {}
    ~ClipStretchService();
    ClipStretchService(const ClipStretchService&) = delete;
    ClipStretchService& operator=(const ClipStretchService&) = delete;

    void update(const PlaylistModel& playlist, const PatternManager& patterns, SourceManager& sources);
    /// Block until every copy asked for is made. update() still has to run once more to hand them over.
    void waitIdle();

private:
    struct Job {
        ClipSourceID source;
        uint64_t revision = 0;
        float stretch = 1.0f;
        bool reversedToo = false;
        std::shared_ptr<const AudioBufferData> from;
        ClipSource::StretchedCopy made;
        bool is(const Job& o) const { return source == o.source && stretch == o.stretch && from == o.from; }
    };
    void work();

    std::function<void()> m_onReady;
    std::mutex m_mutex;
    std::condition_variable m_wake, m_idle;
    std::vector<Job> m_wanted; ///< not started yet; replaced whole by each update()
    std::vector<Job> m_done;
    std::unique_ptr<Job> m_running;
    std::atomic<bool> m_quit{false}; // also read by the stretch under way, so closing the app does not wait for it
    std::thread m_worker;
};

} // namespace Audio
} // namespace Aestra

// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "RealtimeThreadGuard.h"
#include "../IO/AudioBuffer.h"
#include "RealtimeObjectPublisher.h"

#include <atomic>
#include <cstdint>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace Aestra {
namespace Audio {

enum class PreviewResult {
    Success, // Playback started immediately (cache hit)
    Pending, // Decode in progress, playback will start when ready
    Failed   // Decode error or invalid file
};

/**
 * @brief Handles file auditioning and previewing.
 *
 * Manages asynchronous decoding, sample rate conversion, and playback
 * of audio files for browser preview and scrubbing.
 */
class PreviewEngine {
public:
    PreviewEngine();
    ~PreviewEngine();

    // Non-copyable
    PreviewEngine(const PreviewEngine&) = delete;
    PreviewEngine& operator=(const PreviewEngine&) = delete;

    PreviewResult play(const std::string& path, float gainDb = -6.0f, double maxSeconds = 30.0,
                       float playbackRate = 1.0f);
    /// play(), but @p stretch times as fast at the same pitch, and while the song plays it comes in on the next bar.
    /// With the song stopped it starts at once.
    PreviewResult playInTime(const std::string& path, float gainDb, double maxSeconds, double stretch);
    /// Play a whole file, decoded on the worker like play(), up to @p maxSeconds: play() stops at the browser
    /// preview's 60 seconds, and a version's bounce runs up to ten minutes. Pending while it decodes; Failed when
    /// @p path is empty or @p maxSeconds is not a positive length.
    PreviewResult playWhole(const std::string& path, float gainDb, double maxSeconds);
    /// Play audio already in memory (the clip editor's pieces) from @p startSeconds, looping when @p loop.
    PreviewResult playBuffer(std::shared_ptr<AudioBuffer> buffer, const std::string& label, float gainDb,
                             double startSeconds, bool loop);
    void stop();
    void seek(double seconds); // New seek method
    void setOutputSampleRate(double sr);
    void process(float* interleavedOutput, uint32_t numFrames);

    /**
     * @brief RT-safe preview mix into the engine's interleaved output buffer.
     *
     * Called from the audio callback. Mixes decoded preview samples directly
     * into the provided output buffer with no allocation or locking.
     *
     * @param interleavedOutput Destination buffer (interleaved, already sized).
     * @param numFrames         Number of frames to render.
     * @param outputChannels    Channel count of the destination buffer.
     */
    void processRealtime(float* interleavedOutput, uint32_t numFrames, uint32_t outputChannels);
    bool isPlaying() const;
    /// Called from the audio callback (preview ducking), so it must not touch a shared_ptr (#939).
    bool isAudiblyPlaying() const noexcept AESTRA_RT_NONBLOCKING;
    float getLastOutputPeak() const { return m_lastOutputPeak.load(std::memory_order_relaxed); }
    bool isBufferReady() const; // True when buffer is decoded and ready for playback
    /// Tests only: runs on the decode worker after a decode has passed its last check and just before it publishes,
    /// so a test can stop the preview at exactly that point.
    void setBeforePublishHookForTesting(std::function<void()> hook);
    /// Runs once the decode has tried to make its sound playable: @p published is true when it did, false when a stop
    /// had already cancelled it.
    void setAfterPublishAttemptHookForTesting(std::function<void(bool published)> hook);
    /// Tests only: whether the current voice still holds a decoded buffer.
    bool activeVoiceHoldsBufferForTesting() const;
    void setOnComplete(std::function<void(const std::string& path)> callback);
    void setGlobalPreviewVolume(float gainDb);
    float getGlobalPreviewVolume() const;
    double getPlaybackPosition() const; // New method
    /// Where in its buffer the voice is, in seconds: wraps with a loop (the clip editor's playhead).
    double getBufferPosition() const;
    double getDuration() const;
    void handleDeferredCompletion();
    float getCurrentPlaybackRate() const { return m_playbackRate.load(std::memory_order_relaxed); }

private:
    struct PreviewVoice {
        std::shared_ptr<AudioBuffer> buffer;
        std::string path;
        double phaseFrames{0.0};
        double sampleRate{48000.0};
        uint32_t channels{2};
        float gain{0.5f};
        double durationSeconds{0.0};
        double maxPlaySeconds{0.0};
        double elapsedSeconds{0.0};  ///< audio thread only; the UI reads publishedSeconds
        double fadeInPos{0.0};
        double fadeOutPos{0.0};       ///< audio thread only; a stop requests the fade, it does not set it
        /// What the UI may read: the callback's own position, published once per block (a plain double read
        /// across threads is a data race, and no lock may be taken in the callback).
        std::atomic<double> publishedSeconds{0.0};
        std::atomic<double> publishedPhaseFrames{0.0};
        double stretch{1.0};     ///< set before the decode; the worker stretches what it decoded
        bool waitForBar{false};  ///< silent until the song's next bar (audio thread, once published)
        bool loop{false}; ///< wraps at the end instead of stopping (set before publish, read on the audio thread)
        std::atomic<bool> stopRequested{false};
        /// Bumped by every stop() before it sets stopRequested: lets a seek being applied on the audio thread
        /// tell "stop that predates this seek" (clear it, the seek wins) from "stop that landed while the seek
        /// was being consumed" (keep it, the stop wins). Ordered seek-vs-stop without a lock.
        std::atomic<uint64_t> stopGeneration{0};
        std::atomic<double> seekRequestSeconds{-1.0}; // -1.0 = no seek
        std::atomic<bool> fadeOutActive{false};
        std::atomic<bool> playing{false};
        /// Who settles a decoding voice first: the worker publishing its buffer, or a stop cancelling it. One
        /// compare-exchange each, so a stop that lands between the worker's last check and its publish still wins.
        /// LoadPublished is also the only "buffer ready" flag: the audio callback plays nothing until it is set.
        enum LoadState : uint8_t { LoadPending = 0, LoadPublished = 1, LoadCancelled = 2 };
        std::atomic<uint8_t> loadState{LoadPending};
    };

    /// Decodes at most @p decodeSeconds of @p path (the caller has already applied its limit).
    std::shared_ptr<AudioBuffer> loadBuffer(const std::string& path, uint32_t& sampleRate, uint32_t& channels,
                                            double decodeSeconds);
    void downmixToStereo(std::vector<float>& data, uint32_t inChannels);
    float dbToLinear(float db) const;

    // Async decode support
    void decodeAsync(const std::string& path, std::shared_ptr<PreviewVoice> voice, double decodeSeconds);
    /// play() and playWhole(): a voice that sounds once the worker has decoded @p decodeSeconds of @p path.
    PreviewResult startPendingVoice(const std::string& path, float gainDb, double maxPlaySeconds, double decodeSeconds,
                                    float playbackRate, double stretch = 1.0, bool onNextBar = false);
    PreviewResult startVoiceWithBuffer(std::shared_ptr<AudioBuffer> buffer, const std::string& path, float gainDb,
                                       double maxSeconds, double startSeconds = 0.0, bool loop = false);
    void publishActiveVoice(std::shared_ptr<PreviewVoice> voice);
    void collectRetiredVoices();

    RealtimeObjectPublisher<PreviewVoice> m_activeVoice;
    std::atomic<double> m_outputSampleRate;
    std::atomic<float> m_globalGainDb;
    std::atomic<float> m_playbackRate{1.0f};
    std::atomic<float> m_lastOutputPeak{0.0f};
    /// Set by processRealtime() from the voice it holds, so isAudiblyPlaying() can answer on the audio thread without
    /// a shared_ptr (#939). Cleared by stop() and when a new voice is published, as the old live check would have.
    std::atomic<bool> m_audibleLastBlock{false};
    std::function<void(const std::string&)> m_onComplete;
    std::function<void()> m_beforePublishHook; ///< tests only; read and written under m_workerMutex
    std::function<void(bool)> m_afterPublishAttemptHook; ///< tests only; read and written under m_workerMutex

    // Deferred completion (audio thread -> main thread)
    std::atomic<bool> m_completionPending{false};
    std::atomic<PreviewVoice*> m_completedVoice{nullptr};
    std::string m_completedPathStr;
    std::mutex m_completedPathMutex;

    // Decode Worker Thread
    // Persistent thread to handle decode requests without spawn overhead
    struct DecodeJob {
        std::string path;
        std::shared_ptr<PreviewVoice> voice;
        uint64_t generation;
        double decodeSeconds;
    };

    std::thread m_workerThread;
    std::mutex m_workerMutex;
    std::condition_variable m_workerCV;
    std::optional<DecodeJob> m_pendingJob;
    std::atomic<uint64_t> m_decodeGeneration{0};
    bool m_workerRunning{true};

    void workerLoop();
};

} // namespace Audio
} // namespace Aestra

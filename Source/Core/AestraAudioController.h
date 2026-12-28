// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "AestraAtomicSharedPtr.h"
#include "AestraAudio.h"
#include "AudioDeviceManager.h"
#include "AudioEngine.h"

#include <atomic>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>

// Forward declarations
class AestraContent;
namespace Aestra::Audio {
class MidiInputService;
class PreviewEngine;
class TrackManager;
}

class AestraAudioController {
public:
    AestraAudioController();
    ~AestraAudioController();

    bool initialize();
    void shutdown();

    // Device Management
    bool openDefaultStream(void* userData);
    /// Startup's open (polish pass): picks the devices and configures the engine here, then opens the stream off
    /// this thread on Linux, where opening a PipeWire/Pulse stream holds the caller for ~0.25 s, so the window
    /// answers from its first frame. Elsewhere (WASAPI is bound to the thread that set it up) it opens here.
    void beginDeferredOpen(void* userData);
    /// True exactly once, when the deferred open has finished; @p opened says whether it succeeded.
    bool pollDeferredOpen(bool& opened);
    /// The device is being opened on another thread, and the manager's getters would wait for it.
    bool isOpening() const { return m_deferredOpen.valid(); }
    bool startStream();
    void stopStream();
    void closeStream();
    /// UI thread, every frame: another device, or another rate chosen in Settings, reaches the timeline, the recorder and
    /// the browser's preview player too, not just the engine.
    void followLiveRate();

    // Status
    bool isInitialized() const { return m_initialized.load(std::memory_order_acquire); }
    uint32_t getSampleRate() const { return m_streamConfig.sampleRate; }
    uint32_t getBufferSize() const { return m_streamConfig.bufferSize; }

    // Buffer size change - updates both device and engine
    bool setBufferSize(uint32_t bufferSize);

    // Accessors
    Aestra::Audio::AudioEngine* getEngine() { return m_audioEngine.get(); }
    Aestra::Audio::AudioDeviceManager* getDeviceManager() { return m_audioManager.get(); }
    Aestra::Audio::MidiInputService* getMidiInput() { return m_midiInput.get(); }
    const Aestra::Audio::AudioStreamConfig& getStreamConfig() const { return m_streamConfig; }

    // Helpers
    static int audioCallback(float* outputBuffer, const float* inputBuffer,
                             uint32_t nFrames, double streamTime, void* userData);

    // Dependencies
    void setContent(std::shared_ptr<AestraContent> content);

private:
    void tellProjectTheRate();

    std::unique_ptr<Aestra::Audio::AudioDeviceManager> m_audioManager;
    std::unique_ptr<Aestra::Audio::AudioEngine> m_audioEngine;
    // Hardware MIDI input. Its RtMidi callback thread posts into the engine's
    // hardware SPSC queue, so it must be stopped before m_audioEngine is
    // destroyed (see shutdown()).
    std::unique_ptr<Aestra::Audio::MidiInputService> m_midiInput;

    Aestra::Audio::AudioStreamConfig m_streamConfig;
    std::atomic<uint32_t> m_liveRate{0}; ///< what the open stream runs at; a device that comes back is opened off the UI thread
    uint32_t m_projectRate{0};           ///< what the project was last told
    std::atomic<bool> m_initialized{false}; ///< set by the deferred open's worker, read by the UI thread
    /// openDefaultStream() in two halves: everything but the device open, then the open of what was prepared.
    bool prepareDefaultStream(void* userData);
    bool openPreparedStream();
    void* m_preparedUserData = nullptr;
    std::future<bool> m_deferredOpen;   ///< the open in flight (Linux startup)
    int m_deferredResult = -1;          ///< -1 nothing waiting, 0 failed, 1 opened (non-Linux startup)
    void waitForDeferredOpen() { if (m_deferredOpen.valid()) m_deferredOpen.wait(); }
    bool m_isAudioRunning{false};

    // estimateCycleHz() sleeps 50ms to calibrate the TSC frequency for telemetry
    // only; it runs on this worker so it never blocks the UI thread that starts
    // the stream. Joined in shutdown() before m_audioEngine is destroyed.
    std::thread m_cycleHzWorker;

    // Weak UI reference plus atomically published ownership for callback routing.
    std::weak_ptr<AestraContent> m_content;
    Aestra::AtomicSharedPtr<AestraContent> m_rtContent;
    std::atomic<Aestra::Audio::TrackManager*> m_rtTrackManager{nullptr};
    std::atomic<Aestra::Audio::PreviewEngine*> m_rtPreviewEngine{nullptr};
};

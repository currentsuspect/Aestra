// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "PluginHost.h"
#include "Plugin/SandboxBlockFifo.h"
#include "Plugin/HostTransport.h"
#include "Plugin/PluginHandOff.h"

#include "AestraThreading.h"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace Aestra {
namespace Audio {

class PluginHostProcess;
class SharedAudioBlock;
class WorkerWake;

class OutOfProcessPluginInstance : public IPluginInstance {
public:
    OutOfProcessPluginInstance(PluginInfo info, std::string hostExecutablePath);
    ~OutOfProcessPluginInstance() override;

    bool load();

    bool initialize(double sampleRate, uint32_t maxBlockSize) override;
    void shutdown() override;
    void activate() override;
    void deactivate() override;
    bool isActive() const override { return m_active.load(std::memory_order_acquire); }

    void process(const float* const* inputs, float** outputs, uint32_t numInputChannels, uint32_t numOutputChannels,
                 uint32_t numFrames, const MidiBuffer* midiInput = nullptr, MidiBuffer* midiOutput = nullptr) override;

    // Parameters (V82-H5). The list and the live values are asked of the helper (IPC), so these belong to the UI side,
    // never the render thread; the render thread hands automation over through applyAutomation().
    std::vector<PluginParameter> getParameters() const override;
    uint32_t getParameterCount() const override { return static_cast<uint32_t>(getParameters().size()); }
    float getParameter(uint32_t id) const override;
    float getParameterApproximate(uint32_t id) const override;
    void setParameter(uint32_t id, float value) override;
    std::string getParameterDisplay(uint32_t id) const override;
    bool supportsRealtimeAutomation() const noexcept override;
    void applyAutomation(uint32_t id, float normalizedValue) noexcept override;

    struct ParameterEdit {
        uint32_t id{0};
        float value{0.0f};
    };
    /// Knobs moved in the plugin's own window since the last call (newest value per parameter). UI thread.
    std::vector<ParameterEdit> takeEditedParameters();
    bool takeWindowEdits() override;

    std::vector<uint8_t> saveState() const override;
    bool saveStateWithResult(std::vector<uint8_t>& outState) const override;
    /// A plugin slow to restore (a sampler reading samples) finishes in the background (OutOfProcessPluginRestore.cpp): true then
    /// means "accepted so far", and a later refusal marks it crashed. saveState() keeps returning @p state until it has worked.
    bool loadState(const std::vector<uint8_t>& state) override;

    // The plugin's own window (V82-H3). The helper owns it (Linux, VST3): the app only asks for it to open or close and
    // never gets a window handle, so a plugin that hangs or crashes in its UI takes the helper with it, not the app.
    bool hasEditor() const override;
    bool openEditor(void* parentWindow) override;
    bool ownsEditorWindow() const override { return true; } // the helper makes the window (V82-H3 / H8)
    bool raiseEditor() override;
    std::uintptr_t openEditorEmbedded(std::uintptr_t parentWindow) override;
    bool canResizeEditor() const override { return m_editorResizable.load(std::memory_order_relaxed); }
    void closeEditor() override;
    bool isEditorOpen() const override { return m_editorOpen.load(std::memory_order_acquire); }
    std::pair<int, int> getEditorSize() const override;
    bool resizeEditor(int width, int height) override;

    const PluginInfo& getInfo() const override { return m_info; }
    // One chunk of transport delay (the sandbox hands audio over a chunk at a time, one chunk behind) plus the
    // plugin's own latency, which the helper reports (LATENCY) once the plugin is set up and active. PDC reads this.
    // The chunk is the callback size the engine actually runs at, learned from process(); it was reported as the
    // engine's block CAPACITY (4096+), which put every sandboxed track thousands of samples early against the rest.
    bool pansNotesTogether() const noexcept override { return m_pansNotesTogether.load(std::memory_order_acquire); }
    uint32_t getLatencySamples() const override {
        return m_chunkFrames.load(std::memory_order_acquire) + m_pluginLatency.load(std::memory_order_acquire);
    }
    uint32_t getTailSamples() const override { return 0; }

    WatchdogStats getWatchdogStats() const override;
    void resetWatchdog() override;
    bool isBypassedByWatchdog() const override;
    bool isCrashed() const override { return m_crashed.load(std::memory_order_acquire); }
    bool isOutOfProcess() const noexcept override { return true; }
    bool isStillLoading() const noexcept override { return m_restoreInBackground.load(); }

    // Number of parameter changes dropped because the queue was full. Non-zero
    // means setParameter outran the worker's drain — surfaced for diagnostics and
    // tests since setParameter itself is void (#238).
    uint64_t parameterDropCount() const { return m_paramDrops.load(std::memory_order_relaxed); }

    // Blocks the helper answered, and blocks played dry because its answer was not
    // back in time. The second is audible (the plugin drops out for a block), so
    // the compatibility run reports it per plugin (V82-H7).
    uint64_t helperBlockCount() const { return m_helperBlocks.load(std::memory_order_relaxed); }
    uint64_t dryBlockCount() const { return m_dryBlocks.load(std::memory_order_relaxed); }
    /// How many times the helper's reply pipe has been read (0 with no helper). A reply is a read or two
    /// whatever its length; ClapSandboxParamsTest holds the hex transport to that.
    uint64_t helperPipeReadCount() const;

    // Blocks whose input and MIDI never reached the helper because the previous
    // block was still with it. A note-on in such a block is lost (V82-H7).
    uint64_t unsentBlockCount() const { return m_unsentBlocks.load(std::memory_order_relaxed); }
    // True when the block's audio travels through shared memory rather than hex over the pipe (V82-H7 follow-up). Set up by
    // initialize(); false means the helper could not map the region and the slower path is in use.
    bool usesSharedAudio() const { return m_shm != nullptr; }

#ifdef AESTRA_ENABLE_TEST_HOOKS
    // Send a raw command to the helper and return its reply. Test-only: used by the
    // #244 CLAP-note e2e test to read the fake plugin's recorded events (TESTNOTES).
    std::string sendRawCommandForTest(const std::string& command) {
        std::string response;
        sendCommand(command, &response, std::chrono::seconds(2));
        return response;
    }
    /// Say a window is open without one: these tests run where there is no screen.
    void pretendEditorOpenedForTest() { editorOpened(); }
    std::string sendBesideAudioForTest(const std::string& command) {
        std::string response;
        sendBesideAudio(command, &response, std::chrono::seconds(5));
        return response;
    }

    /**
     * @brief Blocks the worker has finished, monotonically increasing.
     *
     * The hand-off holds one posted chunk, not a queue: a block that cannot join
     * a chunk still waiting for the helper is lost. That makes "has the worker caught up?" unobservable
     * from outside, and tests were left sleeping a fixed 20ms and hoping — a race
     * that failed on a loaded macOS runner (#622) and could not be fixed by
     * polling, because polling means calling process(), which destroys the very
     * block being waited for.
     *
     * This counter makes the completion an event a test can wait on. It is
     * incremented after the worker publishes a result, so observing it advance
     * means that result is readable on the next process() call.
     */
    uint64_t processedBlockCountForTest() const {
        return m_processedBlocks.load(std::memory_order_acquire);
    }

    // Stand in for the helper, so a test decides when each result comes back (#1229): set up the hand-off
    // without a process, take the chunk process() sent, hand a result back. Same protocol as workerLoop().
    double preparedSampleRateForTest() const { return m_sampleRate; }
    void prepareHandOffForTest(double sampleRate, uint32_t maxBlockSize) { resetHandOff(sampleRate, maxBlockSize); }
    bool takeChunkForTest(std::vector<float>& interleaved, uint32_t& frames) {
        PluginHandOff::Slot* const held = holdChunkForTest();
        if (held) finishChunkForTest(*held, interleaved, frames);
        return held != nullptr;
    }
    /// The first half of takeChunkForTest(): the worker is paused by the system while it copies the chunk out.
    PluginHandOff::Slot* holdChunkForTest() { return m_pending.claimPosted(); }
    void finishChunkForTest(PluginHandOff::Slot& held, std::vector<float>& interleaved, uint32_t& frames) {
        frames = held.frames;
        interleaved.assign(held.audio.begin(), held.audio.begin() + size_t(frames) * m_transportChannels);
        m_workerStart = held.start;
        m_workerSerial = held.serial;
        held.release();
    }
    bool postResultForTest(const std::vector<float>& interleaved, uint32_t frames) {
        return publishResult(interleaved, frames);
    }
#endif

private:
    bool sendCommand(const std::string& command, std::string* response = nullptr,
                     std::chrono::milliseconds timeout = std::chrono::milliseconds(500));
    /// A command the plugin can answer while it plays (its window, a knob's value): the caller waits, the audio does not. The
    /// helper's main thread answers it, and that thread may be painting or opening the plugin's window for a second or two.
    bool sendBesideAudio(const std::string& command, std::string* response,
                         std::chrono::milliseconds timeout = std::chrono::milliseconds(500));
    /// sendCommand() for a caller that already holds m_ipcMutex (std::mutex is not recursive). The worker needs it: "is the
    /// plugin active" and the PROCESS that follows must be one transaction, or deactivate() can slip in between.
    bool sendCommandLocked(const std::string& command, std::string* response = nullptr,
                           std::chrono::milliseconds timeout = std::chrono::milliseconds(500),
                           const std::function<bool()>& cancelled = {});
    // Restoring a saved state (OutOfProcessPluginRestore.cpp).
    bool busyRestoring() const; ///< a restore is running, and not on the calling thread
    void restoreLoop(const std::vector<uint8_t>& state);
    bool sendRestoreCommand(const std::vector<uint8_t>& state);
    void cancelRestore();
    void waitForRestore() const;
    bool songStateInstead(std::vector<uint8_t>& outState) const; ///< the state being restored, or that failed to
    bool prepareAfterRestore(double sampleRate, uint32_t maxBlockSize);
    bool switchAfterRestore(bool on);
    void startWorker();
    void stopWorker();
    void workerLoop();
    /// The caller holds m_ipcMutex.
    bool processBlockInHelper(const std::vector<float>& input, uint32_t channels, uint32_t frames,
                              const std::vector<uint8_t>& midiData, size_t midiBytes, const HostTransport& transport,
                              std::vector<float>& output, bool& busy); ///< @p busy: not now, send it again
    void markCrashed();
    void noticeDeadHelper(); ///< worker thread: a helper that died while nothing plays is noticed too
    std::string editorUnavailableReason() const; ///< for the log: why an editor could not be opened
    void setupSharedBlock();     ///< audio through shared memory when the helper can map it (V82-H7 follow-up)
    void resetHandOff(double sampleRate, uint32_t maxBlockSize); ///< the hand-off buffers and timeline, before INIT
    static void raiseWorkerPriority();
    void wakeWorker() noexcept; // posts m_wake (WorkerWake is defined in the main .cpp)
    void readInitReply(const std::string& response); ///< what the helper says about the plugin once it is set up
    void refreshPluginLatency(); ///< asks the helper for the plugin's own latency, and waits for it
    bool sendFromWorker(const std::string& command, std::string& response); ///< what the pipe thread answers itself
    void pollPluginLatency();    ///< audio worker: the same without waiting, unless this is an export
    void takeLatencyAnswer(const std::string& response);
    void passThrough(const float* const* inputs, float** outputs, uint32_t numInputChannels, uint32_t numOutputChannels,
                     uint32_t numFrames) const;

    PluginInfo m_info;
    std::string m_hostExecutablePath;
    bool helperRunning() const; ///< the helper process is alive (PluginHostProcess is private to the .cpp)
    std::unique_ptr<PluginHostProcess> m_process;
    std::unique_ptr<SharedAudioBlock> m_shm; ///< null: the block travels hex-encoded over the pipe
    std::unique_ptr<WorkerWake> m_wake;
    mutable std::mutex m_ipcMutex;
    /// One question for the helper's main thread at a time. Taken before m_ipcMutex; the audio worker never takes it.
    mutable std::recursive_mutex m_mainThreadMutex;
    bool m_latencyPending = false; ///< audio worker: it asked for the plugin's latency and has no answer yet
    unsigned m_owedReplies = 0; ///< replies the helper still owes to commands that timed out (under m_ipcMutex)

    struct WantedPrepare {
        double sampleRate;
        uint32_t maxBlockSize;
    };
    std::thread m_restoreThread;
    std::atomic<bool> m_restoring{false};
    std::atomic<bool> m_restoreInBackground{false}; ///< it took longer than loadState() waits: audio passes through
    std::atomic<bool> m_restoreCancel{false};
    std::atomic<uint32_t> m_processCalls{0}; ///< process() calls past that check: the hand-off buffers are in use
    mutable std::mutex m_restoreMutex;       ///< guards the four below
    mutable std::condition_variable m_restoreDone;
    std::vector<uint8_t> m_songState;
    std::optional<bool> m_wantActive;
    std::optional<WantedPrepare> m_wantPrepare;
    bool m_restoreFailed = false;
    std::atomic<bool> m_loaded{false};
    std::atomic<bool> m_active{false};
    std::atomic<bool> m_crashed{false};
    std::atomic<uint64_t> m_watchdogMaxExecutionTimeNs{0};
    std::atomic<uint64_t> m_watchdogAvgExecutionTimeNs{0};
    std::atomic<uint64_t> m_watchdogViolationCount{0};
    std::atomic<bool> m_watchdogBypassed{false};
    std::atomic<bool> m_editorOpen{false};
    /// Ask the helper what changed in the window, waiting no longer than @p patience for a block to let go of the pipe.
    bool readWindowEdits(std::chrono::milliseconds patience);
    void editorOpened(); ///< The window is up: only what changes from now on is the user's.
    std::atomic<bool> m_windowEdited{false}; ///< changed in a window that has closed since
    std::atomic<bool> m_editorResizable{false};
    std::atomic<int> m_editorWidth{0};
    std::atomic<int> m_editorHeight{0};
    std::atomic<bool> m_pansNotesTogether{false};
    std::atomic<uint32_t> m_pluginLatency{0}; ///< the plugin's own latency in samples, from the helper

    double m_sampleRate = 44100.0;
    uint32_t m_maxBlockSize = 0;
    uint32_t m_transportChannels = 2;

    std::thread m_workerThread;
    std::atomic<bool> m_workerStop{false};
    // Counts blocks the worker has published. Always maintained, not just under
    // test hooks: a counter that only exists in test builds would be measuring a
    // different binary from the one that ships.
    std::atomic<uint64_t> m_processedBlocks{0};
    std::atomic<bool> m_workerRunning{false};

    PluginHandOff m_pending; ///< audio thread to worker: at most one chunk posted, beside one the worker is copying out
    PluginHandOff m_ready;   ///< worker to audio thread
    std::vector<float> m_workerInput;
    std::vector<float> m_workerOutput;
    std::vector<uint8_t> m_workerMidiData;
    HostTransport m_workerTransport;
    uint64_t m_workerStart{0};
    uint64_t m_workerSerial{0};              ///< worker: the chunk it holds
    std::atomic<uint64_t> m_finishedSerial{0}; ///< the last chunk whose result was published (or lost)
    uint64_t m_sentSerial{0};                ///< audio thread: the last chunk sent
    bool publishResult(const std::vector<float>& interleaved, uint32_t frames); ///< worker: false when it is lost

    // Audio-thread side of the hand-over (process(), OutOfProcessPluginInstanceRt.cpp). The helper is fed chunks
    // of one constant size and the output plays exactly one chunk behind, however the engine cuts its callbacks
    // (a loop wrap splits one in two). Feeding the helper each callback as it came dropped the second half of a
    // split callback and the unused tail of every ready block. Reset (allocated) in initialize().
    InterleavedFifo m_inFifo;
    InterleavedFifo m_outFifo;
    ChunkMidiQueue m_midiQueue;
    uint64_t m_inFifoEnd{0};                ///< frames ever queued into m_inFifo: the MIDI queue's timeline
    uint64_t m_outStart{0};                 ///< timeline position of m_outFifo's first frame
    uint32_t m_sliceOffset = 0;              ///< audio thread: where the slice being processed starts in its render block
    std::atomic<bool> m_workerBusy{false};   ///< the worker holds a chunk: from taking it until its result is published or dropped
    uint32_t m_seenRenderEpoch = 0;          ///< OfflineRenderMode::epoch() this instance last flushed for
    void flushForRenderBoundary(bool startingRender); ///< empties the hand-off and silences the plugin when a render starts or ends
    bool sendWaitingFrames(uint32_t chunk); ///< audio thread: what has come in goes to the helper; false when it cannot
    std::atomic<uint32_t> m_chunkFrames{0}; ///< chunk size: the largest callback seen, 0 before the first
    std::atomic<uint64_t> m_midiDrops{0};

    // Host->child parameter changes. setParameter() only pushes onto this
    // lock-free queue (no IPC, no lock, no allocation, never blocks); the worker
    // thread (single consumer) drains it and forwards each change to the child as
    // an ordered SETPARAM command, keeping the realtime callback free of parameter
    // IPC (#238). The ring is SPSC: setParameter must be called from one producer
    // thread. Today that is the UI/message thread — automation gates plugin-
    // parameter curves to Internal-format plugins in AudioEngine, so the render
    // thread never reaches OOP setParameter. Because the push itself never blocks,
    // a future single RT producer (e.g. third-party automation, #467) would remain
    // realtime-safe; adding a *second* concurrent producer would require an MPSC
    // queue instead.
    struct ParamChange {
        uint32_t id{0};
        float value{0.0f};
    };
    // Sized to comfortably absorb a full-preset burst (hundreds of distinct
    // parameters applied in a tight loop) before the worker drains it.
    static constexpr size_t kParamQueueCapacity = 4096;
    // Cap per worker pass so a large burst against a slow child cannot monopolize
    // the worker and starve PROCESS (which would make the RT callback fall back to
    // audible passThrough). The remainder stays queued for the next pass.
    static constexpr size_t kMaxParamDrainPerPass = 64;
    LockFreeRingBuffer<ParamChange, kParamQueueCapacity> m_paramQueue;
    // Automation (V82-H5) has its own single producer, the render thread, so it gets its own ring; the worker drains
    // both. A curve hands over its value every block, so only a value that changed is queued (recent[] remembers the
    // last one sent per parameter; a miss in it just sends once more).
    LockFreeRingBuffer<ParamChange, 1024> m_autoQueue;
    std::optional<std::pair<ParamChange, bool>> m_heldEdit; ///< worker only: taken from a queue (true: automation), not delivered yet
    struct RecentAutomation {
        uint32_t id{0};
        float value{0.0f};
        bool valid{false};
    };
    std::array<RecentAutomation, 16> m_recentAutomation{};
    size_t m_recentAutomationNext = 0;
    mutable std::mutex m_paramListMutex;
    mutable std::vector<PluginParameter> m_paramList;
    mutable bool m_paramListValid = false;
    mutable std::atomic<bool> m_paramListStale{false};
    mutable std::mutex m_paramCacheMutex;
    mutable std::unordered_map<uint32_t, float> m_paramCache;
    std::atomic<uint64_t> m_paramDrops{0};
    // Currency counters for state capture, per queue: the worker drains automation first, so a
    // shared drained count could let capture proceed while a manual edit is still queued.
    // saveStateWithResult waits for both drained counts to reach the queued targets sampled at
    // capture start, and fails if any delivery in that window went unconfirmed (no response).
    std::atomic<uint64_t> m_manualQueued{0};
    std::atomic<uint64_t> m_manualDrained{0};
    std::atomic<uint64_t> m_autoQueued{0};
    std::atomic<uint64_t> m_autoDrained{0};
    std::atomic<uint64_t> m_unconfirmedDeliveries{0};
    std::atomic<uint64_t> m_helperBlocks{0};
    void reportLostBlocks(); ///< worker thread: once a second, log blocks lost since the last report (nothing when none)
    uint64_t m_reportedDry = 0, m_reportedUnsent = 0;
    std::chrono::steady_clock::time_point m_lastLostReport{};
    std::chrono::steady_clock::time_point m_lastAliveCheck{}; ///< worker thread only
    std::atomic<uint64_t> m_dryBlocks{0};
    std::atomic<uint64_t> m_unsentBlocks{0};

    void drainParamQueueToChild();

    // How often the worker re-reads the plugin's own latency from the helper, in blocks: about 0.7 s at 512 frames,
    // 48 kHz. One tiny command; the answer lands in m_pluginLatency, which EffectChain::refreshLatency() watches.
    static constexpr uint64_t kLatencyCheckEveryBlocks = 64;
};

} // namespace Audio
} // namespace Aestra

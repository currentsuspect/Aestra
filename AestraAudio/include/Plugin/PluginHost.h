// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Aestra {
namespace Audio {

// Forward declarations
class MidiBuffer;

/**
 * @brief Plugin format type
 */
enum class PluginFormat : uint8_t {
    VST3,    ///< Steinberg VST3 format
    CLAP,    ///< CLAP (CLever Audio Plugin) format
    Internal ///< Built-in AESTRA plugins
};

/**
 * @brief Plugin type/category
 */
enum class PluginType : uint8_t {
    Effect,     ///< Audio effect (EQ, compressor, reverb, etc.)
    Instrument, ///< Virtual instrument (synth, sampler)
    MidiEffect, ///< MIDI processor (arpeggiator, chord generator)
    Analyzer    ///< Analysis plugin (spectrum, loudness meter)
};

/**
 * @brief How a parameter's 0..1 value reaches the number it displays as.
 */
enum class ParamCurve : uint8_t {
    Linear, ///< value = min + norm * (max - min)
    Log,    ///< value = min * (max / min) ^ norm      (min must be > 0)
    Stepped ///< the parameter picks one of `labels`; norm = index / (labels - 1)
};

/**
 * @brief A parameter's display units and the mapping to them, declared.
 *
 * Complements PluginParameter, which describes the normalized side. min/max are
 * in @ref unit, not 0..1 — that is the whole point: a caller reads the range it
 * can ask for.
 */
struct ParameterTextInfo {
    std::string unit;                    ///< "Hz", "dB", "ms", ":1", "%", "" for a bare number
    double min = 0.0;                    ///< Smallest value in unit
    double max = 1.0;                    ///< Largest value in unit
    ParamCurve curve = ParamCurve::Linear;
    std::vector<std::string> labels;     ///< Stepped only: one per position, low to high
    std::string note;                    ///< Optional: a caveat worth publishing
};

/**
 * @brief Plugin metadata information
 */
struct PluginInfo {
    std::string id;             ///< Unique identifier (VST3 UID / CLAP ID)
    std::string name;           ///< Display name
    std::string vendor;         ///< Vendor/manufacturer name
    std::string version;        ///< Version string
    std::string category;       ///< Category string (e.g., "Dynamics", "Reverb")
    PluginFormat format;        ///< Plugin format
    PluginType type;            ///< Plugin type
    std::filesystem::path path; ///< Path to plugin file

    uint32_t numAudioInputs = 2;  ///< Number of audio input channels
    uint32_t numAudioOutputs = 2; ///< Number of audio output channels
    bool hasMidiInput = false;    ///< Accepts MIDI input
    bool hasMidiOutput = false;   ///< Produces MIDI output
    bool hasEditor = false;       ///< Has graphical editor

    bool isValid() const { return !id.empty() && !name.empty(); }
};

/**
 * @brief Plugin parameter descriptor
 */
struct PluginParameter {
    uint32_t id = 0;       ///< Unique parameter ID
    std::string name;      ///< Display name
    std::string shortName; ///< Short name for compact displays
    std::string unit;      ///< Unit string (%, dB, Hz, etc.)

    float defaultValue = 0.0f; ///< Default value (normalized 0-1)
    float minValue = 0.0f;     ///< Minimum value
    float maxValue = 1.0f;     ///< Maximum value

    bool isAutomatable = true; ///< Can be automated
    bool isBypass = false;     ///< Is the bypass parameter
    bool isReadOnly = false;   ///< Read-only (output only)

    uint32_t stepCount = 0; ///< 0 = continuous, >0 = stepped

    /// Something the player does, not part of the sound (Verb's Freeze): like bypass, a preset never touches it.
    bool isPerformance = false;
};

class PluginPictureFeed;

/**
 * @brief Abstract plugin instance interface
 *
 * This interface wraps format-specific plugin implementations (VST3, CLAP)
 * providing a unified API for the audio engine to interact with plugins.
 *
 * Thread Safety:
 * - initialize(), shutdown(), activate(), deactivate() must be called from main thread
 * - process() is called from audio thread (RT-safe)
 * - Parameter getters/setters are thread-safe
 * - State save/load must be called from main thread
 * - Editor methods must be called from UI thread
 */
class IPluginInstance {
public:
    virtual ~IPluginInstance() = default;

    // ==============================
    // Lifecycle Management
    // ==============================

    /**
     * @brief Initialize the plugin for processing
     * @param sampleRate Audio sample rate in Hz
     * @param maxBlockSize Maximum frames per process() call
     * @return true on success
     */
    virtual bool initialize(double sampleRate, uint32_t maxBlockSize) = 0;

    /**
     * @brief Shutdown the plugin, releasing all resources
     */
    virtual void shutdown() = 0;

    /**
     * @brief Activate the plugin for processing
     * Called when audio engine starts or plugin is enabled
     */
    virtual void activate() = 0;

    /**
     * @brief Deactivate the plugin
     * Called when audio engine stops or plugin is disabled
     */
    virtual void deactivate() = 0;

    /**
     * @brief Check if plugin is currently active
     */
    virtual bool isActive() const = 0;

    // ==============================
    // Audio Processing (RT-safe)
    // ==============================

    /**
     * @brief Process audio through the plugin
     *
     * This method is called from the audio thread and must be RT-safe:
     * - No memory allocations
     * - No locks (except lock-free structures)
     * - No system calls
     *
     * @param inputs Array of input channel buffers
     * @param outputs Array of output channel buffers
     * @param numInputChannels Number of input channels
     * @param numOutputChannels Number of output channels
     * @param numFrames Number of frames to process
     * @param midiInput Optional MIDI input buffer
     * @param midiOutput Optional MIDI output buffer
     */
    virtual void process(const float* const* inputs, float** outputs, uint32_t numInputChannels,
                         uint32_t numOutputChannels, uint32_t numFrames, const MidiBuffer* midiInput = nullptr,
                         MidiBuffer* midiOutput = nullptr) = 0;

    /// Where the effect chain leaves this plugin's sound for its editor's picture; null when it draws none.
    virtual PluginPictureFeed* pictureFeed() noexcept { return nullptr; }

    // ==============================
    // Parameters
    // ==============================

    /**
     * @brief Get all parameter descriptors
     */
    virtual std::vector<PluginParameter> getParameters() const = 0;

    /**
     * @brief Get parameter count
     */
    virtual uint32_t getParameterCount() const = 0;

    /**
     * @brief Get current parameter value (normalized 0-1)
     * @param id Parameter ID
     * @return Current value, or 0 if parameter not found
     */
    virtual float getParameter(uint32_t id) const = 0;

    virtual float getParameterApproximate(uint32_t id) const { return getParameter(id); }

    /**
     * @brief Set parameter value (normalized 0-1)
     * @param id Parameter ID
     * @param value Normalized value (0-1)
     */
    virtual void setParameter(uint32_t id, float value) = 0;

    // ==============================
    // Render-thread automation contract (V8-A5)
    // ==============================
    //
    // How the engine drives a plugin parameter from an automation curve, with
    // no knowledge of the plugin's format. The engine asks the plugin, never
    // the plugin's PluginFormat: a format name says nothing about whether a
    // write from the render thread is safe, and a VST3/CLAP adapter must be
    // able to satisfy this without the engine changing.
    //
    // Both calls are made ONLY from the render thread, once per block per
    // automated parameter, before process() runs for that block.

    /**
     * @brief Can this instance take automation writes from the render thread?
     *
     * Default false: a plugin is not automated until it says it can be. The
     * engine skips (and counts) curves aimed at such a plugin instead of
     * guessing. Constant for the life of the instance.
     */
    virtual bool supportsRealtimeAutomation() const noexcept { return false; }

    /**
     * @brief Hand the plugin the automated value for this block.
     *
     * Render thread, real-time rules: no allocation, no locks, no I/O, no
     * waiting. Only called when supportsRealtimeAutomation() is true.
     *
     * - `id` is the plugin's stable parameter id (the same id getParameters()
     *   reports). An unknown id is ignored.
     * - `normalizedValue` is finite and in the parameter's normalized range,
     *   exactly as setParameter() takes it.
     * - The plugin owns smoothing. The engine hands over the raw target once
     *   per block, so automation and a manual edit share one smoother.
     *
     * How a plugin satisfies it is its own business. An internal plugin stores
     * to atomic parameter storage. A hosted-format adapter appends to a
     * lock-free queue that process() drains into the format's own parameter
     * change mechanism (VST3 IParameterChanges, CLAP param events).
     */
    virtual void applyAutomation(uint32_t /*id*/, float /*normalizedValue*/) noexcept {}

    /// The plugin's own bypass, the one its window shows; empty when it has none. The mixer's switch moves this one, so the
    /// two always agree (owner, 2 Jan 2027). Never waits for the plugin.
    virtual std::optional<bool> ownBypass() const { return std::nullopt; }
    virtual void setOwnBypass(bool /*bypassed*/) {}
    /// Its window is open, where it can be clicked: ask the plugin itself. May wait a moment; not every frame.
    virtual void askOwnBypass() {}

    /// The power button in the plugin's own window is off. The chain glides to the dry sound; see playOnWhileOff().
    virtual bool isSwitchedOff() const noexcept { return false; }
    /// Audio thread. While @p on, process() plays as if switched on: the chain mixes its sound out.
    virtual void playOnWhileOff(bool /*on*/) noexcept {}

    virtual bool isOutOfProcess() const noexcept { return false; }
    /// Its saved sound is still loading (a sampler reading samples): it is silent until that is done.
    virtual bool isStillLoading() const noexcept { return false; }

    /// True when a note's own pan moves the plugin's whole output, because the plugin says it cannot pan one note.
    virtual bool pansNotesTogether() const noexcept { return false; }

    /**
     * @brief Get parameter value as display string
     * @param id Parameter ID
     * @return Formatted string for display
     */
    virtual std::string getParameterDisplay(uint32_t id) const = 0;

    /**
     * @brief Describe how a parameter's 0..1 value maps to the unit it displays in.
     *
     * The display string is one direction of a mapping the plugin already owns.
     * This is the same mapping declared, so a client can compute the value for a
     * target ("3.5 kHz", "+2.4 dB") instead of setting one, reading the display
     * back and bisecting — which is what an agent had to do for every EQ band
     * before #1405.
     *
     * Returning false (the default) means "this parameter is normalized only":
     * the caller is told that, rather than being given a range that is really
     * 0..1 dressed in a unit.
     *
     * Not real-time: called from query and command-building paths.
     */
    virtual bool describeParameterText(uint32_t /*id*/, ParameterTextInfo& /*out*/) const { return false; }

    /**
     * @brief Read a value written in the parameter's own unit, as normalized 0..1.
     *
     * Accepts what getParameterDisplay() prints, and close variants: "3.5k",
     * "3500 Hz", "+2.4 dB", "30 ms", "2:1", "85%". THE CALLER DECIDES whether a
     * plain number is normalized or a unit value; this is only asked when the
     * text is a unit value (see SetEffectParamCommand). Out-of-range and
     * unparseable input return false with @p error naming the unit and range.
     *
     * Not real-time: called from command building.
     */
    virtual bool parseParameterText(uint32_t /*id*/, const std::string& /*text*/, float& /*normalized*/,
                                    std::string& /*error*/) const {
        return false;
    }

    // ==============================
    // State Management
    // ==============================

    /**
     * @brief Save plugin state to binary data
     * @return State data, empty vector on failure
     */
    virtual std::vector<uint8_t> saveState() const = 0;

    /**
     * @brief saveState() that can tell a failed capture from a genuinely empty state.
     * @return true when @p outState holds the plugin's state (possibly empty); false on capture failure.
     * Implementations whose capture can fail (host wrappers, out-of-process) must override this;
     * the default exists for infallible built-in implementations.
     */
    virtual bool saveStateWithResult(std::vector<uint8_t>& outState) const {
        outState = saveState();
        return true;
    }

    /**
     * @brief Load plugin state from binary data
     * @param state State data from previous saveState()
     * @return true on success
     */
    virtual bool loadState(const std::vector<uint8_t>& state) = 0;

    // ==============================
    // Editor (UI Thread)
    // ==============================

    /**
     * @brief Check if plugin has a graphical editor
     */
    virtual bool hasEditor() const = 0;

    /**
     * @brief Open the plugin editor window
     * @param parentWindow Native parent window handle (HWND on Windows)
     * @return true if editor opened successfully
     */
    virtual bool openEditor(void* parentWindow) = 0;

    /**
     * @brief Whether the plugin makes its own top-level window (the sandbox helper does), so the app must not make one
     * to embed it in. When true, openEditor()'s argument is not a parent to embed in: pass nullptr, or on Linux the
     * app's own X11 window id, which the sandbox helper makes the plugin's window transient for (kept above the app).
     */
    virtual bool ownsEditorWindow() const { return false; }

    /**
     * @brief Raise an already-open editor to the front.
     * @return true when the host could do it. False is not an error: an in-process
     * editor is a widget the app itself raises.
     *
     * Needed because a sandboxed plugin's window belongs to another process, so the
     * app cannot raise it directly: asking the host beats doing nothing when someone
     * clicks Edit on an editor that is already open behind the main window.
     */
    virtual bool raiseEditor() { return false; }

    /**
     * @brief Open the editor inside the app's window, as a child the app places itself.
     * @param parentWindow the app's native window (an X11 Window id).
     * @return the editor's own window id, or 0 when the host cannot embed (then use openEditor()).
     *
     * A sandboxed plugin's window belongs to the helper process, but on X11 it can still be a child of the app's
     * window: the app then keeps it inside a plugin panel, moves it with the panel and resizes it from the panel's
     * grip. canResizeEditor() says whether the plugin accepts other sizes.
     */
    virtual std::uintptr_t openEditorEmbedded(std::uintptr_t parentWindow) {
        (void)parentWindow;
        return 0;
    }
    /// Whether the open editor accepts a size other than the one it asked for.
    virtual bool canResizeEditor() const { return false; }

    /**
     * @brief Close the plugin editor window
     */
    virtual void closeEditor() = 0;

    /**
     * @brief Check if editor is currently open
     */
    virtual bool isEditorOpen() const = 0;

    /**
     * @brief Get preferred editor size
     * @return Width and height in pixels
     */
    virtual std::pair<int, int> getEditorSize() const = 0;

    /**
     * @brief Resize editor to new size
     * @param width New width in pixels
     * @param height New height in pixels
     * @return true if resize was successful
     */
    virtual bool resizeEditor(int width, int height) = 0;

    // ==============================
    // Plugin Info
    // ==============================

    /**
     * @brief Get plugin information
     */
    virtual const PluginInfo& getInfo() const = 0;

    /**
     * @brief Get latency introduced by the plugin in samples
     */
    virtual uint32_t getLatencySamples() const = 0;

    /**
     * @brief Get tail length in samples (for effects like reverb)
     */
    virtual uint32_t getTailSamples() const = 0;

    // ==============================
    // Watchdog (Real-Time Safety)
    // ==============================

    /**
     * @brief Watchdog statistics
     */
    struct WatchdogStats {
        double maxExecutionTimeNs = 0.0; ///< Peak execution time in nanoseconds
        double avgExecutionTimeNs = 0.0; ///< Exponential moving average
        uint64_t violationCount = 0;     ///< Number of budget violations
        bool isBypassed = false;         ///< Automatically bypassed by watchdog
    };

    /**
     * @brief Get current watchdog statistics
     */
    virtual WatchdogStats getWatchdogStats() const = 0;

    /**
     * @brief Reset watchdog statistics and re-enable plugin if bypassed
     */
    virtual void resetWatchdog() = 0;

    /**
     * @brief Check if plugin was bypassed by the watchdog
     */
    virtual bool isBypassedByWatchdog() const = 0;

    /**
     * @brief Check if plugin has crashed (fatal exception caught)
     */
    virtual bool isCrashed() const = 0;
};

/**
 * @brief Unique pointer type for plugin instances
 */
using PluginInstancePtr = std::shared_ptr<IPluginInstance>;

/// Counts up with every reading of a plugin's settings, so that of two readings the newer one can be told.
inline uint64_t nextPluginReading() {
    static std::atomic<uint64_t> last{0};
    return ++last;
}

/// Hands out settings that were read ahead of the save that writes them.
struct PluginStateCaptureFn : std::function<bool(const IPluginInstance& plugin, std::vector<uint8_t>& outState)> {
    using std::function<bool(const IPluginInstance& plugin, std::vector<uint8_t>& outState)>::function;
    uint64_t reading{0}; ///< when (nextPluginReading)
};

struct PluginStatePreCapture {
    struct Store {
        std::vector<PluginInstancePtr> targets;
        std::unordered_map<const IPluginInstance*, std::vector<uint8_t>> captured;
    };

    std::vector<PluginInstancePtr> targets;
    uint64_t reading{0};

    void captureAll(const std::atomic<bool>* stopRequested = nullptr) {
        reading = nextPluginReading();
        for (const auto& target : targets) {
            if (stopRequested != nullptr && stopRequested->load(std::memory_order_acquire))
                break;
            if (!target || !target->isOutOfProcess())
                continue;
            std::vector<uint8_t> state;
            if (target->saveStateWithResult(state))
                captured[target.get()] = std::move(state);
        }
    }

    PluginStateCaptureFn capturer() const {
        auto store = std::make_shared<Store>();
        store->targets = targets;
        store->captured = captured;
        PluginStateCaptureFn capture = [store](const IPluginInstance& plugin, std::vector<uint8_t>& outState) {
            if (!plugin.isOutOfProcess())
                return plugin.saveStateWithResult(outState);
            const auto it = store->captured.find(&plugin);
            if (it == store->captured.end())
                return false;
            outState = it->second;
            return true;
        };
        capture.reading = reading;
        return capture;
    }

    std::unordered_map<const IPluginInstance*, std::vector<uint8_t>> captured;
};

/**
 * @brief Simple MIDI buffer for plugin processing
 */
class MidiBuffer {
public:
    MidiBuffer() = default;

    static constexpr size_t kMaxEvents = 1024;

    // Explicit copy logic since atomic deletes default copy/move
    MidiBuffer(const MidiBuffer& other) {
        // Not strictly thread safe to copy other while it's being written,
        // but meaningful for vector resize if done from a safe thread.
        // Copy events
        uint32_t count = other.m_eventCount.load(std::memory_order_acquire);
        m_eventCount.store(count, std::memory_order_release);
        std::memcpy(m_events, other.m_events, sizeof(Event) * kMaxEvents);
    }

    MidiBuffer& operator=(const MidiBuffer& other) {
        if (this != &other) {
            uint32_t count = other.m_eventCount.load(std::memory_order_acquire);
            m_eventCount.store(count, std::memory_order_release);
            std::memcpy(m_events, other.m_events, sizeof(Event) * kMaxEvents);
        }
        return *this;
    }

    // Move is same as copy for atomic + POD array
    MidiBuffer(MidiBuffer&& other) noexcept {
        uint32_t count = other.m_eventCount.load(std::memory_order_acquire);
        m_eventCount.store(count, std::memory_order_release);
        std::memcpy(m_events, other.m_events, sizeof(Event) * kMaxEvents);
        // Reset other not strictly needed but good practice
        other.m_eventCount.store(0, std::memory_order_release);
    }

    struct Event {
        uint32_t sampleOffset; ///< Sample offset within buffer
        uint8_t data[4];       ///< MIDI data (3 bytes + padding)
        uint8_t size;          ///< Number of valid bytes (1-3)
        /// Identity of the note a note-on/off belongs to (0 = unknown, e.g. live MIDI).
        /// MIDI carries only the pitch; the scheduler knows which note it means, so a
        /// note-off can end exactly its own note even when notes of one pitch overlap.
        uint32_t noteId;
    };

    /// False when the event was not taken: the buffer is full.
    bool addEvent(uint32_t sampleOffset, const uint8_t* data, uint8_t size, uint32_t noteId = 0) {
        if (size <= 3 && data != nullptr) {
            uint32_t index = m_eventCount.load(std::memory_order_acquire);
            while (index < kMaxEvents) {
                const uint32_t desired = index + 1;
                if (!m_eventCount.compare_exchange_weak(index, desired,
                                                        std::memory_order_acq_rel,
                                                        std::memory_order_acquire)) {
                    continue;
                }
                Event& e = m_events[index];
                e.sampleOffset = sampleOffset;
                e.size = size;
                e.noteId = noteId;
                std::memset(e.data, 0, sizeof(e.data));
                std::memcpy(e.data, data, size);
                return true;
            }
        }
        return false;
    }

    void clear() { m_eventCount.store(0, std::memory_order_release); }
    bool isEmpty() const { return m_eventCount.load(std::memory_order_acquire) == 0; }
    size_t getEventCount() const {
        size_t count = m_eventCount.load(std::memory_order_acquire);
        return count > kMaxEvents ? kMaxEvents : count;
    }
    const Event& getEvent(size_t index) const {
        assert(index < kMaxEvents);
        return m_events[index];
    }

    /**
     * @brief Helper to add a Note On event
     */
    bool addNoteOn(uint8_t channel, uint8_t pitch, uint8_t velocity, uint32_t sampleOffset) {
        uint8_t data[3] = {static_cast<uint8_t>(0x90 | ((channel - 1) & 0x0F)), pitch, velocity};
        return addEvent(sampleOffset, data, 3);
    }

    /**
     * @brief Helper to add a Note Off event
     */
    bool addNoteOff(uint8_t channel, uint8_t pitch, uint8_t velocity, uint32_t sampleOffset) {
        uint8_t data[3] = {static_cast<uint8_t>(0x80 | ((channel - 1) & 0x0F)), pitch, velocity};
        return addEvent(sampleOffset, data, 3);
    }

    // Iterator support
    const Event* begin() const { return &m_events[0]; }
    const Event* end() const { return &m_events[getEventCount()]; }

private:
    Event m_events[kMaxEvents];
    std::atomic<uint32_t> m_eventCount{0};
};

} // namespace Audio
} // namespace Aestra

// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "InputSelection.h"
#include "../AestraUUID.h"
#include "../DSP/AudioProcessor.h"
#include "../Drivers/AudioDriverTypes.h"
#include "../Plugin/EffectChain.h"
#include "AudioCommandQueue.h"
#include "AudioGraph.h"
#include "MixerBus.h"
#include "../Models/FrozenTrackState.h"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include "AestraAtomicSharedPtr.h"
#include <string>
#include <vector>

namespace Aestra {
namespace Audio {

/**
 * @brief Unique identifier for a Mixer Channel
 */
struct MixerChannelID : public AestraUUID {
    /** @brief Cached numeric channel identifier. */
    uint64_t value = 0;

    MixerChannelID() = default;
    /** @brief Construct from a numeric identifier. */
    MixerChannelID(uint64_t v) : value(v) { low = v; }
    /** @brief Construct from a generic UUID by copying the low bits. */
    MixerChannelID(const AestraUUID& other) : AestraUUID(other), value(other.low) {}
};

/**
 * @brief Legacy alias for serialization
 */
using TrackUUID = AestraUUID;

/**
 * @brief Legacy Track states for UI compatibility
 */
enum class TrackState { Empty, Loading, Ready, Processing, Recording, Error };

/**
 * @brief Legacy Audio Quality definitions for UI compatibility
 */
enum class QualityPreset { Economy, Balanced, HighFidelity, Mastering, Custom };

enum class ResamplingMode { Fast, Medium, High, Ultra, Extreme, Perfect };

enum class AestraMode { Off, Transparent, Euphoric };

enum class InternalPrecision { Float32, Float64 };

enum class OversamplingMode { None, x2, x4, x8 };

struct AudioQualitySettings {
    /** @brief Preset controlling the remaining quality fields. */
    QualityPreset preset{QualityPreset::Balanced};
    /** @brief Resampling strategy. */
    ResamplingMode resampling{ResamplingMode::Medium};
    /** @brief Dithering mode applied on output. */
    DitheringMode dithering{DitheringMode::None};
    /** @brief Internal processing precision. */
    InternalPrecision precision{InternalPrecision::Float32};
    /** @brief Oversampling mode used by the channel. */
    OversamplingMode oversampling{OversamplingMode::None};
    /** @brief Whether DC removal is enabled. */
    bool removeDCOffset{true};
    /** @brief Whether the channel should apply soft clipping. */
    bool enableSoftClipping{false};
    /** @brief Aestra coloration mode. */
    AestraMode aestraMode{AestraMode::Off};

    /** @brief Apply a named quality preset. */
    void applyPreset(QualityPreset p) {
        preset = p;
        if (p == QualityPreset::Economy) {
            resampling = ResamplingMode::Fast;
            dithering = DitheringMode::None;
        } else if (p == QualityPreset::Balanced) {
            resampling = ResamplingMode::Medium;
            dithering = DitheringMode::Triangular;
        } else if (p == QualityPreset::HighFidelity) {
            resampling = ResamplingMode::High;
            // TODO: Implement high-pass dither in live path. Currently aliases to Triangular.
            dithering = DitheringMode::Triangular;
        } else if (p == QualityPreset::Mastering) {
            resampling = ResamplingMode::Perfect;
            // TODO: Implement noise-shaped dither in live path. Currently aliases to Triangular.
            dithering = DitheringMode::Triangular;
        }
    }
};

/**
 * @brief Mixer Channel - Dedicated routing and DSP entity (v3.0)



 *
 * Refactored from legacy Track.h. Stripped of timeline/clip storage.
 * Focuses on:
 * - Routing (MixerBus)
 * - Volume, Pan, Mute, Solo
 * - DSP Effects & Quality Settings
 */
class MixerChannel {
public:
    /** @brief Construct a mixer channel with a display name and stable channel ID. */
    MixerChannel(const std::string& name = "Channel", uint32_t channelId = 0);
    /** @brief Destroy the mixer channel and its owned processing objects. */
    ~MixerChannel();

    /** @brief Get the UUID-style channel identifier. */
    MixerChannelID getID() const { return m_uuid; }
    /** @brief Get the dense numeric channel identifier. */
    uint32_t getChannelId() const { return m_channelId; }

    /** @brief Override the persisted UUID for the channel. */
    void setUUID(const AestraUUID& uuid) { m_uuid = uuid; }
    /** @brief Get the persisted UUID for the channel. */
    const AestraUUID& getUUID() const { return m_uuid; }

    /** @brief Set the display name shown in the UI. */
    void setName(const std::string& name);
    /** @brief Get the display name shown in the UI. */
    const std::string& getName() const { return m_name; }
    /** @brief Set the UI accent color. */
    void setColor(uint32_t color);
    /** @brief Get the UI accent color. */
    uint32_t getColor() const { return m_color; }
    /** @brief Set the track color palette index (-1 = unset). */
    void setTrackColorIndex(int index) { m_trackColorIndex = index; }
    /** @brief Get the track color palette index (-1 = unset). */
    int getTrackColorIndex() const { return m_trackColorIndex; }

    /** @brief Set channel output volume. */
    void setVolume(float volume);
    /** @brief Get channel output volume. */
    float getVolume() const { return m_volume.load(); }
    /** @brief Set stereo pan. */
    void setPan(float pan);
    /** @brief Get stereo pan. */
    float getPan() const { return m_pan.load(); }
    /** @brief Set stereo width. */
    void setWidth(float width);
    /** @brief Get stereo width. */
    float getWidth() const { return m_width.load(); }
    /** @brief Set the channel trim offset (dB, pre-fader gain stage). */
    void setTrimDb(float trimDb) { m_trimDb.store(trimDb); }
    /** @brief Get the channel trim offset in dB. */
    float getTrimDb() const { return m_trimDb.load(); }
    /** @brief Set mute state. */
    void setMute(bool mute);
    /** @brief Check mute state. */
    bool isMuted() const { return m_muted.load(); }
    /** @brief Set solo state. */
    void setSolo(bool solo);
    /** @brief Check solo state. */
    bool isSoloed() const { return m_soloed.load(); }
    /** @brief Set solo-safe state. */
    void setSoloSafe(bool safe);
    /** @brief Check solo-safe state. */
    bool isSoloSafe() const { return m_soloSafe.load(); }

    /** @brief Arm or disarm the channel. */
    void setArmed(bool armed) {
        m_isArmed.store(armed);
        notifyInputMonitoringStateChanged();
    }
    /** @brief Check whether the channel is armed. */
    bool isArmed() const { return m_isArmed.load(); }
    /** @brief Enable or disable input monitoring. */
    void setMonitoringEnabled(bool enabled) {
        m_monitorInput.store(enabled);
        notifyInputMonitoringStateChanged();
    }
    /** @brief Check whether input monitoring is enabled. */
    bool isMonitoringEnabled() const { return m_monitorInput.load(); }
    /** @brief Choose what the track listens to: one input, a stereo pair, Auto or None (see InputSelection). */
    void setInputChannelIndex(int index) {
        m_inputChannelIndex.store(index);
        notifyInputMonitoringStateChanged();
    }
    /** @brief What the track listens to (see InputSelection). */
    int getInputChannelIndex() const { return m_inputChannelIndex.load(); }

    /** @brief What freeze did to this track, saved with the project so thaw works after a reopen (V83-E11). Control thread only. */
    FrozenTrackState& frozenTrack() { return m_frozenTrack; }
    const FrozenTrackState& frozenTrack() const { return m_frozenTrack; }

    /// Where the user put this channel's box in the routing graph (graph units). Empty: the graph places it. Saved with
    /// the project, never read by the audio thread.
    struct RoutingPosition {
        float x{0.0f}, y{0.0f};
    };
    const std::optional<RoutingPosition>& routingPosition() const { return m_routingPosition; }
    void setRoutingPosition(std::optional<RoutingPosition> position) { m_routingPosition = position; }

    // processAudio() and its prepareProcessingBuffers() companion were removed
    // in the v0.7.1 dead-code pass. A channel does not render itself: the graph
    // does. AudioGraphBuilder reads getEffectChainSnapshot() into the track
    // state and AudioEngine::renderGraph processes from there.

    /** @brief Get the last stereo correlation value reported by the bus. */
    float getLastCorrelation() const {
        // Return 0 if no bus (e.g. inactive)
        return m_mixerBus ? m_mixerBus->getLastCorrelation() : 0.0f;
    }

    /** @brief Access the owned mixer bus. */
    MixerBus* getMixerBus() { return m_mixerBus.get(); }
    /** @brief Access the owned mixer bus. */
    const MixerBus* getMixerBus() const { return m_mixerBus.get(); }

    /** @brief Set the audio-thread command sink used for RT-safe updates. Returns true when accepted. */
    using CommandSink = std::function<bool(const AudioQueueCommand&)>;
    void setCommandSink(CommandSink cb) {
        m_commandSink = std::move(cb);
        markStateDirty();
    }

    // A dropped state push leaves the engine stale until the next UI touch, so
    // a rejected push (or a newly installed sink, whose engine is unconfirmed)
    // marks the channel dirty and the UI pump re-pushes latest values (#913).
    void markStateDirty() { m_stateDirty.store(true, std::memory_order_relaxed); }
    bool isStateDirty() const { return m_stateDirty.load(std::memory_order_relaxed); }
    // Re-push current volume/pan/mute/solo when dirty. True when clean (or
    // became clean); false keeps the flag for the next pump. Non-RT only.
    bool resyncEngineState();
    /** @brief Set callback used to refresh input monitoring snapshots after route-affecting changes.
     * NOTE: Must be set before audio engine processing starts. Caller is responsible for thread safety. */
    void setInputMonitoringStateChangedCallback(std::function<void()> cb) {
        std::lock_guard<std::mutex> lock(m_monitoringCallbackMutex);
        m_inputMonitoringStateChanged = std::move(cb);
    }

    /** @brief Apply quality settings to the channel. */
    void setQualitySettings(const AudioQualitySettings&) {}

    /** @brief Access the insert-effect chain. */
    EffectChain& getEffectChain() { return m_effectChain; }
    /** @brief Access the insert-effect chain. */
    const EffectChain& getEffectChain() const { return m_effectChain; }

    void setEffectChainLatencyCallback(std::function<void()> callback) {
        m_effectChain.setLatencyChangedCallback(std::move(callback));
    }

    /** @brief Reset all plugins in the effect chain (panic/hard reset). */
    void resetEffectChain() { m_effectChain.reset(); }

    /** @brief Get the primary output destination identifier. */
    uint32_t getMainOutputId() const { return m_mainOutputId; }

    /** @brief Get a copy of the current send list. Thread-safe: caller must not be RT. */
    std::vector<AudioRoute> getSends() const;
    /**
     * @brief Add a send route. Mints a stable sendId when the route carries
     * none (0); a caller-supplied nonzero sendId is preserved (undo restore).
     */
    void addSend(const AudioRoute& route);
    /** @brief Insert a send route at a position (undo of removeSend). Preserves the route's sendId. */
    void insertSend(int index, const AudioRoute& route);
    /**
     * @brief Replace the send with the given stable sendId. The replacement
     * keeps the existing sendId (identity is owned by the channel).
     */
    void setSend(uint64_t sendId, const AudioRoute& route);
    /** @brief Replace all send routes from an off-audio-thread snapshot. */
    void replaceSends(const std::vector<AudioRoute>& routes);
    /** @brief Remove the send with the given stable sendId. */
    void removeSend(uint64_t sendId);
    /** @brief Positional lookup for a stable sendId; -1 when absent. */
    int findSendIndex(uint64_t sendId) const;

    // setEffectChainSnapshot() went with them. It wrote a member that only the
    // removed processAudio() ever read, so in production the value was written
    // by nobody and read by nobody -- while the getter below had already been
    // migrated to the canonical snapshot. Half a migration is how a channel
    // ends up holding two disagreeing answers to the same question.

    /** @brief The channel's effect chain snapshot, owned by EffectChain. */
    std::shared_ptr<const EffectChainSnapshot> getEffectChainSnapshot() const {
        return m_effectChain.getSnapshot();
    }

    /** @brief Set the primary output destination identifier. */
    void setMainOutputId(uint32_t id) { m_mainOutputId = id; }

private:
    std::string m_name;
    AestraUUID m_uuid;
    uint32_t m_channelId;
    uint32_t m_color;
    int m_trackColorIndex{-1};

    // Audio parameters (atomic for thread safety)
    std::atomic<float> m_volume{1.0f};
    std::atomic<float> m_pan{0.0f};
    std::atomic<float> m_width{1.0f};
    std::atomic<float> m_trimDb{0.0f};
    std::atomic<bool> m_muted{false};
    std::atomic<bool> m_soloed{false};
    std::atomic<bool> m_soloSafe{false};

    // True while the engine may hold older mixer values than these atomics.
    std::atomic<bool> m_stateDirty{false};

    // Recording
    std::atomic<bool> m_isArmed{false};
    std::atomic<bool> m_monitorInput{false};
    std::atomic<int> m_inputChannelIndex{-2}; // -2 = Auto mono, -1 = None, 0 = Input 1, 1 = Input 2, ...
    FrozenTrackState m_frozenTrack;
    std::optional<RoutingPosition> m_routingPosition;

    // Mixer integration
    std::unique_ptr<MixerBus> m_mixerBus;

    // Effect chain for insert effects
    EffectChain m_effectChain;

    CommandSink m_commandSink;

    // Input monitoring callback — protected by its own mutex (not m_sendMutex)
    mutable std::mutex m_monitoringCallbackMutex;
    std::function<void()> m_inputMonitoringStateChanged;

    // Routing (v3.1)
    // Primary output (defaults to Master). 0xFFFFFFFF = Master.
    uint32_t m_mainOutputId{0xFFFFFFFF};

    // Aux Sends / Direct Outs
    mutable std::mutex m_sendMutex;
    std::vector<AudioRoute> m_sends;
    uint64_t m_nextSendId{1}; // Monotonic sendId mint (never reused within a channel)
    /** @brief Positional lookup for a stable sendId; -1 when absent. Caller must hold m_sendMutex. */
    int findSendIndexLocked(uint64_t sendId) const;
    void identifySendLocked(AudioRoute& route); ///< Gives the route an id no other send here has.

    void notifyInputMonitoringStateChanged() {
        std::function<void()> cb;
        {
            std::lock_guard<std::mutex> lock(m_monitoringCallbackMutex);
            cb = m_inputMonitoringStateChanged;
        }
        if (cb) {
            cb();
        }
    }
};


} // namespace Audio
} // namespace Aestra

// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "MixerMath.h"
#include "Events/Connection.h"
#include "../Core/SelectionModel.h"
#include "MeterSnapshot.h"
#include "ChannelSlotMap.h"
#include "TrackManager.h"
#include "Commands/CommandHistory.h"
#include "Commands/PluginCommands.h"
#include <memory>
#include <optional>
#include <vector>
#include <string>
#include <unordered_map>
#include <limits>
#include <cstdint>
#include <cmath>
#include <algorithm>

namespace Aestra {
namespace Audio {
    class AudioDeviceManager;
}

/**
 * @brief Per-channel UI state for the mixer.
 *
 * Stores channel identity, control state, and meter smoothing state.
 * Meter values are stored in dB space for natural-looking decay.
 *
 * Requirements: 3.1 - Each channel strip SHALL display track name and color.
 * Requirements: 12.3 - Meter smoothing state per channel.
 */
struct ChannelViewModel {
    // Identity
    uint32_t id{0};                      ///< Stable track/channel ID
    uint32_t slotIndex{0};               ///< Dense index into MeterSnapshotBuffer
    Audio::MixerChannel* channel{nullptr};   ///< Raw pointer for state sync/toggles (UI thread)

    std::string name;                    ///< Display name
    int trackColorIndex{-1};             ///< Palette index (-1 = unset, 0-7 = palette)
    std::string routeName{"Master"};     ///< Output routing name
    uint32_t mainOutputId{0};            ///< 0 = Master, otherwise channel ID
    bool masterSendEnabled{true};        ///< True when audible main path reaches master directly

    // Control state (reflects engine, optimistic updates allowed)
    float faderGainDb{0.0f};             ///< Fader position in dB
    float pan{0.0f};                     ///< Pan position (-1.0 to 1.0)
    float width{1.0f};                   ///< Stereo Width (0.0 to 3.0)
    float trimDb{0.0f};                  ///< Trim/gain in dB
    bool muted{false};                   ///< Mute state
    bool soloed{false};                  ///< Solo state
    bool armed{false};                   ///< Record arm state
    bool monitored{false};               ///< Input monitor state
    int inputChannelIndex{-1};           ///< Input channel index (see InputSelection: one input, a pair, Auto or None)
    float inputPeak{0.0f};               ///< Smoothed live hardware-input peak (0..1)
    std::string inputSourceName{"None"}; ///< Human-readable current input source

    // FX state
    struct InsertViewModel {
        std::string name;
        std::string id;
        bool bypassed{false};
        bool bypassDirty{false}; // UI has pending change not yet synced
        bool pendingRemoval{false}; // UI has requested removal, waiting for engine
        float mix{1.0f};
        bool isEmpty{true};
        bool stopped{false}; ///< the plugin crashed and waits for a restart
    };
    std::vector<InsertViewModel> inserts; // Fixed size usually, or dynamic
    int fxCount{0};                      ///< Number of insert effects
    // Automation presence (FD-16): read-only exposure of persisted curves
    // addressing this channel. Derived each syncFromEngine; never authored here.
    int automationCurveCount{0};         ///< Curves targeting this channel (unassigned id 0 never counts)
    uint32_t automationTargetMask{0};    ///< bit0 Volume · bit1 Pan · bit2 custom/other

    // Meter state (UI-side smoothing, stored in dB)
    float envPeakL{MixerMath::DB_MIN};       ///< Fast peak envelope (dB)
    float envPeakR{MixerMath::DB_MIN};       ///< Fast peak envelope (dB)
    float envEnergyL{MixerMath::DB_MIN};     ///< Energy/RMS envelope (dB)
    float envEnergyR{MixerMath::DB_MIN};     ///< Energy/RMS envelope (dB)
    float envLowEnergyL{MixerMath::DB_MIN};  ///< Low-frequency energy envelope (dB)
    float envLowEnergyR{MixerMath::DB_MIN};  ///< Low-frequency energy envelope (dB)
    float smoothedPeakL{MixerMath::DB_MIN};  ///< Smoothed left peak (dB)
    float smoothedPeakR{MixerMath::DB_MIN};  ///< Smoothed right peak (dB)
    float smoothedRmsL{MixerMath::DB_MIN};   ///< Smoothed left RMS (dB)
    float smoothedRmsR{MixerMath::DB_MIN};   ///< Smoothed right RMS (dB)
    float correlation{0.0f};                 ///< Phase correlation (-1.0 to 1.0)
    float sidechainPeak{0.0f};               ///< Live sidechain detector input peak (linear 0..1)
    float integratedLufs{-144.0f};           ///< Integrated/Gated LUFS (dB)
    float momentaryLufs{-144.0f};            ///< Momentary (400 ms) LUFS, master only
    float shortTermLufs{-144.0f};            ///< Short-term (3 s) LUFS, master only
    float truePeakDb{-144.0f};               ///< Held true peak in dBTP, master only (-144 = none yet)
    float peakHoldL{MixerMath::DB_MIN};      ///< Peak hold left (dB)
    float peakHoldR{MixerMath::DB_MIN};      ///< Peak hold right (dB)
    double peakHoldTimerL{0.0};              ///< Time since peak hold set (seconds)
    double peakHoldTimerR{0.0};              ///< Time since peak hold set (seconds)
    bool clipLatchL{false};                  ///< Left channel clip latch
    bool clipLatchR{false};                  ///< Right channel clip latch
    bool suppressClipRelatchL{false};        ///< Ignore re-latch until clip drops once
    bool suppressClipRelatchR{false};        ///< Ignore re-latch until clip drops once
    
    struct SendViewModel {
        uint64_t sendId{0};         // Stable identity (Contract D2); never an index
        uint32_t targetId{0};
        std::string targetName;
        float gain{1.0f};           // Linear gain
        float pan{0.0f};
        bool postFader{true};
        bool muted{false};
        bool sidechainOnly{false};
    };
    std::vector<SendViewModel> sends;
    std::optional<Audio::MixerChannel::RoutingPosition> routingPosition; ///< the user's place for its box in the routing graph

    /// What the channel is to the others (V81-M1): a Bus when other channels route their main output into it,
    /// a Return when other channels send to it, else a plain Track. A bus that also receives sends stays a Bus.
    enum class Role { Track, Bus, Return };
    Role role{Role::Track};
    std::vector<std::string> soundsElsewhere; ///< the track's sounds, when none of them plays through this channel
    uint32_t soundsChannelId{0};              ///< where the first of them does

    /// Highest peak since the last reset, in dB; the strip footer reads it. Cleared by resetPeaks().
    float peakSinceResetDb{MixerMath::DB_MIN};

    /**
     * @brief Reset meter state to silence.
     */
    void resetMeters() {
        envPeakL = MixerMath::DB_MIN;
        envPeakR = MixerMath::DB_MIN;
        envEnergyL = MixerMath::DB_MIN;
        envEnergyR = MixerMath::DB_MIN;
        envLowEnergyL = MixerMath::DB_MIN;
        envLowEnergyR = MixerMath::DB_MIN;
        smoothedPeakL = MixerMath::DB_MIN;
        smoothedPeakR = MixerMath::DB_MIN;
        peakHoldL = MixerMath::DB_MIN;
        peakHoldR = MixerMath::DB_MIN;
        peakHoldTimerL = 0.0;
        peakHoldTimerR = 0.0;
        clipLatchL = false;
        clipLatchR = false;
        suppressClipRelatchL = false;
        suppressClipRelatchR = false;
    }
};


/**
 * @brief UI state manager for the mixer panel.
 *
 * Uses stable unique_ptr storage to prevent pointer invalidation when
 * channels are added/removed. An id→index map provides O(1) lookup.
 *
 * Meter smoothing happens in dB space for natural-looking decay.
 * Audio thread writes LINEAR peaks, this class converts to dB and applies smoothing.
 *
 * Requirements: 1.3 - Meter values SHALL update at minimum 30 Hz.
 * Requirements: 1.4 - Meter ballistics SHALL use attack ≤10ms, release 300ms.
 * Requirements: 9.1, 9.2, 9.3 - Peak hold and clip latch behavior.
 */
class MixerViewModel {
public:
    enum class MeterMode { Musical, Technical, Hybrid };

    /// Meter smoothing parameters (visual ballistics)
    static constexpr float PEAK_ATTACK_MS = 5.0f;
    static constexpr float PEAK_RELEASE_MS = 80.0f;
    static constexpr float ENERGY_ATTACK_MS = 35.0f;
    static constexpr float ENERGY_RELEASE_MS = 300.0f;
    static constexpr float LOW_ATTACK_MS = 50.0f;
    static constexpr float LOW_RELEASE_MS = 450.0f;
    static constexpr float DISPLAY_ATTACK_MS = 5.0f;
    static constexpr float DISPLAY_RELEASE_MS = 300.0f;

    MixerViewModel();
    ~MixerViewModel() = default;

    // Non-copyable, movable
    MixerViewModel(const MixerViewModel&) = delete;
    MixerViewModel& operator=(const MixerViewModel&) = delete;
    MixerViewModel(MixerViewModel&&) = default;
    MixerViewModel& operator=(MixerViewModel&&) = default;

    // Global State
    std::vector<std::string> inputNames;
    std::vector<int> inputDeviceIds; // Device IDs corresponding to inputNames (-1 = None)

    /**
     * @brief Refresh available inputs from device manager.
     */
    void refreshInputs(const Audio::AudioDeviceManager& deviceManager);

    /**
     * @brief Update meter values from snapshot buffer.
     *
     * Reads LINEAR peaks from snapshot, converts to dB, applies smoothing.
     * Called from UI thread at frame rate.
     *
     * @param snapshots Lock-free meter snapshot buffer
     * @param deltaTime Time since last update (seconds)
     */
    void updateMeters(const Audio::MeterSnapshotBuffer& snapshots, double deltaTime);

    /**
     * @brief Sync channel list from engine state.
     *
     * Rebuilds channel list to match current tracks.
     * Called when tracks are added/removed.
     *
     * @param trackManager Audio engine track manager
     * @param slotMap Channel ID to slot index mapping
     */
    void syncFromEngine(const Audio::TrackManager& trackManager,
                        const Audio::ChannelSlotMap& slotMap);
    /// Which strips no sound comes through, because the track's sounds have their own. After syncFromEngine().
    void syncSoundsElsewhere(Audio::TrackManager& trackManager);
    void updateInputDiagnostics(const Audio::TrackManager& trackManager, double deltaTime);

    /**
     * @brief Get channel by ID.
     *
     * O(1) lookup via id→index map.
     *
     * @param id Channel/track ID
     * @return Pointer to channel view model, or nullptr if not found
     */
    ChannelViewModel* getChannelById(uint32_t id);
    const ChannelViewModel* getChannelById(uint32_t id) const;

    /**
     * @brief Get currently selected channel.
     *
     * @return Pointer to selected channel, or nullptr if none selected
     */
    ChannelViewModel* getSelectedChannel();
    const ChannelViewModel* getSelectedChannel() const;

    /**
     * @brief Get channel count (excluding master).
     */
    size_t getChannelCount() const { return m_channels.size(); }

    /**
     * @brief Get channel by index.
     *
     * @param index Zero-based index
     * @return Pointer to channel, or nullptr if out of range
     */
    ChannelViewModel* getChannelByIndex(size_t index);
    const ChannelViewModel* getChannelByIndex(size_t index) const;

    /**
     * @brief Get master channel.
     */
    /// Forget every channel's peak-since-reset and clip latch (the mixer's "Reset peaks").
    void resetPeaks();

    ChannelViewModel* getMaster() { return m_master.get(); }
    const ChannelViewModel* getMaster() const { return m_master.get(); }

    /**
     * @brief Set selected channel by ID.
     *
     * @param id Channel ID, or -1 to clear selection
     * @param fromUser true for a user's pick (it becomes the one selection, spec slice 3); false for a display default
     *        (showing the master when nothing is selected), which must never take the selection from another surface.
     */
    void setSelectedChannelId(int32_t id, bool fromUser = true);

    /// The one selection model (Selection System Spec): a channel and its timeline track are one entry
    /// (TracksAndChannels, keyed by channel id). Null detaches.
    void setSelectionModel(Aestra::SelectionModel* model);
    /// The model id for a channel: its id, or a reserved key for the master (0 is the model's "no id").
    static uint64_t channelSelectionKey(int32_t channelId) {
        return channelId == 0 ? kMasterSelectionKey : static_cast<uint64_t>(static_cast<uint32_t>(channelId));
    }
    static constexpr uint64_t kMasterSelectionKey = 0xFFFFFFFFFFFFFF01ULL;

    /**
     * @brief Get selected channel ID.
     *
     * @return Selected channel ID, or -1 if none selected
     */
    int32_t getSelectedChannelId() const { return m_selectedChannelId; }

    /**
     * @brief Clear clip latch for a channel.
     *
     * @param id Channel ID
     */
    void clearClipLatch(uint32_t id);

    /**
     * @brief Clear clip latch for master channel.
     */
    void clearMasterClipLatch();

    void setMeterMode(MeterMode mode) { m_meterMode = mode; }
    MeterMode getMeterMode() const { return m_meterMode; }
    void setPreviewDuckState(float gain, const std::string& sourceLabel);
    void setPreviewDuckGain(float gain);
    float getPreviewDuckGain() const { return m_previewDuckGain; }
    const std::string& getPreviewDuckSourceLabel() const { return m_previewDuckSourceLabel; }
    bool isPreviewDuckingActive() const { return m_previewDuckGain < 0.995f; }

    /** @brief Set CommandHistory for undo/redo on plugin operations. */
    void setCommandHistory(Audio::CommandHistory* ch) { m_commandHistory = ch; }

    /** @brief Set the TrackManager used for routing validation and commands. */
    void setTrackManager(Audio::TrackManager* trackManager) { m_trackManager = trackManager; }

    // graphDirty and projectModified are scoped subscription signals for mixer state changes.

    struct Destination {
        uint32_t id;
        std::string name;
    };
    std::vector<Destination> getAvailableDestinations(uint32_t excludeId) const;

    // Send Management
    /// @p gain is linear; a send added from the mixer starts at -12 dB (0.25), which leaves headroom.
    void addSend(uint32_t channelId, uint32_t targetId, bool sidechainOnly = false, float gain = 1.0f);
    void removeSend(uint32_t channelId, uint64_t sendId);
    /// One undo step. After previewSendLevel() calls for the same send, that step goes back to before the first of them.
    void setSendLevel(uint32_t channelId, uint64_t sendId, float linearGain);
    /// Heard at once, no undo step: every move of a drag. End the drag with setSendLevel().
    void previewSendLevel(uint32_t channelId, uint64_t sendId, float linearGain);
    /// Drops the drag: the exact level it began at comes back, and it is not an edit.
    void cancelSendLevel() { if (const auto drag = m_sendDrag) setSendLevel(drag->channelId, drag->sendId, drag->startGain); }
    void cancelFader(); ///< the same for a fader: previewFader() is forgotten
    /// A drag of this level is open: previewed, and not yet kept, dropped or settled. @p sendId 0 is the channel's own fader.
    /// Whoever holds the mouse asks before ending the drag: after a settle and an undo there is nothing left to keep.
    bool dragsLevel(uint32_t channelId, uint64_t sendId) const {
        if (sendId == 0) return m_faderDrag && m_faderDrag->channelId == channelId;
        return m_sendDrag && m_sendDrag->channelId == channelId && m_sendDrag->sendId == sendId;
    }
    /// A level still under the mouse becomes an edit, exactly as if it had been let go. Call before anything that treats the
    /// mix as final: saving, undo. @p goOn: the drag is still open afterwards, from the level just kept (a save, not an undo).
    void settleDrags(bool goOn = false);
    /// Before a redo: a level still under the mouse goes back. Keeping it would be a new edit, and that empties the redo list.
    /// With nothing to redo the drag goes on.
    void dropDrags();
    void setSendDestination(uint32_t channelId, uint64_t sendId, uint32_t targetId);
    void setSendPostFader(uint32_t channelId, uint64_t sendId, bool postFader);
    void setSendSidechainOnly(uint32_t channelId, uint64_t sendId, bool sidechainOnly);
    void setMainOutputDestination(uint32_t channelId, uint32_t targetId);
    std::string getRoutingWarning(uint32_t channelId) const;

    /// Boxes the user placed in the routing graph (an empty position hands the box back to the automatic layout).
    using RoutingPlacement = std::pair<uint32_t, std::optional<Audio::MixerChannel::RoutingPosition>>;
    void arrangeRouting(const std::vector<RoutingPlacement>& boxes);

    /// A channel's fader in dB (at or below -90 is silence). One undo step; after previewFader() calls for the same
    /// channel that step goes back to before the first of them, and setting the value it began at records nothing.
    void setFader(uint32_t channelId, float db);
    /// Heard at once, no undo step: every move of a drag. End the drag with setFader().
    void previewFader(uint32_t channelId, float db);

    // Mute / Solo
    void toggleMute(uint32_t channelId);
    void toggleSolo(uint32_t channelId);

    // Insert Management
    void setInsertBypass(uint32_t channelId, int slotIndex, bool bypassed);
    void setInsertMix(uint32_t channelId, int slotIndex, float mix); ///< heard at once; finishInsertMix records it
    void finishInsertMix(); ///< the dry/wet knob was let go: one undo step back to where the drag began
    void moveInsert(uint32_t channelId, int fromSlot, int toSlot);
    void removeInsert(uint32_t channelId, int slot);

    // Graph/project state change signals (scoped subscription)
    Aestra::Events::Signal<void> graphDirty;
    Aestra::Events::Signal<void> projectModified;
    /// "Restart" was pressed on an insert whose plugin crashed.
    std::function<void(Audio::MixerChannel& channel, size_t slot)> onRestartInsert;

private:
    std::unordered_map<uint32_t, std::string> m_blockedRoutingWarnings;
    struct SendDrag {
        uint32_t channelId;
        uint64_t sendId;
        float startGain;
    };
    struct MixDrag {
        uint32_t channelId;
        int slot;
        float startMix;
    };
    std::optional<MixDrag> m_mixDrag; ///< an insert's dry/wet being dragged
    std::optional<SendDrag> m_sendDrag; ///< a send level being dragged
    struct FaderDrag {
        uint32_t channelId;
        float startVolume;
    };
    std::optional<FaderDrag> m_faderDrag; ///< a channel's fader being dragged
    void showFader(ChannelViewModel& ch, float db);
    /// A drag was taken back. An autosave during it copied the dragged level, so the next one has to run. A project without
    /// changes was not copied, and stays without.
    void copyAgain();

    /// Stable storage - pointers remain valid across add/remove
    std::vector<std::unique_ptr<ChannelViewModel>> m_channels;

    /// Master channel (always exists)
    std::unique_ptr<ChannelViewModel> m_master;

    /// O(1) lookup by channel ID
    std::unordered_map<uint32_t, size_t> m_idToIndex;

    /// Currently selected channel ID (-1 = none)
    int32_t m_selectedChannelId{-1};
    Aestra::SelectionModel* m_selectionModel{nullptr};
    Aestra::Subscription m_selectionSub;
    bool m_pushingSelection{false};
    void onSelectionModelChanged();

    // Default: FL-style body (energy) + peak overlay line (UI draws peak separately).
    MeterMode m_meterMode{MeterMode::Technical};

    float m_previewDuckGain{1.0f};
    std::string m_previewDuckSourceLabel;

    /// CommandHistory pointer for undo/redo on plugin operations (optional)
    Audio::CommandHistory* m_commandHistory = nullptr;

    /// TrackManager for routing validation + command construction (optional)
    Audio::TrackManager* m_trackManager = nullptr;

    /**
     * @brief Rebuild id→index map after channel list changes.
     */
    void rebuildIdMap();

    /**
     * @brief Apply meter smoothing to a single channel.
     *
     * @param channel Channel to update
     * @param linearL Left peak (LINEAR 0..1+)
     * @param linearR Right peak (LINEAR 0..1+)
     * @param clipL Left clip flag from snapshot
     * @param clipR Right clip flag from snapshot
     * @param deltaTime Time since last update (seconds)
     */
    void smoothMeterChannel(ChannelViewModel& channel,
                            const Audio::MeterSnapshotBuffer::MeterReadout& snapshot,
                            double deltaTime);
    /**
     * @brief Whether routing source -> target is legal. Delegates to the
     * TrackManager authority when wired (Routing Contract D1); falls back to
     * the VM-local topology walk otherwise.
     */
    bool canRouteTo(uint32_t sourceId, uint32_t targetId) const;
    bool routeWouldCreateCycle(uint32_t sourceId, uint32_t targetId) const;
    /** @brief Positional index of a sendId inside a channel's local send list; -1 when absent. */
    int findLocalSendIndex(const ChannelViewModel& ch, uint64_t sendId) const;
    /** @brief Engine-side route for a sendId; false when the engine no longer holds it. */
    bool tryGetEngineRoute(const Audio::MixerChannel* mc, uint64_t sendId, Audio::AudioRoute& out) const;
    /** @brief Mirror the engine-minted sendId of the last appended send into the local model. */
    void refreshLocalSendId(ChannelViewModel* ch, const Audio::MixerChannel* mc);
    bool hasRoutePath(uint32_t fromId, uint32_t targetId) const;
};

} // namespace Aestra

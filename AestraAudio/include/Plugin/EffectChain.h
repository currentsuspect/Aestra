// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "EffectSlotBlend.h"
#include "PluginHost.h"

#include <array>
#include <atomic>
#include <limits>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Aestra {
namespace Audio {

// Forward declarations
class PluginManager;
class EffectChainSnapshot;

/**
 * @brief What the audio thread shares with the control thread about one slot's occupant. It moves with the plugin.
 */
struct EffectSlotFaultState {
    std::atomic<bool> bypassedByNonFiniteOutput{false}; ///< Automatic bypass for unsafe plugin output
    std::atomic<uint64_t> nonFiniteOutputCount{0};
    EffectSlotBlend blend; ///< Dry/wet and the on/off fade
};

/**
 * @brief Single slot in an effect chain
 */
struct EffectSlot {
    PluginInstancePtr plugin;           ///< Plugin instance (nullptr = empty or missing)
    std::atomic<bool> bypassed{false};  ///< Bypass this slot
    std::atomic<float> dryWetMix{1.0f}; ///< 0.0 = dry only, 1.0 = wet only
    std::shared_ptr<EffectSlotFaultState> faultState{std::make_shared<EffectSlotFaultState>()};

    // Missing-plugin placeholder (#647).
    //
    // When loadState() cannot instantiate a plugin — it is not installed, the
    // scan cache is stale, or its id changed — the slot retains the plugin's
    // identity and its opaque state here instead of silently becoming empty.
    // saveState() re-emits the retained record verbatim, so a load/save cycle on
    // a machine missing the plugin does not destroy it.
    //
    // Non-RT only. process() never reads these; the RT predicate is isEmpty(),
    // which stays `plugin == nullptr` precisely so a placeholder is skipped by
    // the audio path without a null check.
    std::string missingPluginId;
    std::vector<uint8_t> missingPluginState;

    // Last-good state cache for crash preservation (#931).
    //
    // saveState() on a dead helper returns empty, which would cement the crash
    // into the project on the next save. So every successful non-empty
    // saveState() refreshes this cache, and a crashed occupant is emitted as a
    // #647-style record carrying the cached blob instead of the empty one.
    //
    // Keyed by instanceId: a replaced occupant mints a fresh id, so a stale
    // cache can never attach to a new plugin. Non-RT only, like the
    // missing-plugin record above. saveState() stays logically const — this is
    // memoization, hence mutable.
    mutable std::vector<uint8_t> lastGoodPluginState;
    mutable uint64_t lastGoodInstanceId{0};
    mutable uint64_t lastGoodReading{0}; ///< when it was read (nextPluginReading)

    /// RT predicate: is there a plugin to process here? Placeholders answer true.
    bool isEmpty() const { return plugin == nullptr; }

    /// Does this slot hold a retained record for a plugin that would not load?
    bool hasMissingPlugin() const { return plugin == nullptr && !missingPluginId.empty(); }

    /// Is this slot spoken for — by a live plugin or by a retained placeholder?
    /// This, not isEmpty(), is what "can I put a plugin here" should ask.
    bool isOccupied() const { return plugin != nullptr || !missingPluginId.empty(); }

    // Permanent identity for whatever occupies this slot (#667).
    //
    // The slot INDEX is a position; this is an identity. Automation must address
    // the plugin instance a curve was drawn for, never the position that instance
    // happened to occupy — reordering a chain is a rearrangement, never a
    // retarget. movePlugin/swapPlugins carry this value with the plugin, so a
    // reorder cannot silently re-point anything that refers to it.
    //
    // Zero means "nothing here". Minted by insertPlugin() and by loadState() for
    // slots restored from a pre-v2 chain that predates identity; cleared by
    // removePlugin(). A missing-plugin placeholder (#647) keeps its id, because
    // the slot still stands for the same plugin — automation addressed to a
    // plugin that failed to load must survive the round trip exactly as the
    // placeholder itself does.
    //
    // Minted process-wide rather than per-chain: a plugin dragged from one
    // channel strip to another keeps its identity, and per-chain counters would
    // collide across channels.
    uint64_t instanceId{0};

    void clearMissingPlugin() {
        missingPluginId.clear();
        missingPluginState.clear();
        missingPluginState.shrink_to_fit();
    }
};

/**
 * @brief Mint a process-unique plugin-instance id (#667).
 *
 * Follows the house pattern established for unit ids (#528): a monotonic
 * counter, plus a re-mint guard on load so restored ids can never be handed out
 * a second time (see EffectChain::loadState). Never returns zero, which is the
 * reserved "no instance" value.
 *
 * Non-RT only. Called from slot mutation, which is already main/control-thread
 * only per the EffectChain mutation contract.
 */
uint64_t mintPluginInstanceId();

/**
 * @brief Ensure future mints exceed @p seenId.
 *
 * Called for every id restored by loadState. Without this, a project whose ids
 * were minted in a previous run would collide with ids minted in this one, and
 * two slots could share an identity — which is precisely the ambiguity the id
 * exists to remove.
 */
void reserveMintedPluginInstanceId(uint64_t seenId);

/**
 * @brief Effect chain for insert effects on a mixer channel
 *
 * An EffectChain holds plugin instances in slots. It has kInitialSlots (ten)
 * from construction and grows on demand up to kMaxSlots (V8-S3); a slot past the
 * last occupied one is simply empty. Audio flows through each non-empty slot in
 * sequence. Slots can be bypassed individually and have dry/wet mix controls.
 *
 * Thread Safety — Mutation Contract:
 * - Slot mutation (insertPlugin, removePlugin, movePlugin, swapPlugins, clear,
 *   reset, and the growth they trigger) is NON-RT only. These must never be
 *   called from the audio thread or any thread marked with
 *   ScopedRealtimeAudioThread.
 * - The audio thread does not read this class. It renders from the immutable
 *   EffectChainSnapshot published by every mutation (getSnapshot(), carried in
 *   the AudioGraph). A snapshot's size is the chain's size when it was built, so
 *   growth never changes a snapshot the render thread already holds.
 * - Slot storage never moves: slots are allocated once in a fixed array of
 *   pointers, so a slot address is stable for any thread that holds it and
 *   growth is "allocate, then publish the larger count".
 * - Worker-created plugin instances must be handed back to the main/control
 *   thread before insertion into the chain.
 * - Bypass and dry/wet can be changed from any thread (atomic).
 *
 * Processing Flow:
 * @code
 *   Input -> Slot 0 -> Slot 1 -> ... -> Slot N -> Output
 *            (if not empty/bypassed)
 * @endcode
 *
 * Usage:
 * @code
 *   EffectChain chain;
 *   chain.insertPlugin(0, reverbPlugin);
 *   chain.insertPlugin(1, compressorPlugin);
 *
 *   // In audio callback:
 *   chain.process(buffer, 2, numFrames);
 * @endcode
 */
/// What a project load could not fully apply.
///
/// Two lists, not one, because the two failures need different diagnoses even
/// though they recover the same way (#1014):
///  - missingPlugins: the plugin is not installed on this machine.
///  - unreadableState: the plugin IS installed but rejected its own state blob.
///
/// Neither loses data. In both cases the slot ends up empty and the opaque
/// record is stored exactly as it came off the wire, so the next save re-emits
/// it unchanged and the settings survive until the project is loaded again.
/// They are still separate lists: "install the plugin" and "this plugin could
/// not read its state" are different messages, and a user who is told to install
/// a plugin they already have has been told the wrong thing.
struct LoadReport {
    std::vector<std::string> missingPlugins;
    std::vector<std::string> unreadableState;
};

class EffectChain {
public:
    /// Slots every chain has from construction. This is the fixed ten that
    /// shipped before V8-S3, kept as the floor so a project of ten or fewer
    /// slots loads, saves and draws exactly as it always did.
    static constexpr size_t kInitialSlots = 10;
    /// Safety ceiling, not a design number: a chain grows on demand up to here
    /// (insertPlugin / movePlugin into the next free index). It bounds the
    /// per-block cost of a runaway chain and fits the one-byte slot count of the
    /// saved state.
    static constexpr size_t kMaxSlots = 64;
    /// "No such slot": what lookups return when they find nothing (this was
    /// MAX_SLOTS while the chain had a fixed length).
    static constexpr size_t kNoSlot = std::numeric_limits<size_t>::max();

    // Serialized-state format version (byte 3 of the "NEC" header). Bump when the
    // on-disk layout changes and add a migration branch in loadState() so older
    // chains keep loading. loadState() reads this byte and dispatches on it rather
    // than hard-rejecting anything != the current version.
    //
    // v2 (Automation Identity Contract I4/I5): every occupied slot carries its
    // 8-byte instance id after the hasPlugin flag. v1 payloads (no ids) still
    // load and mint (migration rule).
    static constexpr uint8_t kStateFormatVersion = 2;
    // v3 (V8-S3, dynamic slot count): the v2 layout with a slot count other than
    // ten. Written ONLY when a chain has grown past kInitialSlots, so every
    // project of ten or fewer slots is still saved as v2 and stays loadable by
    // older builds; an older build meeting a v3 payload refuses it cleanly (the
    // unknown-version path) instead of misreading it.
    static constexpr uint8_t kStateFormatVersionLong = 3;

    EffectChain();
    ~EffectChain();

    // Non-copyable
    EffectChain(const EffectChain&) = delete;
    EffectChain& operator=(const EffectChain&) = delete;

    // ==============================
    // Slot Management
    // ==============================

    /**
     * @brief Insert plugin into slot
     *
     * @param slotIndex Slot index (0 to kMaxSlots-1). An index past the current
     *        slotCount() grows the chain to hold it.
     * @param plugin Plugin instance to insert
     * @param preservedInstanceId Identity to restore, or 0 to mint a fresh one.
     *
     * Pass 0 (the default) whenever the slot is genuinely acquiring a new
     * occupant — that is the ordinary case, and a fresh identity is what stops
     * a replacement from inheriting its predecessor's automation.
     *
     * Pass a non-zero id only when re-seating an occupant that already had one
     * and never stopped being the same plugin to the user. Undo of a plugin
     * removal is the case that ships today: RemovePluginCommand hands back the
     * very same instance, so minting there would change the identity of a
     * plugin the user only ever saw disappear and come back. The id is reserved
     * against the mint counter, so restoring an id from outside this process
     * (a loaded project) can never collide with one minted inside it.
     *
     * @return true if inserted successfully
     */
    bool insertPlugin(size_t slotIndex, PluginInstancePtr plugin, uint64_t preservedInstanceId = 0);

    /**
     * @brief Put @p fresh in the place of a crashed plugin, with that plugin's last good settings
     *
     * The slot keeps its identity (so its automation), its bypass and its dry/wet.
     *
     * @param fresh A new, not yet initialized instance of the same plugin
     * @return false, with the crashed plugin left in place, when the slot holds no crashed plugin or @p fresh does not
     *         start or refuses the settings
     */
    bool restartPlugin(size_t slotIndex, PluginInstancePtr fresh);

    /**
     * @brief Remove plugin from slot
     *
     * @param slotIndex Slot index
     * @return The removed plugin, or nullptr if slot was empty
     */
    PluginInstancePtr removePlugin(size_t slotIndex);

    /**
     * @brief Move plugin from one slot to another
     *
     * @param fromSlot Source slot index
     * @param toSlot Destination slot index
     * @return true if move was successful
     */
    bool movePlugin(size_t fromSlot, size_t toSlot);

    /**
     * @brief Swap plugins between two slots
     */
    bool swapPlugins(size_t slot1, size_t slot2);

    /**
     * @brief Get plugin in slot
     * @return Plugin instance or nullptr if empty
     */
    PluginInstancePtr getPlugin(size_t slotIndex) const;

    /**
     * @brief Get slot information
     * @return Pointer to slot, or nullptr if invalid index
     */
    const EffectSlot* getSlot(size_t slotIndex) const;

    /**
     * @brief Check if slot is empty
     */
    bool isSlotEmpty(size_t slotIndex) const;

    /**
     * @brief The permanent identity of whatever occupies @p slotIndex (#667).
     * @return The instance id, or 0 for an out-of-range or unoccupied slot.
     */
    uint64_t getSlotInstanceId(size_t slotIndex) const;

    /**
     * @brief Find the slot currently holding plugin instance @p instanceId (#667).
     *
     * This is the identity→position translation that lets automation address a
     * plugin instance instead of a chain position, mirroring what ChannelSlotMap
     * does for channels. Callers must re-resolve rather than cache the index: the
     * whole point is that the index moves and the id does not.
     *
     * @return The slot index, or kNoSlot if no slot holds that id. Passing 0
     *         always returns kNoSlot — 0 means "no instance", so it must never
     *         match an unoccupied slot's zeroed id.
     */
    size_t findSlotByInstanceId(uint64_t instanceId) const;

    /**
     * @brief Get first empty slot index
     * @return The first unoccupied slot. If every current slot is occupied, the
     *         next index (slotCount()), which insertPlugin grows into. kNoSlot
     *         only when the chain is full at kMaxSlots.
     */
    size_t getFirstEmptySlot() const;

    /**
     * @brief How many slots the chain currently has (>= kInitialSlots).
     *
     * Slots past the last occupied one are empty and cost nothing to process.
     * The count only grows (a removal empties a slot, it never renumbers the
     * others), and is trimmed back toward kInitialSlots only by loadState().
     */
    size_t slotCount() const noexcept { return m_slotCount.load(std::memory_order_acquire); }

    /**
     * @brief Get number of active (non-empty) slots
     */
    size_t getActiveSlotCount() const;

    /**
     * @brief Clear all slots
     */
    void clear();

    /**
     * @brief Reset all plugins in the chain (Panic/Double-Stop)
     *
     * Calls deactivate() then activate() on all plugins to clear internal buffers.
     */
    void reset();

    /// The next block plays every slot as it is set, with no fade or glide left over: what a render starts with.
    void restartBlends();

    // ==============================
    // Bypass Control
    // ==============================

    /**
     * @brief Set bypass state for a slot
     */
    void setSlotBypassed(size_t slotIndex, bool bypassed);

    /**
     * @brief Check if slot is bypassed
     */
    bool isSlotBypassed(size_t slotIndex) const;

    /// What the producer sees and clicks: off by the slot's flag or by the plugin's own bypass.
    bool isSlotOff(size_t slotIndex) const;
    /// Turns the effect off or on. A plugin with a bypass of its own is switched there, so its window, the mixer and Muse
    /// agree; the slot's flag is for the others, and for freezing.
    void switchSlot(size_t slotIndex, bool off);
    /// Songs from before that kept the flag only: hands it to the plugin's own bypass, which its window shows.
    void handOffToOwnBypass(size_t slotIndex);

    /**
     * @brief Check if a slot was automatically bypassed after unsafe non-finite output.
     */
    bool isSlotBypassedByNonFiniteOutput(size_t slotIndex) const;

    /// True when any occupant is currently fault-bypassed (quarantined for non-finite output).
    /// Live playback skips such a slot, but a save/load only carries the user's bypass flag, so
    /// a restored copy would run the plugin again — snapshot renders must fall back instead.
    bool hasFaultBypassedOccupant() const;

    /**
     * @brief Number of times a slot produced non-finite output and was quarantined.
     */
    uint64_t getSlotNonFiniteOutputCount(size_t slotIndex) const;

    /**
     * @brief Bypass entire chain
     */
    void setChainBypassed(bool bypassed);
    bool isChainBypassed() const { return m_chainBypassed.load(); }

    // ==============================
    // Dry/Wet Mix
    // ==============================

    /**
     * @brief Set dry/wet mix for a slot (0.0 = dry, 1.0 = wet)
     */
    void setSlotDryWetMix(size_t slotIndex, float mix);

    /**
     * @brief Get dry/wet mix for a slot
     */
    float getSlotDryWetMix(size_t slotIndex) const;

    // ==============================
    // Audio Processing (RT-safe)
    // ==============================

    /**
     * @brief Prepare for processing
     *
     * Call before audio processing starts. Allocates internal buffers.
     *
     * @param sampleRate Audio sample rate
     * @param maxBlockSize Maximum frames per process() call
     */
    void prepare(double sampleRate, uint32_t maxBlockSize);

    /**
     * @brief Process audio through the effect chain
     *
     * Processes audio in-place through all non-bypassed slots.
     * This method is RT-safe.
     *
     * @param buffer Array of channel buffers (will be modified in-place)
     * @param numChannels Number of channels (typically 2 for stereo)
     * @param numFrames Number of frames to process
     */
    void process(float** buffer, uint32_t numChannels, uint32_t numFrames,
                 const float* const* sidechainInputs = nullptr, uint32_t numSidechainChannels = 0);

    // ==============================
    // State Management
    // ==============================

    /**
     * @brief Save entire chain state
     * @return Binary state data
     */
    std::vector<uint8_t> saveState(const PluginStateCaptureFn* capturer = nullptr) const;

    /// True when the most recent saveState() could not capture some occupant's state (its record
    /// then carries the last-good blob, if any). Lets a caller that cannot tolerate a substituted
    /// state — the FD-104 snapshot render — fall back instead of rendering the wrong sound.
    bool lastSaveStateFailed() const { return m_lastCaptureFailed; }

    /// The running plugins the most recent saveState() could not read, by name. One that had crashed before is not here:
    /// saving again would not read it either.
    const std::vector<std::string>& pluginsNotRead() const { return m_pluginsNotRead; }

    std::vector<PluginInstancePtr> livePluginInstances() const;

    /**
     * @brief Load entire chain state
     *
     * A plugin the manager cannot instantiate does NOT make this fail and does
     * NOT clear the slot. The slot retains the plugin id, bypass, dry/wet and
     * opaque state as a placeholder (#647) so the next saveState() re-emits the
     * record intact. The return value continues to mean "the blob parsed";
     * unavailable plugins are reported through @p outMissingPluginIds.
     *
     * Same-session availability: a placeholder is NOT re-instantiated if the
     * plugin becomes available later in the session — re-inserting a live plugin
     * requires a graph rebuild and RT coordination the loader does not own. The
     * placeholder resolves on the next project load. Inserting a plugin into the
     * slot explicitly (insertPlugin) discards the placeholder, because the slot
     * then genuinely holds what the user put there.
     *
     * @param state State data from saveState()
     * @param manager PluginManager for recreating instances
     * @param outReport Optional; receives what the load could not fully apply.
     *        Not cleared on entry.
     * @return true if the state blob was well-formed
     */
    bool loadState(const std::vector<uint8_t>& state, PluginManager& manager,
                   LoadReport* outReport = nullptr);

    /**
     * @brief Number of slots currently holding a missing-plugin placeholder.
     */
    size_t getMissingPluginCount() const;

    /**
     * @brief Plugin id retained for a slot, or empty if the slot has no placeholder.
     */
    std::string getMissingPluginId(size_t slotIndex) const;

    // ==============================
    // Latency
    // ==============================

    /**
     * @brief Get total chain latency in samples
     *
     * Sum of latencies from all active plugins.
     */
    uint32_t getTotalLatency() const;

    /**
     * @brief Tell the owner when the chain's total latency is not what it last announced.
     *
     * A plugin's own latency can change after it loads: some report it only once they have processed a block (LSP's
     * limiters), others when a setting changes. Slot edits already announce through the latency callback; this covers
     * the rest. The caller is the UI frame, which is also the thread that edits the chain, so the callback runs where
     * the delay compensation is solved. Reads only each plugin's own latency, cheap when nothing changed.
     */
    void refreshLatency();

    // ==============================
    // Snapshot (Pass 2)
    // ==============================

    /**
     * @brief Get the current published snapshot.
     *
     * Returns the snapshot that was built on the last mutation.
     * The snapshot is immutable and safe to read from the audio thread.
     *
     * @return Current immutable snapshot (never nullptr after prepare()).
     */
    std::shared_ptr<const EffectChainSnapshot> getSnapshot() const;

    /**
     * @brief Create a snapshot on-demand (Pass 1 compatibility).
     *
     * This method is kept for Pass 1 compatibility tests.
     * Use getSnapshot() to get the published snapshot after mutations.
     */
    std::shared_ptr<const EffectChainSnapshot> createSnapshot() const;

    void setLatencyChangedCallback(std::function<void()> callback) {
        m_onLatencyChanged = std::move(callback);
    }

private:
    // Slots are heap-allocated once and never move or free until the chain is
    // destroyed, in a FIXED array of pointers that is never reallocated. So a
    // slot's address is stable for any thread that already holds it, and growth
    // is "allocate the next slot, then publish the larger count" with release
    // ordering. (Bypass and dry/wet are documented as settable from any thread;
    // a container that reallocated would break that.)
    std::array<std::unique_ptr<EffectSlot>, kMaxSlots> m_slots;
    std::atomic<size_t> m_slotCount{0};
    EffectSlot& at(size_t i) { return *m_slots[i]; }
    const EffectSlot& at(size_t i) const { return *m_slots[i]; }
    /// Grow to at least @p count slots (non-RT). False if @p count > kMaxSlots.
    bool growTo(size_t count);
    std::atomic<bool> m_chainBypassed{false};
    std::shared_ptr<const EffectChainSnapshot> m_currentSnapshot; // Pass 2: published snapshot

    std::function<void()> m_onLatencyChanged;
    uint32_t m_announcedLatency{0}; ///< the total the owner was last told (refreshLatency compares against it)
    mutable bool m_lastCaptureFailed{false};
    mutable std::vector<std::string> m_pluginsNotRead;
    void announceLatency();

    uint32_t m_maxBlockSize = 0;
    double m_sampleRate = 44100.0;

    // ==============================
    // Snapshot Publication (Pass 2)
    // ==============================

    void publishSnapshot();
    void prepareBlends(); ///< Room for each effect's dry sound, at its present latency
};

/**
 * @brief Immutable snapshot of a single effect chain slot.
 *
 * Used for RT-safe audio processing. The snapshot holds shared_ptr copies
 * so plugin instances stay alive while any snapshot exists.
 */
struct EffectChainSnapshotSlot {
    PluginInstancePtr plugin;                         ///< Plugin instance (copied shared_ptr)
    bool bypassed;                                    ///< Bypass state (copied value)
    float dryWetMix;                                  ///< Dry/wet mix (copied value)
    std::shared_ptr<EffectSlotFaultState> faultState; ///< Shared RT-visible fault state
    /// Permanent identity of this slot's occupant, 0 if unoccupied (#667).
    /// Carried into the snapshot so the render thread can resolve automation by
    /// identity without touching the mutable chain.
    uint64_t instanceId{0};

    bool isEmpty() const { return plugin == nullptr; }
};

/**
 * @brief Immutable snapshot of an entire effect chain.
 *
 * This snapshot is designed to replace raw EffectChain* access in the audio
 * thread. It is built from the mutable EffectChain and published atomically.
 *
 * Pass 1 implementation: snapshot type and builder only.
 * Future passes will add publication and AudioGraph consumption.
 */
class EffectChainSnapshot {
public:
    EffectChainSnapshot() = default;

    /// Copy the chain's current slots. Runs on the control thread; the vector is
    /// allocated here, so the audio thread only ever reads it (V8-S3).
    explicit EffectChainSnapshot(const EffectChain& chain) {
        const size_t count = chain.slotCount();
        m_slots.resize(count);
        for (size_t i = 0; i < count; ++i) {
            const EffectSlot* slot = chain.getSlot(i);
            m_slots[i].plugin = slot->plugin;
            m_slots[i].bypassed = slot->bypassed.load(std::memory_order_acquire);
            m_slots[i].dryWetMix = slot->dryWetMix.load(std::memory_order_acquire);
            m_slots[i].faultState = slot->faultState;
            m_slots[i].instanceId = slot->instanceId;
        }
    }

    /**
     * @brief Find the snapshot slot holding plugin instance @p instanceId (#667).
     *
     * RT-safe: a bounded linear scan with no allocation, the same shape as
     * ChannelSlotMap::getSlotIndex(). Returns EffectChain::kNoSlot when the id is
     * absent, and always for id 0 ("no instance").
     */
    size_t findSlotByInstanceId(uint64_t instanceId) const noexcept {
        if (instanceId == 0) {
            return EffectChain::kNoSlot;
        }
        for (size_t i = 0; i < m_slots.size(); ++i) {
            if (m_slots[i].instanceId == instanceId) {
                return i;
            }
        }
        return EffectChain::kNoSlot;
    }

    size_t slotCount() const noexcept { return m_slots.size(); }

    const EffectChainSnapshotSlot& slot(size_t index) const noexcept {
        return m_slots[index];
    }

    const std::vector<EffectChainSnapshotSlot>& slots() const noexcept {
        return m_slots;
    }

    size_t getActiveSlotCount() const noexcept {
        size_t count = 0;
        for (const auto& slot : m_slots) {
            if (!slot.isEmpty()) {
                ++count;
            }
        }
        return count;
    }

    bool isChainBypassed{false}; // Copied from EffectChain

    /**
     * @brief Process audio through the effect chain snapshot.
     *
     * RT-safe processing using the immutable snapshot.
     * @param buffer Array of channel buffers (will be modified in-place)
     * @param numChannels Number of channels (typically 2 for stereo)
     * @param numFrames Number of frames to process
     * @param sidechainInputs Optional sidechain input channels
     * @param numSidechainChannels Number of sidechain channels
     * @param dryBuffer Unused: each slot now keeps its own dry sound (EffectSlotBlend)
     */
    void process(float** buffer, uint32_t numChannels, uint32_t numFrames,
                 const float* const* sidechainInputs, uint32_t numSidechainChannels,
                 float* dryBuffer) const;

private:
    std::vector<EffectChainSnapshotSlot> m_slots; // immutable after construction
};

} // namespace Audio
} // namespace Aestra

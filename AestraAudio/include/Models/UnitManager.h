#pragma once
#include "../../AestraCore/include/AestraJSON.h"
#include "../Plugin/PluginHost.h"
#include "Models/ArsenalBridgeMode.h"
#include "Models/MusicalRole.h"
#include "Models/PatternSource.h"
#include "Music/ProjectHarmony.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include "AestraAtomicSharedPtr.h"
#include "Core/RealtimeSharedSlot.h"
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Aestra {
namespace Audio {

// Forward declarations
class PatternManager;
using UnitID = uint64_t;
constexpr uint32_t MASTER_MIXER_CHANNEL_ID = 0;

/**
 * @brief Explicit interpretation of current Arsenal route semantics.
 *
 * This enum preserves older Arsenal-to-Timeline ownership metadata. Mixer
 * output routing is stored independently as a stable channel ID.
 */
enum class ArsenalRouteMode : uint8_t {
    PreviewToMaster = 0,
    RoutedToTimelineTrack = 1,
    Draft = 2,
};

/**
 * @brief Map legacy route id semantics to the explicit Arsenal route model.
 *
 * Current behavior mapping:
 * - routeId < 0  -> PreviewToMaster
 * - routeId >= 0 -> RoutedToTimelineTrack
 */
constexpr ArsenalRouteMode arsenalRouteModeFromRouteId(int routeId) noexcept {
    return routeId < 0 ? ArsenalRouteMode::PreviewToMaster : ArsenalRouteMode::RoutedToTimelineTrack;
}

/**
 * @brief Return true when a project-loaded Arsenal plugin may be instantiated automatically.
 *
 * True for every known format: only plugins in the local scanned catalog are looked up, and third-party ones run in the sandbox.
 */
bool shouldRestoreArsenalPluginFromProject(const PluginInfo& plugin) noexcept;

enum class UnitGroup : uint32_t {
    Unknown = 0,
    Synth = 1,
    Drums = 2,
    Audio = 3,
};

enum class UnitType : uint32_t {
    Sampler = 1,
    PitchedSampler = 2,
    Instrument = 3,
    Audio = 4,
};

/**
 * @brief Unit information for audio engine
 */
struct UnitInfo {
    /** @brief Stable unit identifier. */
    UnitID id{0};
    /** @brief Whether the unit is enabled in the realtime engine snapshot. */
    bool enabled{false};
    /**
     * @brief Timeline lane assignment compatibility field.
     *
     * Older projects used this integer as both placement metadata and audio
     * routing. It is retained for compatibility, but mixer output now follows
     * @ref targetMixerChannelId.
     */
    int targetMixerRoute{-1};
    /** @brief Stable mixer destination ID (0 routes directly to Master). */
    uint32_t targetMixerChannelId{MASTER_MIXER_CHANNEL_ID};
    /** @brief True while an older lane-index route awaits project-load migration. */
    bool legacyMixerRoutePending{false};
    /**
     * @brief Explicit route mode field (Phase 2A scaffolding).
     *
     * Compatibility note: this remains aligned with the legacy lane value and
     * does not select mixer output.
     */
    ArsenalRouteMode routeMode{ArsenalRouteMode::PreviewToMaster};
    /** @brief Effective legacy Timeline ownership mode. */
    ArsenalRouteMode getRouteMode() const noexcept { return arsenalRouteModeFromRouteId(targetMixerRoute); }
    /** @brief True when this unit carries a legacy Timeline assignment. */
    bool routesToTimelineTrack() const noexcept { return getRouteMode() == ArsenalRouteMode::RoutedToTimelineTrack; }
    /** @brief True when this unit has no legacy Timeline assignment. */
    bool routesToMasterPreview() const noexcept { return getRouteMode() == ArsenalRouteMode::PreviewToMaster; }
    /**
     * @brief Ownership metadata for Arsenal->Timeline bridge semantics.
     *
     * This field is additive metadata only and does not affect current routing
     * or render/export authority.
     */
    ArsenalBridgeMode bridgeMode{ArsenalBridgeMode::PreviewToMaster};
    /** @brief Explicit in-memory bridge ownership mode value. */
    ArsenalBridgeMode getBridgeMode() const noexcept { return bridgeMode; }
    /** @brief Live plugin instance attached to this unit. */
    std::shared_ptr<IPluginInstance> plugin;
    /** @brief Plugin identifier used to recreate the instance. */
    std::string pluginId;
    /** @brief Serialized plugin state blob. */
    std::vector<uint8_t> pluginState;
    /** @brief The instrument is installed but would not take pluginState: no plugin runs and the state is kept. */
    bool stateRefused{false};
    /** @brief What the running plugin last handed over to a save, and which plugin that was: what a save writes when it
     *  no longer answers (as EffectChain's lastGoodPluginState). Not part of the song. */
    mutable std::vector<uint8_t> lastGoodState;
    mutable std::weak_ptr<IPluginInstance> lastGoodFrom;
    mutable uint64_t lastGoodReading{0}; ///< when it was read (nextPluginReading)

    /** @brief User-facing unit name. */
    std::string name;
    /** @brief Accent color used by Arsenal and related UI. */
    uint32_t color{0x808080}; // Default grey
    /** @brief Linear output gain applied at the unit's mix point (1 = unity). */
    float gain{1.0f};
    /** @brief Whether the unit is muted. */
    bool isMuted{false};
    /** @brief Whether the unit is soloed. */
    bool isSolo{false};
    /** @brief Whether the unit is armed for editing or recording. */
    bool isArmed{false};
    /** @brief Whether the unit is enabled in the UI layer. */
    bool isEnabled{false};
    /** @brief Associated audio clip path for clip-based units. */
    std::string audioClipPath;
    /**
     * @brief Name of the sound set (a library collection) this unit's sound arrows and drawer walk; empty walks the
     * sound's own folder. A reference by name: the set lives in the user's library, not in the project (V81-AR2).
     */
    std::string soundSet;
    /**
     * @brief A folder of sounds (a kit) loaded into this unit with "Browse a folder": its arrows and drawer walk every
     * sound in it, nested folders included. Empty: the sound's own folder. A sound set, when chosen, is walked instead.
     */
    std::string soundFolder;
    /** @brief Cached clip duration for audio-style units. */
    double audioDurationSeconds{0.0};
    /** @brief Lightweight preview waveform bins for Arsenal rendering. */
    std::vector<float> audioPreviewWaveform;
    /** @brief High-level group classification used by the Arsenal UI. */
    UnitGroup group;
    /**
     * @brief What this sound is in the song (MusicalRole.h): the user's choice, else what its name says, else unknown.
     * UI thread only; the audio thread never reads it.
     */
    MusicalRole role;
    /** @brief Unit content type used to select sequencing and editing behavior. */
    UnitType type{UnitType::Sampler};
    /** @brief Default pattern associated with this unit for Piano Roll editing. */
    PatternID defaultPatternId;
    /**
     * @brief The user's "follows key" switch (FD-76); unset = the default for the unit's type.
     *
     * UI thread only. Playback reads the published PlaybackHarmony instead (UnitManager::playbackHarmony).
     */
    std::optional<bool> followsKeyOverride;
    /** @brief Does this unit move with the global transpose and key changes? Drum and audio units do not by default. */
    bool followsKey() const noexcept {
        return followsKeyOverride.value_or(type == UnitType::PitchedSampler || type == UnitType::Instrument);
    }
};

/**
 * @brief What playback needs of the project key (FD-76): the transpose, and the units it applies to.
 *
 * Immutable once published; read from the scheduler thread through UnitManager::playbackHarmony().
 */
struct PlaybackHarmony {
    int transposeSemitones{0};
    std::vector<UnitID> followingUnits; // sorted

    bool follows(UnitID id) const { return std::binary_search(followingUnits.begin(), followingUnits.end(), id); }
    /** @brief Semitones to move this unit's notes by: the transpose, or 0 for a unit that does not follow. */
    int transposeFor(UnitID id) const { return transposeSemitones != 0 && follows(id) ? transposeSemitones : 0; }
    bool operator==(const PlaybackHarmony& o) const {
        return transposeSemitones == o.transposeSemitones && followingUnits == o.followingUnits;
    }
};

/**
 * @brief Lightweight unit state used by the audio-thread snapshot.
 */
struct UnitState {
    /** @brief Integer unit identifier used by the snapshot format. */
    int id;
    /** @brief Whether the unit is active. */
    bool enabled;
    /** @brief Plugin instance used for rendering. */
    std::shared_ptr<IPluginInstance> plugin;
    /**
     * @brief Legacy Timeline ownership metadata retained for compatibility.
     * Mixer rendering uses @ref mixerChannelId.
     */
    int routeId;
    /** @brief Stable mixer destination ID (0 routes directly to Master). */
    uint32_t mixerChannelId{MASTER_MIXER_CHANNEL_ID};
    /** @brief Linear output gain applied at the unit's mix point. */
    float gain{1.0f};
    /** @brief True when the unit is muted (audio thread visibility). */
    bool isMuted{false};
    /** @brief True when the unit is soloed (audio thread visibility). */
    bool isSolo{false};
    /**
     * @brief Explicit route mode snapshot field (Phase 2A scaffolding).
     *
     * Compatibility note: mixer rendering authority is @ref mixerChannelId.
     */
    ArsenalRouteMode routeMode{ArsenalRouteMode::PreviewToMaster};
    /** @brief Effective legacy Timeline ownership mode. */
    ArsenalRouteMode getRouteMode() const noexcept { return arsenalRouteModeFromRouteId(routeId); }
    /** @brief True when this unit currently routes into the Timeline track path. */
    bool routesToTimelineTrack() const noexcept { return getRouteMode() == ArsenalRouteMode::RoutedToTimelineTrack; }
    /** @brief True when this unit currently routes to master preview path. */
    bool routesToMasterPreview() const noexcept { return getRouteMode() == ArsenalRouteMode::PreviewToMaster; }
};

/**
 * @brief Immutable audio-thread snapshot of Arsenal state.
 */
struct AudioArsenalSnapshot {
    /**
     * @brief Ordered list of unit states visible to the audio engine.
     *
     * Live and export rendering consume the same stable mixer destinations.
     */
    std::vector<UnitState> units;
};

/**
 * @brief Unit manager for Arsenal system
 */
/// A sampled sound's first group, from its name: melodic one-shots under Synth, the rest under Drums (#1400).
UnitGroup unitGroupForSample(UnitType type, const std::string& name);

class UnitManager {
public:
    /**
     * @brief Construct an empty unit manager.
     */
    UnitManager() = default;

    /**
     * @brief Build a snapshot of the current unit state for the audio engine.
     * @return Shared immutable snapshot of unit routing and plugin state.
     */
    std::shared_ptr<const AudioArsenalSnapshot> getAudioSnapshot() const;

    /** @brief Audio-thread read of the published snapshot: no lock, no allocation, never the last reference. */
    using AudioSnapshotRead = RealtimeSharedSlot<const AudioArsenalSnapshot>::ReadHandle;
    AudioSnapshotRead readAudioSnapshotRt() const noexcept { return m_realtimeSnapshot.readRealtime(); }

    /**
     * @brief Get a mutable unit by identifier.
     * @param id Unit identifier.
     * @return Pointer to the unit, or nullptr when missing.
     */
    UnitInfo* getUnit(UnitID id);
    /**
     * @brief Get a const unit by identifier.
     * @param id Unit identifier.
     * @return Pointer to the unit, or nullptr when missing.
     */
    const UnitInfo* getUnit(UnitID id) const;

    /**
     * @brief Create a unit with generated defaults.
     * @return Identifier of the created unit.
     */
    UnitID createUnit();
    UnitID createUnit(const std::string& name, UnitType type);
    /**
     * @brief Create a unit with explicit display name and group.
     * @param name User-facing unit name.
     * @param group Initial unit group classification.
     * @return Identifier of the created unit.
     */
    UnitID createUnit(const std::string& name, UnitGroup group = UnitGroup::Unknown);
    /**
     * @brief Duplicate an existing unit, copying its state and pattern.
     * @param sourceId Unit identifier to duplicate.
     * @return Identifier of the new unit, or 0 if the source is missing.
     */
    UnitID duplicateUnit(UnitID sourceId);

    /**
     * @brief Get the number of units in display order.
     * @return Unit count.
     */
    size_t getUnitCount() const { return m_unitOrder.size(); }
    /**
     * @brief Get all unit identifiers in display order.
     * @return Ordered unit identifier list.
     */
    std::vector<UnitID> getAllUnitIDs() const { return m_unitOrder; }
    /**
     * @brief Reorder a unit inside the display list.
     * @param id Unit identifier to move.
     * @param newIndex Destination index inside the unit order.
     */
    void reorderUnit(UnitID id, size_t newIndex);
    /**
     * @brief Remove a unit by identifier.
     * @param id Unit identifier to erase.
     * @return True when a unit was removed.
     */
    bool removeUnit(UnitID id);
    /** @brief Restore a previously removed unit at its original display position. */
    bool restoreUnit(const UnitInfo& info, size_t index);
    /**
     * @brief Remove every unit from the manager.
     */
    void clear();

    /** @brief Set the display name for a unit. */
    void setUnitName(UnitID id, const std::string& name);
    /** @brief Set muted state for a unit. */
    void setUnitMute(UnitID id, bool muted);
    /** @brief Set solo state for a unit. A change made here is no longer the piano roll's solo (soloSession). */
    void setUnitSolo(UnitID id, bool solo);
    /** @brief The solo the piano roll made: kept beside the solo flags so undo, redo and the Arsenal keep them true to each other. */
    struct SoloSession {
        UnitID unit{0};       ///< the unit it soloed (0 = none)
        bool wasMuted{false}; ///< it was muted before, and is again when its solo ends
        bool follows{false};  ///< the solo goes along to the next unit shown
    };
    const SoloSession& soloSession() const { return m_soloSession; }
    void setSoloSession(const SoloSession& session) { m_soloSession = session; }
    /** @brief Set armed state for a unit. */
    void setUnitArmed(UnitID id, bool armed);
    /** @brief Set enabled state for a unit. */
    void setUnitEnabled(UnitID id, bool enabled);
    /** @brief Route a unit to a stable mixer channel ID (0 means Master). */
    void setUnitMixerChannel(UnitID id, uint32_t channelId);
    /** @brief Return the unit's stable mixer destination ID (0 means Master). */
    uint32_t getUnitMixerChannel(UnitID id) const;
    /** @brief Resolve lane-index routes from projects saved before stable mixer IDs existed. */
    void migrateLegacyMixerRoutes(const std::vector<uint32_t>& mixerChannelIds);
    /** @brief Reset units targeting a mixer channel that is being removed. */
    bool resetMixerChannel(uint32_t channelId);
    /** @brief Retain a legacy Timeline lane assignment for ownership compatibility. */
    void assignUnitToTimelineLane(UnitID id, int laneIndex);
    /** @brief Clear legacy Timeline ownership metadata without changing mixer output. */
    void clearUnitTimelineLane(UnitID id);
    /** @brief Get the current Timeline lane assignment, or -1 when none. */
    int getUnitTimelineLane(UnitID id) const;
    /** @brief Attach an audio clip path to a unit. */
    void setUnitAudioClip(UnitID id, const std::string& path);
    /** @brief Point a unit's sound arrows and drawer at a sound set (empty: its own folder). */
    void setUnitSoundSet(UnitID id, const std::string& setName);
    /** @brief Point a unit's sound arrows and drawer at a kit folder, nested folders included (empty: its own folder). */
    void setUnitSoundFolder(UnitID id, const std::string& folder);
    /** @brief Set the unit's linear output gain (published to the audio snapshot). */
    void setUnitGain(UnitID id, float gain);
    /** @brief Publish a pre-decoded audio clip to a unit without doing file I/O on the caller. */
    bool setUnitAudioClipFromDecoded(UnitID id, const std::string& path, std::vector<float> decodedData,
                                     uint32_t sampleRate, uint32_t numChannels, std::vector<float> previewWaveform,
                                     double durationSeconds);
    /** @brief Set the UI accent color for a unit. */
    void setUnitColor(UnitID id, uint32_t color);
    /// Where a new unit's colour comes from (given how many units exist); unset keeps the grey default.
    void setDefaultColorProvider(std::function<uint32_t(size_t)> provider) { m_defaultColor = std::move(provider); }
    /** @brief Set the unit group classification. */
    void setUnitGroup(UnitID id, UnitGroup group);
    /**
     * @brief Set the unit's role as the user's choice (confirmed: it outranks every name). Passing an unknown role
     * clears the choice and the role goes back to whatever the name says.
     */
    void setUnitRole(UnitID id, const MusicalRole& role);
    /** @brief The unit's role, or an unknown role for an unknown unit. */
    MusicalRole unitRole(UnitID id) const;
    /** @brief Set the unit content type and keep its group classification aligned. */
    bool setUnitType(UnitID id, UnitType type);
    /** @brief Get the current content type for a unit. */
    UnitType getUnitType(UnitID id) const;

    /** @brief The project key and global transpose (FD-76). UI thread. */
    const ProjectHarmony& harmony() const noexcept { return m_harmony; }
    /** @brief Set the project key and global transpose; the transpose is brought into range. Heard on the next refill. */
    void setHarmony(ProjectHarmony harmony);
    /** @brief Set a unit's "follows key" switch; std::nullopt returns it to the default for its type. */
    void setUnitFollowsKey(UnitID id, std::optional<bool> follows);
    /** @brief The transpose and the units that follow it, for playback. Any non-realtime thread. Never null. */
    std::shared_ptr<const PlaybackHarmony> playbackHarmony() const { return m_playbackHarmony.load(); }

    /**
     * @brief Attach a plugin instance to a unit.
     * @param id Unit identifier to update.
     * @param pluginId Plugin identifier string.
     * @param plugin Plugin instance to attach.
     */
    void attachPlugin(UnitID id, const std::string& pluginId, std::shared_ptr<IPluginInstance> plugin);
    /** @brief Put @p fresh (a new, initialized instance of the same plugin) in the place of a unit's crashed plugin, with that
     *  plugin's last good settings. @return false, with nothing changed, when the plugin has not crashed or @p fresh refuses them. */
    bool restartPlugin(UnitID id, std::shared_ptr<IPluginInstance> fresh);
    /** @brief Replace the serialized plugin state blob for a unit. */
    void setUnitPluginState(UnitID id, const std::vector<uint8_t>& state);
    /** @brief Capture the current plugin state back into the unit model. */
    void captureUnitPluginState(UnitID id);
    /** @brief Get the plugin instance attached to a unit. */
    std::shared_ptr<IPluginInstance> getUnitPlugin(UnitID id) const;
    /** @brief Get the plugin identifier attached to a unit. */
    std::string getUnitPluginId(UnitID id) const;
    /** @brief Get the MIDI note that plays a unit's sample untransposed (60 fallback). */
    int getUnitRootMidiNote(UnitID id) const;

    /** @brief Serialize the manager to JSON. */
    JSON saveToJSON(const PluginStateCaptureFn* capturer = nullptr) const;

    /// True when the most recent saveToJSON() could not capture some unit plugin's state.
    /// Ordinary saves keep their previous behaviour (the retained blob is written instead);
    /// the FD-104 snapshot gate treats this as snapshot failure and renders in-app.
    bool lastCaptureFailed() const { return m_lastCaptureFailed; }

    /// The running plugins the most recent saveToJSON() could not read, by name (see EffectChain::pluginsNotRead).
    const std::vector<std::string>& pluginsNotRead() const { return m_pluginsNotRead; }

    std::vector<PluginInstancePtr> livePluginInstances() const;
    /** @brief Restore unit state from JSON. */
    void loadFromJSON(const JSON& json);
    /**
     * @brief Units that name an instrument and have none attached: it is not installed here, or could not be created.
     *
     * Such a unit plays nothing. A crashed instance is still attached (a restart replaces it), so it is not listed.
     * @return {plugin id, unit name} for each, in unit order (#1332).
     */
    std::vector<std::pair<std::string, std::string>> instrumentsNotRestored() const;

    /**
     * @brief Units whose instrument is installed but refused the song's settings for it.
     *
     * Such a unit plays nothing and keeps the settings as they came, as an insert does (#1014).
     * @return {plugin id, unit name} for each, in unit order.
     */
    std::vector<std::pair<std::string, std::string>> instrumentsThatRefusedTheirState() const;

    /** @brief Set the PatternManager used for auto-creating patterns per unit. */
    void setPatternManager(PatternManager* pm) { m_patternManager = pm; }
    PatternManager* getPatternManager() const { return m_patternManager; }

    /**
     * @brief Publish the current Arsenal state as an immutable snapshot.
     *
     * Call from the main/control thread whenever Arsenal state changes
     * (unit created/destroyed, route changed, plugin attached, mute/solo/enabled changed).
     * The audio thread reads it through readAudioSnapshotRt() (lock-free pin, nothing freed on the
     * audio thread). getAudioSnapshot() is for control threads: it goes through AtomicSharedPtr, which
     * is not guaranteed lock-free, and it reports a real-time misuse if the audio thread calls it.
     */
    void publishSnapshot();

private:
    UnitID nextId{1};
    std::unordered_map<UnitID, UnitInfo> m_units;
    std::vector<UnitID> m_unitOrder;
    SoloSession m_soloSession; // not saved: a project opens with no solo of the piano roll's
    mutable bool m_lastCaptureFailed{false};
    mutable std::vector<std::string> m_pluginsNotRead;
    std::function<uint32_t(size_t)> m_defaultColor;
    std::atomic<double> m_sampleRate{48000.0};
    std::atomic<uint32_t> m_blockSize{512};
    PatternManager* m_patternManager{nullptr};
    ProjectHarmony m_harmony; // UI thread
    // Republished by publishSnapshot(), so it follows unit adds, removes and type changes too.
    mutable AtomicSharedPtr<const PlaybackHarmony> m_playbackHarmony{std::make_shared<const PlaybackHarmony>()};

    /**
     * @brief Published immutable snapshot for the audio thread.
     *
     * Updated by publishSnapshot() on the control thread; read by control threads via getAudioSnapshot().
     * The audio thread uses m_realtimeSnapshot below. Release semantics on store ensure a reader never
     * sees a partial snapshot.
     */
    mutable AtomicSharedPtr<AudioArsenalSnapshot> m_publishedSnapshot{std::make_shared<AudioArsenalSnapshot>()};
    // The same snapshot for the audio thread (readAudioSnapshotRt). AtomicSharedPtr::load
    // takes a pooled mutex in this C++17 build, which the audio thread must not.
    RealtimeSharedSlot<const AudioArsenalSnapshot> m_realtimeSnapshot{std::make_shared<const AudioArsenalSnapshot>()};

public:
    /// The rate and largest block every instrument is set up for: the ones here now, and the ones added, copied or loaded
    /// later. Not while audio is running: it sets up each plugin again.
    void preparePlugins(double sampleRate, uint32_t maxBlockSize);
    double sampleRate() const { return m_sampleRate.load(std::memory_order_relaxed); }
    uint32_t blockSize() const { return m_blockSize.load(std::memory_order_relaxed); }
    void setSampleRate(double rate) { m_sampleRate.store(rate, std::memory_order_relaxed); }
    void setBlockSize(uint32_t size) { m_blockSize.store(size, std::memory_order_relaxed); }
};

} // namespace Audio
} // namespace Aestra

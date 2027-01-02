#pragma once
#include "PatternSource.h"

#include <algorithm>
#include <limits>
#include <memory>
#include <unordered_map>
#include <vector>

namespace Aestra {
namespace Audio {

/**
 * @brief Simple in-memory pattern manager
 */
class PatternManager {
public:
    /**
     * @brief Construct an empty in-memory pattern store.
     */
    PatternManager() = default;

    /**
     * @brief Get a pattern by ID (returns nullptr if not found)
     */
    PatternSource* getPattern(PatternID id) {
        auto it = m_patterns.find(id.value);
        if (it != m_patterns.end()) {
            return it->second.get();
        }
        return nullptr;
    }

    const PatternSource* getPattern(PatternID id) const {
        auto it = m_patterns.find(id.value);
        if (it != m_patterns.end()) {
            return it->second.get();
        }
        return nullptr;
    }

    /**
     * @brief Create a new pattern and return its ID
     * @return Identifier of the created empty pattern.
     */
    PatternID createPattern() {
        PatternID id{nextId++};
        m_patterns[id.value] = std::make_unique<PatternSource>();
        m_patterns[id.value]->id = id;
        return id;
    }

    /**
     * @brief Create an audio pattern
     * @param name Pattern display name.
     * @param lengthBeats Pattern duration in beats.
     * @param payload Audio pattern payload.
     * @return Identifier of the created audio pattern.
     */
    PatternID createAudioPattern(const std::string& name, double lengthBeats, const AudioSlicePayload& payload) {
        return createAudioPatternWithId(PatternID{}, name, lengthBeats, payload);
    }

    /**
     * @brief Create an audio pattern restoring a serialized identity (#446).
     *
     * When @p requestedId is valid and unused it becomes the pattern's ID and
     * the mint counter advances past it; otherwise a fresh ID is minted.
     * @param requestedId Serialized pattern ID to restore (invalid = mint).
     * @param name Pattern display name.
     * @param lengthBeats Pattern duration in beats.
     * @param payload Audio pattern payload.
     * @return Identifier of the created audio pattern.
     */
    PatternID createAudioPatternWithId(PatternID requestedId, const std::string& name, double lengthBeats,
                                       const AudioSlicePayload& payload) {
        const PatternID id = claimId(requestedId);
        auto pattern = std::make_unique<PatternSource>();
        pattern->id = id;
        pattern->name = name;
        pattern->lengthBeats = lengthBeats;
        pattern->type = PatternSource::Type::Audio;
        pattern->payload = payload;
        m_patterns[id.value] = std::move(pattern);
        return id;
    }

    /**
     * @brief Create a MIDI pattern
     * @param name Pattern display name.
     * @param lengthBeats Pattern duration in beats.
     * @param payload MIDI pattern payload.
     * @return Identifier of the created MIDI pattern.
     */
    PatternID createMidiPattern(const std::string& name, double lengthBeats, const MidiPayload& payload) {
        return createMidiPatternWithId(PatternID{}, name, lengthBeats, payload);
    }

    /**
     * @brief Create a MIDI pattern restoring a serialized identity (#446).
     *
     * When @p requestedId is valid and unused it becomes the pattern's ID and
     * the mint counter advances past it; otherwise a fresh ID is minted.
     * @param requestedId Serialized pattern ID to restore (invalid = mint).
     * @param name Pattern display name.
     * @param lengthBeats Pattern duration in beats.
     * @param payload MIDI pattern payload.
     * @return Identifier of the created MIDI pattern.
     */
    PatternID createMidiPatternWithId(PatternID requestedId, const std::string& name, double lengthBeats,
                                      const MidiPayload& payload) {
        const PatternID id = claimId(requestedId);
        auto pattern = std::make_unique<PatternSource>();
        pattern->id = id;
        pattern->name = name;
        pattern->lengthBeats = lengthBeats;
        pattern->type = PatternSource::Type::Midi;
        pattern->payload = payload;
        m_patterns[id.value] = std::move(pattern);
        return id;
    }

    /**
     * @brief Clone an existing pattern and return the new ID
     * @param sourceId Pattern identifier to duplicate.
     * @return Identifier of the cloned pattern, or an invalid ID if the source is missing.
     */
    PatternID clonePattern(PatternID sourceId) {
        auto* src = getPattern(sourceId);
        if (!src) return PatternID{};
        PatternID id{nextId++};
        auto pattern = std::make_unique<PatternSource>(*src);
        pattern->id = id;
        pattern->copiedFrom = sourceId;
        m_patterns[id.value] = std::move(pattern);
        return id;
    }

    /**
     * @brief Put back a pattern that was removed, under its own ID when that ID is free.
     *
     * Undo/redo uses this to bring a pattern back exactly as it was, so later
     * history entries that name it by ID still find it.
     * @param snapshot Copy of the pattern taken before it was removed.
     * @return Identifier the pattern now has.
     */
    PatternID restorePattern(const PatternSource& snapshot) {
        const PatternID id = claimId(snapshot.id);
        auto pattern = std::make_unique<PatternSource>(snapshot);
        pattern->id = id;
        m_patterns[id.value] = std::move(pattern);
        return id;
    }

    /** Route an audio pattern to a stable mixer channel ID (0 means Master). */
    bool setPatternMixerChannel(PatternID id, uint32_t channelId) {
        auto* pattern = getPattern(id);
        if (!pattern || !pattern->isAudio()) {
            return false;
        }
        pattern->setMixerChannelId(channelId);
        pattern->legacyMixerRoutePending = false;
        return true;
    }

    /** Reset audio patterns that target a mixer channel being removed. */
    bool resetMixerChannel(uint32_t channelId) {
        bool changed = false;
        for (auto& [id, pattern] : m_patterns) {
            (void)id;
            if (pattern && pattern->isAudio() && pattern->getMixerChannelId() == channelId) {
                pattern->setMixerChannelId(0);
                pattern->legacyMixerRoutePending = false;
                changed = true;
            }
        }
        return changed;
    }

    /** Resolve missing/invalid audio-pattern destinations after project channels load. */
    void validateMixerChannels(const std::vector<uint32_t>& mixerChannelIds) {
        for (auto& [id, pattern] : m_patterns) {
            (void)id;
            if (!pattern || !pattern->isAudio()) {
                continue;
            }
            const uint32_t channelId = pattern->getMixerChannelId();
            if (pattern->legacyMixerRoutePending ||
                (channelId != 0 &&
                 std::find(mixerChannelIds.begin(), mixerChannelIds.end(), channelId) == mixerChannelIds.end())) {
                pattern->setMixerChannelId(0);
            }
            pattern->legacyMixerRoutePending = false;
        }
    }

    /// Visit every pattern (read-only), in no particular order.
    template <class Fn> void forEachPattern(Fn&& fn) const {
        for (const auto& [key, pattern] : m_patterns) {
            (void)key;
            if (pattern) fn(*pattern);
        }
    }

    /// Add a copy of a pattern from another project under a fresh id, which is returned.
    PatternID adoptPattern(const PatternSource& source) {
        PatternID id{nextId++};
        auto pattern = std::make_unique<PatternSource>(source);
        pattern->id = id;
        pattern->splitFrom = PatternID{};
        pattern->copiedFrom = PatternID{}; // an id of the other project names nothing here
        m_patterns[id.value] = std::move(pattern);
        return id;
    }

    /**
     * @brief Remove a pattern by ID
     * @param id Pattern identifier to erase.
     */
    void removePattern(PatternID id) {
        m_patterns.erase(id.value);
    }

    /**
     * @brief Detach a pattern while preserving its identity and state for undo.
     * @param id Pattern identifier to detach.
     * @return Ownership of the pattern, or nullptr when it was not found.
     */
    std::unique_ptr<PatternSource> detachPattern(PatternID id) {
        const auto it = m_patterns.find(id.value);
        if (it == m_patterns.end()) {
            return nullptr;
        }
        auto pattern = std::move(it->second);
        m_patterns.erase(it);
        return pattern;
    }

    /**
     * @brief Mint an unused pattern ID without creating a pattern.
     *
     * For restoring a detached pattern whose old identity was taken in the meantime:
     * keep the pattern object (and everything it carries) and give it a fresh ID.
     * @return An ID no pattern currently uses.
     */
    PatternID mintId() { return PatternID{nextId++}; }

    /**
     * @brief Reinsert a detached pattern with the same stable identity.
     * @param pattern Detached pattern ownership; retained by the caller on failure.
     * @return True when the pattern was restored.
     */
    bool reinsertPattern(std::unique_ptr<PatternSource>& pattern) {
        if (!pattern || !pattern->id.isValid() || getPattern(pattern->id)) {
            return false;
        }
        const uint64_t id = pattern->id.value;
        m_patterns[id] = std::move(pattern);
        nextId = std::max(nextId, id + 1);
        return true;
    }

    /**
     * @brief Get or create a pattern
     * @param id Pattern identifier to look up or create.
     * @return Pointer to the requested pattern.
     */
    PatternSource* getOrCreatePattern(PatternID id) {
        auto& ptr = m_patterns[id.value];
        if (!ptr) {
            ptr = std::make_unique<PatternSource>();
            ptr->id = id;
        }
        return ptr.get();
    }

    /**
     * @brief Get all patterns
     * @return Shared-pointer view of all stored patterns.
     */
    std::vector<std::shared_ptr<PatternSource>> getAllPatterns() const {
        std::vector<std::shared_ptr<PatternSource>> result;
        result.reserve(m_patterns.size());
        for (const auto& [id, ptr] : m_patterns) {
            // Note: This creates shared_ptr from unique_ptr - not ideal but works for shim
            result.push_back(std::shared_ptr<PatternSource>(ptr.get(), [](PatternSource*) {}));
        }
        return result;
    }

    /**
     * @brief Apply a mutation lambda to an existing pattern.
     *
     * A pattern that is gone (deleted outside the undo history, say from the
     * Pattern Browser) is left gone: creating it here minted a payload-less
     * "ghost" that made every later save throw (QA-001).
     * @tparam PatchFn Callable that mutates a PatternSource.
     * @param id Pattern identifier to mutate.
     * @param fn Mutation function invoked with the target pattern.
     * @return true if the pattern existed and was patched.
     */
    template <typename PatchFn> bool applyPatch(PatternID id, PatchFn&& fn) {
        auto* pattern = getPattern(id);
        if (!pattern)
            return false;
        fn(*pattern);
        return true;
    }

    /**
     * @brief Clear all stored patterns and reset ID allocation.
     */
    void clear() {
        m_patterns.clear();
        nextId = 1;
    }

private:
    /**
     * @brief Resolve the ID a new pattern should use.
     *
     * Valid + unused requested IDs are restored verbatim and the mint counter
     * jumps past them so later mints can never collide with restored IDs.
     * UINT64_MAX is never restored: bumping the counter past it would wrap
     * to zero and poison every later mint.
     */
    PatternID claimId(PatternID requestedId) {
        if (requestedId.isValid() && requestedId.value != std::numeric_limits<uint64_t>::max()
            && m_patterns.find(requestedId.value) == m_patterns.end()) {
            if (requestedId.value >= nextId) {
                nextId = requestedId.value + 1;
            }
            return requestedId;
        }
        return PatternID{nextId++};
    }

    uint64_t nextId{1};
    std::unordered_map<uint64_t, std::unique_ptr<PatternSource>> m_patterns;
};

} // namespace Audio
} // namespace Aestra

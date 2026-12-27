// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Commands/AssignUnitToFirstFreeMixerChannelCommand.h"
#include "Commands/CommandTransaction.h"
#include "Commands/ICommand.h"
#include "Models/TrackManager.h"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Aestra {
namespace Audio {

/**
 * @brief Duplicate an Arsenal unit as one reversible step (#1435).
 *
 * The first execute copies the unit through UnitManager::duplicateUnit (state, sample, plugin and an empty default
 * pattern). Undo takes the copy out, with its default pattern unless the timeline already uses it; redo puts back the
 * same copy (same id, same pattern id, same place in the rack), so anything that remembered the id still finds it.
 */
class DuplicateUnitCommand final : public ICommand {
public:
    DuplicateUnitCommand(TrackManager& manager, UnitID sourceId) : m_manager(manager), m_sourceId(sourceId) {}

    void execute() override {
        if (m_executed)
            return;
        auto& units = m_manager.getUnitManager();
        if (m_copy.has_value()) {
            if (!units.restoreUnit(*m_copy, m_orderIndex))
                return;
            if (m_detachedPattern && !m_manager.getPatternManager().reinsertPattern(m_detachedPattern)) {
                units.removeUnit(m_copy->id);
                return;
            }
            m_copyId = m_copy->id;
        } else {
            m_copyId = units.duplicateUnit(m_sourceId);
            if (m_copyId == 0)
                return;
        }
        m_manager.markModified();
        m_executed = true;
    }

    void undo() override {
        if (!m_executed)
            return;
        auto& units = m_manager.getUnitManager();
        const auto* unit = units.getUnit(m_copyId);
        if (!unit)
            return;
        m_copy = *unit; // as it is now: whatever later steps changed has already been undone
        const auto ids = units.getAllUnitIDs();
        const auto it = std::find(ids.begin(), ids.end(), m_copyId);
        if (it != ids.end())
            m_orderIndex = static_cast<size_t>(std::distance(ids.begin(), it));

        auto& patterns = m_manager.getPatternManager();
        if (m_copy->defaultPatternId.isValid() &&
            !m_manager.getPlaylistModel().isPatternUsed(m_copy->defaultPatternId)) {
            m_detachedPattern = patterns.detachPattern(m_copy->defaultPatternId);
        }
        if (!units.removeUnit(m_copyId)) {
            if (m_detachedPattern)
                patterns.reinsertPattern(m_detachedPattern);
            return;
        }
        m_manager.markModified();
        m_executed = false;
    }

    void redo() override { execute(); }

    std::string getName() const override { return "Duplicate Arsenal Unit"; }
    size_t getSizeInBytes() const override { return sizeof(*this); }
    bool changesProjectState() const override { return true; }
    bool isUndoable() const override { return m_executed; }
    UnitID getCopyId() const { return m_executed ? m_copyId : UnitID{0}; }

private:
    TrackManager& m_manager;
    UnitID m_sourceId{0};
    UnitID m_copyId{0};
    size_t m_orderIndex{0};
    std::optional<UnitInfo> m_copy;
    std::unique_ptr<PatternSource> m_detachedPattern;
    bool m_executed{false};
};

/**
 * @brief Give @p copy the notes @p source has, in every pattern: wherever the source plays, the copy plays.
 *
 * Undo takes the copy's notes out again. Steps recorded after this one have been undone by then, so they are these notes.
 */
class CopyUnitNotesCommand final : public ICommand {
public:
    CopyUnitNotesCommand(TrackManager& manager, UnitID source, UnitID copy)
        : m_manager(manager), m_source(source), m_copy(copy) {}

    void execute() override {
        if (m_executed) return;
        m_patterns.clear();
        auto& patterns = m_manager.getPatternManager();
        for (const auto& pattern : patterns.getAllPatterns()) {
            if (!pattern || !pattern->isMidi()) continue;
            std::vector<MidiNote> copies;
            for (const auto& note : std::get<MidiPayload>(pattern->payload).notes) {
                if (note.unitId != m_source) continue;
                copies.push_back(note);
                copies.back().unitId = m_copy;
            }
            if (copies.empty()) continue;
            m_patterns.push_back(pattern->id);
            patterns.applyPatch(pattern->id, [&copies](PatternSource& target) {
                auto& notes = std::get<MidiPayload>(target.payload).notes;
                notes.insert(notes.end(), copies.begin(), copies.end());
            });
        }
        if (m_patterns.empty()) return;
        m_manager.markModified();
        m_executed = true;
    }

    void undo() override {
        if (!m_executed) return;
        for (const PatternID id : m_patterns) {
            m_manager.getPatternManager().applyPatch(id, [this](PatternSource& pattern) {
                if (!pattern.isMidi()) return;
                auto& notes = std::get<MidiPayload>(pattern.payload).notes;
                notes.erase(std::remove_if(notes.begin(), notes.end(), [this](const MidiNote& n) { return n.unitId == m_copy; }),
                            notes.end());
            });
        }
        m_manager.markModified();
        m_executed = false;
    }

    void redo() override { execute(); }

    std::string getName() const override { return "Copy Unit Notes"; }
    size_t getSizeInBytes() const override { return sizeof(*this) + m_patterns.size() * sizeof(PatternID); }
    bool changesProjectState() const override { return true; }
    bool isUndoable() const override { return m_executed; }

private:
    TrackManager& m_manager;
    UnitID m_source{0};
    UnitID m_copy{0};
    std::vector<PatternID> m_patterns;
    bool m_executed{false};
};

/** What duplicateUnitsAsOneStep made: the step to record (null when nothing was copied) and the copies, in order. */
struct DuplicatedUnits {
    std::shared_ptr<CommandTransaction> step;
    std::vector<UnitID> copies;
};

/**
 * @brief Duplicate @p sources and give each copy its own mixer channel, as one undo step. @p withNotes copies the notes too.
 *
 * Runs the edits now and returns an executed transaction for the caller to record with
 * CommandHistory::pushExecuted. A copy whose channel can't be assigned keeps the route it copied, as before.
 */
inline DuplicatedUnits duplicateUnitsAsOneStep(TrackManager& manager, const std::vector<UnitID>& sources,
                                               bool withNotes = false) {
    DuplicatedUnits result;
    auto transaction = std::make_shared<CommandTransaction>("Duplicate Arsenal Unit(s)");
    for (const UnitID source : sources) {
        auto duplicate = std::make_shared<DuplicateUnitCommand>(manager, source);
        duplicate->execute();
        if (!duplicate->isUndoable())
            continue;
        transaction->add(duplicate);
        const UnitID copy = duplicate->getCopyId();
        if (const auto* unit = manager.getUnitManager().getUnit(copy)) {
            auto route = std::make_shared<AssignUnitToFirstFreeMixerChannelCommand>(
                manager, copy, unit->name.empty() ? "Mixer Channel" : unit->name, unit->color);
            route->execute();
            if (route->isUndoable())
                transaction->add(route);
        }
        if (withNotes) {
            auto notes = std::make_shared<CopyUnitNotesCommand>(manager, source, copy);
            notes->execute();
            if (notes->isUndoable())
                transaction->add(notes);
        }
        result.copies.push_back(copy);
    }
    if (result.copies.empty())
        return result;
    transaction->markExecuted();
    result.step = transaction;
    return result;
}

} // namespace Audio
} // namespace Aestra

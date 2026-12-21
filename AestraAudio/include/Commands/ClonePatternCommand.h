// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Commands/ICommand.h"
#include "Models/PatternManager.h"

#include <memory>
#include <stdexcept>
#include <string>

namespace Aestra {
namespace Audio {

/**
 * @brief Command to clone a pattern (undoable)
 *
 * Undo removes the clone. Like AddChannelCommand, redo after undo mints a
 * fresh pattern id. getClonedPatternId() is valid after execute().
 */
class ClonePatternCommand : public ICommand {
public:
    ClonePatternCommand(PatternManager& patternManager, PatternID sourceId)
        : m_patternManager(patternManager), m_sourceId(sourceId) {}

    void execute() override {
        if (m_executed) return;
        if (m_snapshot) {
            // Re-executed after an undo (a transaction's redo calls execute, not
            // redo): bring back the same pattern under the same ID.
            m_clonedId = m_patternManager.restorePattern(*m_snapshot);
            m_snapshot.reset();
            m_executed = true;
            return;
        }
        m_clonedId = m_patternManager.clonePattern(m_sourceId);
        if (!m_clonedId.isValid()) {
            // Loud, not silent: a failed clone must never be recorded as an
            // executed command or reported as success.
            throw std::runtime_error("failed to clone pattern " +
                                     std::to_string(m_sourceId.value));
        }
        m_executed = true;
    }

    void undo() override {
        if (!m_executed) return;
        // Keep the clone as it is now, so redo brings back the same pattern under
        // the same ID. Minting a fresh one left later history entries (a note edit
        // on the clone) pointing at an ID that no longer existed (QA-001).
        if (const PatternSource* clone = m_patternManager.getPattern(m_clonedId)) {
            m_snapshot = std::make_unique<PatternSource>(*clone);
        }
        m_patternManager.removePattern(m_clonedId);
        m_executed = false;
    }

    void redo() override {
        if (m_executed) return;
        execute();
    }

    std::string getName() const override { return "Clone Pattern"; }
    size_t getSizeInBytes() const override { return sizeof(*this) + (m_snapshot ? sizeof(PatternSource) : 0); }
    bool changesProjectState() const override { return true; }

    PatternID getClonedPatternId() const { return m_clonedId; }

private:
    PatternManager& m_patternManager;
    PatternID m_sourceId;
    PatternID m_clonedId;
    std::unique_ptr<PatternSource> m_snapshot;
    bool m_executed = false;
};

} // namespace Audio
} // namespace Aestra

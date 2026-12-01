// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Commands/ICommand.h"
#include "Models/UnitManager.h"

#include <string>

namespace Aestra {
namespace Audio {

/**
 * @brief Command to toggle a unit's mute state (undoable)
 */
class SetUnitMuteCommand : public ICommand {
public:
    SetUnitMuteCommand(UnitManager& unitManager, UnitID unitId, bool muted)
        : m_unitManager(unitManager), m_unitId(unitId), m_muted(muted) {}

    void execute() override {
        if (m_executed) return;
        const UnitInfo* unit = m_unitManager.getUnit(m_unitId);
        if (!unit) return;
        m_previousMuted = unit->isMuted;
        m_unitManager.setUnitMute(m_unitId, m_muted);
        m_executed = true;
    }

    void undo() override {
        if (!m_executed) return;
        m_unitManager.setUnitMute(m_unitId, m_previousMuted);
        m_executed = false;
    }

    void redo() override {
        if (m_executed) return;
        execute();
    }

    std::string getName() const override { return m_muted ? "Mute Unit" : "Unmute Unit"; }
    size_t getSizeInBytes() const override { return sizeof(*this); }
    bool changesProjectState() const override { return true; }

private:
    UnitManager& m_unitManager;
    UnitID m_unitId;
    bool m_muted;
    bool m_previousMuted = false;
    bool m_executed = false;
};

} // namespace Audio
} // namespace Aestra
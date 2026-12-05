// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Commands/ICommand.h"
#include "Models/UnitManager.h"

#include <string>

namespace Aestra {
namespace Audio {

/**
 * @brief Command to toggle a unit's solo state (undoable)
 */
class SetUnitSoloCommand : public ICommand {
public:
    SetUnitSoloCommand(UnitManager& unitManager, UnitID unitId, bool soloed)
        : m_unitManager(unitManager), m_unitId(unitId), m_soloed(soloed) {}

    void execute() override {
        if (m_executed) return;
        const UnitInfo* unit = m_unitManager.getUnit(m_unitId);
        if (!unit) return;
        m_previousSoloed = unit->isSolo;
        m_unitManager.setUnitSolo(m_unitId, m_soloed);
        m_executed = true;
    }

    void undo() override {
        if (!m_executed) return;
        m_unitManager.setUnitSolo(m_unitId, m_previousSoloed);
        m_executed = false;
    }

    void redo() override {
        if (m_executed) return;
        execute();
    }

    std::string getName() const override { return m_soloed ? "Solo Unit" : "Unsolo Unit"; }
    size_t getSizeInBytes() const override { return sizeof(*this); }
    bool changesProjectState() const override { return true; }

private:
    UnitManager& m_unitManager;
    UnitID m_unitId;
    bool m_soloed;
    bool m_previousSoloed = false;
    bool m_executed = false;
};

} // namespace Audio
} // namespace Aestra
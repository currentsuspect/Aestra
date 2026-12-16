// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Commands/ICommand.h"
#include "Commands/RenameCommand.h"
#include "Models/TrackManager.h"

#include <string>
#include <utility>

namespace Aestra {
namespace Audio {

/**
 * @brief Rename an Arsenal unit as one undo step (#1435).
 *
 * Naming a unit can also move its musical role (a role the name gave follows the new name; one the user chose
 * stands), so undo puts back the role the old name carried as well as the name. Names are cleaned the way track
 * and channel renames are (trimmed, capped); a blank, unchanged or missing-unit rename records nothing.
 */
class RenameUnitCommand final : public ICommand {
public:
    RenameUnitCommand(TrackManager& manager, UnitID unitId, std::string newName)
        : m_manager(manager), m_unitId(unitId), m_newName(RenameCommand::cleaned(std::move(newName))) {}

    void execute() override {
        if (m_executed || m_newName.empty())
            return;
        auto& units = m_manager.getUnitManager();
        const auto* unit = units.getUnit(m_unitId);
        if (!unit || unit->name == m_newName)
            return;
        m_oldName = unit->name;
        m_oldRole = unit->role;
        units.setUnitName(m_unitId, m_newName);
        m_manager.markModified();
        m_executed = true;
    }

    void undo() override {
        if (!m_executed)
            return;
        auto* unit = m_manager.getUnitManager().getUnit(m_unitId);
        if (!unit)
            return;
        unit->name = m_oldName;
        unit->role = m_oldRole; // exactly what was there, its source included (setUnitName would re-derive it)
        m_manager.markModified();
        m_executed = false;
    }

    void redo() override { execute(); }

    std::string getName() const override { return "Rename Arsenal Unit"; }
    size_t getSizeInBytes() const override { return sizeof(*this) + m_oldName.size() + m_newName.size(); }
    bool changesProjectState() const override { return true; }
    bool isUndoable() const override { return m_executed; }

private:
    TrackManager& m_manager;
    UnitID m_unitId{0};
    std::string m_newName;
    std::string m_oldName;
    MusicalRole m_oldRole{};
    bool m_executed{false};
};

} // namespace Audio
} // namespace Aestra

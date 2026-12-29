// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Commands/ICommand.h"
#include "Models/UnitManager.h"

#include <string>
#include <vector>

namespace Aestra {
namespace Audio {

/// Whether @p unit is soloed and nothing else is: what is heard is that unit alone.
inline bool isOnlySolo(UnitManager& units, UnitID unit) {
    const UnitInfo* const own = units.getUnit(unit);
    if (!own || !own->isSolo) return false;
    for (const UnitID id : units.getAllUnitIDs()) {
        const UnitInfo* const other = units.getUnit(id);
        if (id != unit && other && other->isSolo) return false;
    }
    return true;
}

/// Solos @p unit alone (0 = nothing is soloed), as the piano roll's solo (UnitManager::soloSession). A muted unit would let
/// everything else through, so it is unmuted until its solo ends.
inline void soloOnly(UnitManager& units, UnitID unit) {
    const UnitManager::SoloSession was = units.soloSession();
    UnitManager::SoloSession now;
    // The new one first: with none soloed in between, everything would sound for a moment.
    if (const UnitInfo* const own = units.getUnit(unit)) {
        now = {unit, own->isMuted || (was.unit == unit && was.wasMuted), true};
        if (own->isMuted) units.setUnitMute(unit, false);
        if (!own->isSolo) units.setUnitSolo(unit, true);
    }
    for (const UnitID id : units.getAllUnitIDs()) {
        const UnitInfo* const other = units.getUnit(id);
        if (id != unit && other && other->isSolo) units.setUnitSolo(id, false);
    }
    if (was.wasMuted && was.unit != unit) units.setUnitMute(was.unit, true);
    units.setSoloSession(now);
}

/**
 * @brief The piano roll's Solo: hear one unit alone, or everything again (undoable)
 *
 * Undo puts back every solo and mute as they were, also after the solo moved on to another unit.
 */
class SoloOnlyUnitCommand : public ICommand {
public:
    SoloOnlyUnitCommand(UnitManager& units, UnitID unit) : m_units(units), m_unit(unit) {}

    void execute() override {
        if (m_executed) return;
        m_before.clear();
        for (const UnitID id : m_units.getAllUnitIDs())
            if (const UnitInfo* const unit = m_units.getUnit(id)) m_before.push_back({id, unit->isSolo, unit->isMuted});
        m_sessionBefore = m_units.soloSession();
        soloOnly(m_units, m_unit);
        m_executed = true;
    }

    void undo() override {
        if (!m_executed) return;
        for (const bool solo : {true, false}) // the ones to solo first, as above
            for (const Before& was : m_before) {
                const UnitInfo* const unit = m_units.getUnit(was.id);
                if (!unit || was.solo != solo) continue;
                if (unit->isSolo != was.solo) m_units.setUnitSolo(was.id, was.solo);
                if (unit->isMuted != was.muted) m_units.setUnitMute(was.id, was.muted);
            }
        m_units.setSoloSession(m_sessionBefore);
        m_executed = false;
    }

    void redo() override { execute(); }

    std::string getName() const override { return m_unit != 0 ? "Solo Unit" : "Unsolo Unit"; }
    size_t getSizeInBytes() const override { return sizeof(*this) + m_before.capacity() * sizeof(Before); }
    bool changesProjectState() const override { return true; }

private:
    struct Before {
        UnitID id;
        bool solo;
        bool muted;
    };
    UnitManager& m_units;
    UnitID m_unit;
    UnitManager::SoloSession m_sessionBefore;
    std::vector<Before> m_before;
    bool m_executed = false;
};

} // namespace Audio
} // namespace Aestra

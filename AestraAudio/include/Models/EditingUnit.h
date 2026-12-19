// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Models/PatternSource.h"
#include "Models/UnitManager.h"

#include <variant>

namespace Aestra {
namespace Audio {

/// A unit id that still names a unit in the rack, else 0 ("no unit"). The piano roll writes new notes only under a unit
/// that exists: an id remembered from a deleted row or an earlier project would save notes no sound plays, which the
/// next load reports as "MIDI note references missing Arsenal unit".
inline UnitID liveUnitOrNone(const UnitManager& units, UnitID id) {
    return id != 0 && units.getUnit(id) != nullptr ? id : UnitID{0};
}

/// The unit a pattern opens under: the first note's unit that still exists, else the unit whose own pattern it is,
/// else 0. Notes that point at a missing unit are kept as they are, but their unit is never adopted for new notes.
inline UnitID editingUnitForPattern(const UnitManager& units, const PatternSource* pattern, PatternID patternId) {
    if (pattern && pattern->isMidi()) {
        for (const auto& note : std::get<MidiPayload>(pattern->payload).notes)
            if (liveUnitOrNone(units, note.unitId) != 0) return note.unitId;
    }
    if (!patternId.isValid()) return 0;
    for (const auto id : units.getAllUnitIDs()) {
        const auto* unit = units.getUnit(id);
        if (unit && unit->defaultPatternId == patternId) return id;
    }
    return 0;
}

} // namespace Audio
} // namespace Aestra

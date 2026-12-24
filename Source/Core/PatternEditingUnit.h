// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Models/PatternManager.h"
#include "Models/UnitManager.h"

#include <algorithm>
#include <variant>

namespace Aestra {
namespace Audio {

// Which sound the piano roll edits when a pattern is opened by itself (a clip, or a row in the pattern list) and not
// from a sound's own row. The roll shows one sound's notes, so it has to be one that has notes in this pattern:
// opening on the Arsenal's selected sound showed an empty roll for any clip that sound is not in.
// @param selected The sound selected in the Arsenal, 0 for none.
inline UnitID editingUnitForPattern(const PatternSource* pattern, const UnitManager& units, UnitID selected) {
    if (!pattern) return selected;
    const auto hasNotes = [&](UnitID id) {
        if (!pattern->isMidi()) return false;
        const auto& notes = std::get<MidiPayload>(pattern->payload).notes;
        return std::any_of(notes.begin(), notes.end(), [id](const MidiNote& n) { return n.unitId == id; });
    };
    const auto order = units.getAllUnitIDs();
    UnitID owner = 0; // the sound this pattern was made for
    for (const UnitID id : order) {
        const auto* unit = units.getUnit(id);
        if (unit && unit->defaultPatternId == pattern->id) {
            owner = id;
            break;
        }
    }
    if (owner != 0 && hasNotes(owner)) return owner;
    if (selected != 0 && hasNotes(selected)) return selected;
    for (const UnitID id : order)
        if (hasNotes(id)) return id;
    return owner != 0 ? owner : selected; // an empty pattern: nothing to show yet
}

} // namespace Audio
} // namespace Aestra

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Harmony/HarmonyAnalysis.h"
#include "Models/PatternSource.h"
#include "Models/UnitManager.h"

#include <unordered_map>
#include <vector>

namespace Aestra {
namespace Audio {

/// The notes of @p pattern that say something about its harmony. Drum hits do not: the Arsenal puts them all on C4, and
/// a busy hat made every song lean towards C. A sampler that plays any other note is playing music.
inline std::vector<Harmony::HarmonyNote> harmonyNotes(const PatternSource& pattern, const UnitManager& units, UnitID except = 0) {
    std::unordered_map<UnitID, bool> plays;
    const auto& notes = std::get<MidiPayload>(pattern.payload).notes;
    for (const auto& n : notes) {
        const auto* unit = units.getUnit(n.unitId);
        plays[n.unitId] = plays[n.unitId] || n.pitch != 60 || !unit || unit->followsKey();
    }
    std::vector<Harmony::HarmonyNote> out;
    for (const auto& n : notes)
        if (n.durationBeats > 0.0 && plays[n.unitId] && (except == 0 || n.unitId != except)) out.push_back({n.startBeat, n.durationBeats, n.pitch, n.velocity});
    return out;
}

} // namespace Audio
} // namespace Aestra

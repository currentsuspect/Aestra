// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// EditingUnitTest: the piano roll only ever writes notes under an Arsenal unit that exists. A project opened with notes
// pointing at a missing unit ("MIDI note references missing Arsenal unit 2" on every load) kept growing: opening its
// pattern adopted the missing unit from the first note, and every note drawn after that was written under it too, so
// none of them made a sound. A remembered unit from a deleted row or an earlier project did the same.

#include "Models/EditingUnit.h"
#include "Models/PatternManager.h"
#include "Models/UnitManager.h"

#include <iostream>

namespace {
int failures = 0;
void check(bool condition, const char* message) {
    if (!condition) { std::cerr << "[FAIL] " << message << '\n'; ++failures; }
}
} // namespace

int main() {
    using namespace Aestra::Audio;

    PatternManager patterns;
    UnitManager units;
    units.setPatternManager(&patterns);
    const UnitID keys = units.createUnit("Keys", UnitType::Sampler);
    const UnitID bass = units.createUnit("Bass", UnitType::Sampler);
    check(keys != 0 && bass != 0, "setup: two units");

    check(liveUnitOrNone(units, keys) == keys, "a unit in the rack stays the editing unit");
    check(liveUnitOrNone(units, 0) == 0, "no unit stays no unit");
    check(liveUnitOrNone(units, 99) == 0, "a unit id that names nothing in the rack is no unit");
    units.removeUnit(bass);
    check(liveUnitOrNone(units, bass) == 0, "a deleted unit is no longer one to write notes under");

    // A pattern whose first notes point at a unit that is gone (as in the reported project) and later ones at Keys.
    MidiPayload payload;
    payload.notes = {MidiNote{60, 0.0, 1.0, 0.8f, 0.0f, bass}, MidiNote{64, 1.0, 1.0, 0.8f, 0.0f, keys}};
    const PatternID mixed = patterns.createMidiPattern("Chords", 8.0, payload);
    check(editingUnitForPattern(units, patterns.getPattern(mixed), mixed) == keys,
          "opening a pattern skips notes whose unit is missing and edits as the first unit that exists");

    MidiPayload orphans;
    orphans.notes = {MidiNote{60, 0.0, 1.0, 0.8f, 0.0f, bass}, MidiNote{67, 2.0, 1.0, 0.8f, 0.0f, 99}};
    const PatternID onlyOrphans = patterns.createMidiPattern("Orphans", 8.0, orphans);
    check(editingUnitForPattern(units, patterns.getPattern(onlyOrphans), onlyOrphans) == 0,
          "a pattern with only missing-unit notes is never edited as that missing unit");

    // The unit whose own pattern this is, when no note names a live unit.
    if (auto* unit = units.getUnit(keys)) unit->defaultPatternId = onlyOrphans;
    check(editingUnitForPattern(units, patterns.getPattern(onlyOrphans), onlyOrphans) == keys,
          "with no live unit in the notes, the pattern edits as the unit it belongs to");

    const PatternID empty = patterns.createMidiPattern("Empty", 8.0, MidiPayload{});
    check(editingUnitForPattern(units, patterns.getPattern(empty), empty) == 0, "an empty pattern of no unit has none");
    check(editingUnitForPattern(units, nullptr, PatternID{}) == 0, "no pattern has no unit");

    // A clip opens on a unit it has notes for, whatever the Arsenal has selected.
    const UnitID stab = units.createUnit("Stab", UnitType::Sampler);
    const UnitID kick = units.createUnit("Kick", UnitType::Sampler);
    MidiPayload two;
    two.notes = {MidiNote{60, 0.0, 1.0, 0.8f, 0.0f, keys}, MidiNote{64, 1.0, 1.0, 0.8f, 0.0f, stab}};
    const PatternID hook = patterns.createMidiPattern("Hook", 8.0, two);
    const auto opensOn = [&](UnitID selected) {
        return editingUnitForPattern(units, patterns.getPattern(hook), hook, selected);
    };
    check(opensOn(stab) == stab, "the selected unit, when it has notes in the pattern");
    check(opensOn(kick) == keys, "not the selected unit when it has none: the roll would be empty");
    check(opensOn(bass) == keys, "nor a selected unit that is gone");
    if (auto* unit = units.getUnit(kick)) unit->defaultPatternId = hook;
    check(opensOn(kick) == keys, "nor the unit it was made for, once it has no notes there");

    if (failures == 0) std::cout << "EditingUnitTest passed\n";
    return failures == 0 ? 0 : 1;
}

// © 2026 Aestra Studios — All Rights Reserved.
// Arsenal unit lifecycle regression coverage: unit creation/deletion must not leave orphan patterns
// and both operations must restore the same stable identity on undo/redo. Rename and duplicate (#1435)
// are one undo step each and put back exactly what was there.

#include "Commands/AddUnitCommand.h"
#include "Commands/CommandHistory.h"
#include "Commands/DeleteUnitCommand.h"
#include "Commands/DuplicateUnitCommand.h"
#include "Commands/RenameUnitCommand.h"
#include "Commands/SetUnitMuteCommand.h"
#include "Commands/SetUnitSoloCommand.h"
#include "Models/TrackManager.h"

#include <algorithm>
#include <iostream>
#include <memory>
#include <string>

using namespace Aestra::Audio;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << "  " << (ok ? "PASS " : "FAIL ") << what << "\n";
    if (!ok) ++failures;
}
}

int main() {
    {
        TrackManager manager;
        manager.getUnitManager().setPatternManager(&manager.getPatternManager()); // the app wires this (AestraContent)
        CommandHistory& history = manager.getCommandHistory();
        auto add = std::make_shared<AddUnitCommand>(manager.getUnitManager(), "Hi-Hat", UnitType::Sampler);
        history.pushAndExecute(add);
        const UnitID id = add->getCreatedUnitId();
        const PatternID pattern = manager.getUnitManager().getUnit(id)->defaultPatternId;

        check(id != 0 && manager.getUnitManager().getUnit(id) != nullptr, "unit is created");
        check(pattern.isValid() && manager.getPatternManager().getPattern(pattern) != nullptr, "default pattern is created with the unit");

        history.undo();
        check(manager.getUnitManager().getUnit(id) == nullptr, "undo removes the unit");
        check(manager.getPatternManager().getPattern(pattern) == nullptr, "undo removes the unit's default pattern");

        history.redo();
        check(manager.getUnitManager().getUnit(id) != nullptr, "redo restores the same unit id");
        check(manager.getUnitManager().getUnit(id)->defaultPatternId == pattern, "redo restores the same default pattern id");
    }

    {
        TrackManager manager;
        manager.getUnitManager().setPatternManager(&manager.getPatternManager()); // the app wires this (AestraContent)
        auto& units = manager.getUnitManager();
        const UnitID id = units.createUnit("Snare", UnitType::Sampler);
        const PatternID pattern = units.getUnit(id)->defaultPatternId;
        auto* source = manager.getPatternManager().getPattern(pattern);
        source->getMidiNotes().push_back(MidiNote{38, 0.0, 0.25, 0.8f, 0.0f, id});

        auto command = std::make_shared<DeleteUnitCommand>(manager, id, 0);
        manager.getCommandHistory().pushAndExecute(command);
        check(units.getUnit(id) == nullptr, "delete removes the unit");
        check(manager.getPatternManager().getPattern(pattern) == nullptr, "delete removes an unplaced default pattern");
        check(command->isUndoable(), "delete command remains undoable");

        manager.getCommandHistory().undo();
        check(units.getUnit(id) != nullptr, "undo restores the same unit id");
        check(manager.getPatternManager().getPattern(pattern) != nullptr, "undo restores the default pattern");
        check(manager.getPatternManager().getPattern(pattern)->getMidiNotes().size() == 1, "undo restores the unit's notes");

        manager.getCommandHistory().redo();
        check(units.getUnit(id) == nullptr && manager.getPatternManager().getPattern(pattern) == nullptr,
              "redo deletes the same unit and pattern again");
    }

    {
        // Arsenal mute/solo are project state: one undo step each, undo restores what was there before
        // (not the opposite of the new value), and a redo lands the same value again.
        TrackManager manager;
        manager.getUnitManager().setPatternManager(&manager.getPatternManager()); // the app wires this (AestraContent)
        auto& units = manager.getUnitManager();
        auto& history = manager.getCommandHistory();
        const UnitID id = units.createUnit("Kick", UnitType::Sampler);
        const size_t stepsBefore = history.getUndoStack().size();

        history.pushAndExecute(std::make_shared<SetUnitMuteCommand>(units, id, true));
        check(units.getUnit(id)->isMuted, "mute command mutes the unit");
        check(history.getUndoStack().size() == stepsBefore + 1, "mute is one undo step");
        history.undo();
        check(!units.getUnit(id)->isMuted, "undo unmutes");
        history.redo();
        check(units.getUnit(id)->isMuted, "redo mutes again");

        history.pushAndExecute(std::make_shared<SetUnitSoloCommand>(units, id, true));
        check(units.getUnit(id)->isSolo, "solo command solos the unit");
        history.undo();
        check(!units.getUnit(id)->isSolo, "undo unsolos");
        check(units.getUnit(id)->isMuted, "undoing solo leaves the earlier mute alone");

        // A command that sets the value the unit already has must restore THAT value on undo, not flip it.
        history.pushAndExecute(std::make_shared<SetUnitMuteCommand>(units, id, true));
        history.undo();
        check(units.getUnit(id)->isMuted, "undo of a same-value mute keeps the unit muted");

        auto missing = std::make_shared<SetUnitMuteCommand>(units, UnitID{987654}, true);
        history.pushAndExecute(missing);
        history.undo();
        check(units.getUnit(id)->isMuted, "a command on a missing unit touches no other unit on undo");
    }

    {
        // #1435: renaming a unit is one undo step. Undo puts back the old name and the role that came with it.
        TrackManager manager;
        manager.getUnitManager().setPatternManager(&manager.getPatternManager()); // the app wires this (AestraContent)
        auto& units = manager.getUnitManager();
        auto& history = manager.getCommandHistory();
        const UnitID id = units.createUnit("Kick", UnitType::Sampler);
        const MusicalRole roleBefore = units.getUnit(id)->role;
        const size_t stepsBefore = history.getUndoStack().size();
        manager.setModified(false);

        history.pushAndExecute(std::make_shared<RenameUnitCommand>(manager, id, "Snare"));
        check(units.getUnit(id)->name == "Snare", "rename sets the new name");
        check(history.getUndoStack().size() == stepsBefore + 1, "rename is one undo step");
        check(manager.isModified(), "rename marks the project as changed");
        const MusicalRole roleAfter = units.getUnit(id)->role;
        check(roleAfter != roleBefore, "the new name gives the unit a different role (so undo has a role to restore)");

        history.undo();
        check(units.getUnit(id)->name == "Kick", "undo puts back the old name");
        check(units.getUnit(id)->role == roleBefore, "undo puts back the role the old name carried");

        history.redo();
        check(units.getUnit(id)->name == "Snare", "redo renames again");
        check(units.getUnit(id)->role == roleAfter, "redo lands the same role as the first rename");

        const size_t stepsNow = history.getUndoStack().size();
        history.pushAndExecute(std::make_shared<RenameUnitCommand>(manager, id, "Snare"));
        history.pushAndExecute(std::make_shared<RenameUnitCommand>(manager, id, "   "));
        history.pushAndExecute(std::make_shared<RenameUnitCommand>(manager, UnitID{987654}, "Ghost"));
        check(history.getUndoStack().size() == stepsNow, "an unchanged, blank or missing-unit rename records nothing");

        history.pushAndExecute(std::make_shared<RenameUnitCommand>(manager, id, "  Clap  "));
        check(units.getUnit(id)->name == "Clap", "rename trims the name the way track renames do");
    }

    {
        // #1435: duplicating units (one or a selection) is one undo step. Undo takes out the copies, their
        // default patterns; redo puts back the same ids. The copies share their sources' mixer channels.
        TrackManager manager;
        manager.getUnitManager().setPatternManager(&manager.getPatternManager()); // the app wires this (AestraContent)
        auto& units = manager.getUnitManager();
        auto& history = manager.getCommandHistory();
        const UnitID kick = units.createUnit("Kick", UnitType::Sampler);
        const UnitID snare = units.createUnit("Snare", UnitType::Sampler);
        auto* source = manager.getPatternManager().getPattern(units.getUnit(kick)->defaultPatternId);
        source->getMidiNotes().push_back(MidiNote{36, 0.0, 0.25, 0.8f, 0.0f, kick});

        const auto bus = manager.addChannel("Kick bus");
        manager.addChannel("Free"); // empty: a copy used to be put here
        units.setUnitMixerChannel(kick, bus->getChannelId());

        const size_t unitsBefore = units.getUnitCount();
        const size_t patternsBefore = manager.getPatternManager().getAllPatterns().size();
        const size_t channelsBefore = manager.getChannelCount();
        const size_t stepsBefore = history.getUndoStack().size();
        manager.setModified(false);

        auto duplicated = duplicateUnitsAsOneStep(manager, {kick, snare});
        check(duplicated.copies.size() == 2 && duplicated.step != nullptr, "both units are duplicated");
        check(history.pushExecuted(duplicated.step), "the duplicate is recorded");
        check(history.getUndoStack().size() == stepsBefore + 1, "duplicating a selection is one undo step");
        check(manager.isModified(), "duplicate marks the project as changed");
        check(units.getUnitCount() == unitsBefore + 2, "two copies are added");

        const UnitID kickCopy = duplicated.copies.front();
        const auto* copyInfo = units.getUnit(kickCopy);
        const PatternID copyPattern = copyInfo ? copyInfo->defaultPatternId : PatternID{};
        const uint32_t copyChannel = units.getUnitMixerChannel(kickCopy);
        check(copyInfo && copyInfo->name == "Kick Copy", "the copy is named after its source");
        check(copyPattern.isValid() && copyPattern != units.getUnit(kick)->defaultPatternId,
              "the copy has its own default pattern");
        check(copyChannel == bus->getChannelId() && units.getUnitMixerChannel(kick) == copyChannel,
              "the copy is on its source's mixer channel");
        check(units.getUnitMixerChannel(duplicated.copies.back()) == units.getUnitMixerChannel(snare) &&
                  manager.getChannelCount() == channelsBefore, "a source on the master stays there, and no channel is made");

        check(manager.getPatternManager().getPattern(copyPattern)->getMidiNotes().empty(), "a plain copy has no notes");

        history.undo();
        check(units.getUnit(kickCopy) == nullptr && units.getUnitCount() == unitsBefore, "undo removes the copies");
        check(manager.getPatternManager().getAllPatterns().size() == patternsBefore,
              "undo removes the copies' default patterns");
        check(manager.getChannelCount() == channelsBefore, "undo leaves the mixer as it was");
        check(units.getUnit(kick) && units.getUnit(kick)->name == "Kick" &&
                  manager.getPatternManager().getPattern(units.getUnit(kick)->defaultPatternId)->getMidiNotes().size() == 1,
              "undo leaves the source unit and its notes alone");

        history.redo();
        check(units.getUnit(kickCopy) != nullptr, "redo puts back the same copy id");
        check(units.getUnit(kickCopy) && units.getUnit(kickCopy)->defaultPatternId == copyPattern,
              "redo puts back the same default pattern");
        check(units.getUnitMixerChannel(kickCopy) == copyChannel, "redo routes the copy to the same channel");
        check(units.getAllUnitIDs().back() == duplicated.copies.back(), "redo keeps the copies in their places");

        // With notes (Ctrl+Shift+D): wherever the kick plays, its copy plays the same, as its own notes; one undo step.
        history.undo();
        auto& patterns = manager.getPatternManager();
        MidiPayload shared;
        shared.notes = {MidiNote{36, 1.0, 0.25, 0.6f, 0.0f, kick}, MidiNote{38, 2.0, 0.25, 0.8f, 0.0f, snare}};
        shared.notes[0].ratchet = 3;
        const PatternID beat = patterns.createMidiPattern("Beat", 8.0, shared);
        const auto count = [&](PatternID id, UnitID unit) {
            const auto& notes = patterns.getPattern(id)->getMidiNotes();
            return std::count_if(notes.begin(), notes.end(), [unit](const MidiNote& n) { return n.unitId == unit; });
        };
        patterns.applyPatch(beat, [kick](PatternSource& p) { p.setUnitSwing(kick, 0.7f); });
        auto withNotes = duplicateUnitsAsOneStep(manager, {kick}, true);
        history.pushExecuted(withNotes.step);
        const UnitID player = withNotes.copies.front();
        const PatternID kickHome = units.getUnit(kick)->defaultPatternId;
        check(count(beat, player) == 1 && count(kickHome, player) == 1, "the copy has the kick's notes in every pattern");
        check(count(beat, kick) == 1 && count(beat, snare) == 1, "the others' notes stay as they were");
        const auto& beatNotes = patterns.getPattern(beat)->getMidiNotes();
        check(beatNotes.back().unitId == player && beatNotes.back().startBeat == 1.0 && beatNotes.back().ratchet == 3,
              "a copied note keeps its place and its ratchet");
        check(patterns.getPattern(beat)->swingForUnit(player) == 0.7f && !patterns.getPattern(kickHome)->unitSwingOverride(player),
              "and the copy swings as the kick does, where it has a swing of its own");
        history.undo();
        check(!patterns.getPattern(beat)->unitSwingOverride(player) && patterns.getPattern(beat)->swingForUnit(kick) == 0.7f,
              "undo takes the copy's swing out too");
        check(count(beat, player) == 0 && beatNotes.size() == 2 && !units.getUnit(player), "one undo takes the copy and its notes out");
        history.redo();
        check(count(beat, player) == 1 && units.getUnit(player) && patterns.getPattern(beat)->swingForUnit(player) == 0.7f, "redo brings all of it back");

        auto nothing = duplicateUnitsAsOneStep(manager, {UnitID{987654}});
        check(nothing.copies.empty() && !history.pushExecuted(nothing.step), "duplicating a missing unit records nothing");
    }

    std::cout << (failures == 0 ? "ArsenalUnitCommandsTest: all passed\n" : "ArsenalUnitCommandsTest: FAILURES\n");
    return failures == 0 ? 0 : 1;
}

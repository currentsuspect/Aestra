// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// "+ Add Channel" in the Clip Editor output section and the Arsenal router both rest
// on AddChannelAndRouteCommand: create a mixer channel AND route the source to it in
// one undoable step. Pins the four required effects (channel created in the model,
// routed, output selection follows the new channel, immediate state) plus undo/redo.

#include "Commands/AddChannelAndRouteCommand.h"

#include "Commands/SetAudioPatternMixerChannelCommand.h"
#include "Commands/SetUnitMixerChannelCommand.h"
#include "Models/TrackManager.h"
#include "PatternSource.h"

#include <iostream>
#include <memory>
#include <string>

namespace {

int g_failures = 0;

void check(bool ok, const std::string& what) {
    std::cout << "  " << (ok ? "PASS " : "FAIL ") << what << "\n";
    if (!ok)
        ++g_failures;
}

Aestra::Audio::PatternID makeAudioPattern(Aestra::Audio::TrackManager& tm) {
    auto& patterns = tm.getPatternManager();
    const auto id = patterns.createPattern();
    patterns.applyPatch(id, [](Aestra::Audio::PatternSource& p) {
        p.type = Aestra::Audio::PatternSource::Type::Audio;
        p.payload = Aestra::Audio::AudioSlicePayload{};
    });
    return id;
}

} // namespace

int main() {
    using namespace Aestra::Audio;

    // --- Audio source pattern routing (Clip Editor output "+ Add Channel") -----------------
    {
        TrackManager tm;
        const auto patternId = makeAudioPattern(tm);
        const size_t channelsBefore = tm.getChannelCount();
        const uint32_t originalRoute = tm.getPatternManager().getPattern(patternId)->getMixerChannelId();

        auto command = std::make_shared<AddChannelAndRouteCommand>(tm, [&tm, patternId](uint32_t channelId) {
            return std::make_shared<SetAudioPatternMixerChannelCommand>(tm, patternId, channelId);
        });
        tm.getCommandHistory().pushAndExecute(command);

        check(tm.getChannelCount() == channelsBefore + 1, "channel created in the mixer/project model");
        const uint32_t newChannelId = command->getCreatedChannelId();
        check(newChannelId != 0, "created channel has a stable id");
        check(tm.getChannelById(newChannelId) != nullptr, "created channel resolvable by id");

        const auto* pattern = tm.getPatternManager().getPattern(patternId);
        check(pattern != nullptr, "source pattern still exists");
        check(pattern->getMixerChannelId() == newChannelId,
              "source automatically routed to the newly created channel; output selection follows it");

        // Default naming matches the mixer's own "+ Channel".
        check(tm.getChannelById(newChannelId)->getName() == "Channel " + std::to_string(channelsBefore + 1),
              "default channel name is Channel N");

        // One undoable step.
        check(tm.getCommandHistory().canUndo(), "combined add+route is undoable");
        tm.getCommandHistory().undo();
        check(tm.getChannelCount() == channelsBefore, "undo removes the created channel");
        check(tm.getPatternManager().getPattern(patternId)->getMixerChannelId() == originalRoute,
              "undo restores the previous routing");

        tm.getCommandHistory().redo();
        check(tm.getChannelCount() == channelsBefore + 1, "redo re-creates the channel");
        check(tm.getChannelById(newChannelId) != nullptr, "redo restores the same channel id");
        check(tm.getPatternManager().getPattern(patternId)->getMixerChannelId() == newChannelId,
              "redo re-applies routing to the new channel");
    }

    // --- Arsenal unit routing ("+ Add Channel" in the Arsenal router) ----------------------
    {
        TrackManager tm;
        const UnitID unitId = tm.getUnitManager().createUnit("Sampler", UnitType::Sampler);
        const size_t channelsBefore = tm.getChannelCount();
        const uint32_t originalRoute = tm.getUnitManager().getUnitMixerChannel(unitId);

        auto command = std::make_shared<AddChannelAndRouteCommand>(tm, [&tm, unitId](uint32_t channelId) {
            return std::make_shared<SetUnitMixerChannelCommand>(tm, unitId, channelId);
        });
        tm.getCommandHistory().pushAndExecute(command);

        check(tm.getChannelCount() == channelsBefore + 1, "Arsenal: channel created in the mixer model");
        const uint32_t newChannelId = command->getCreatedChannelId();
        check(tm.getUnitManager().getUnitMixerChannel(unitId) == newChannelId,
              "Arsenal: unit automatically routed to the newly created channel");

        tm.getCommandHistory().undo();
        check(tm.getChannelCount() == channelsBefore, "Arsenal: undo removes the created channel");
        check(tm.getUnitManager().getUnitMixerChannel(unitId) == originalRoute, "Arsenal: undo restores routing");
    }

    // --- Explicit channel name -------------------------------------------------------------
    {
        TrackManager tm;
        const auto patternId = makeAudioPattern(tm);
        tm.getCommandHistory().pushAndExecute(std::make_shared<AddChannelAndRouteCommand>(
            tm,
            [&tm, patternId](uint32_t channelId) {
                return std::make_shared<SetAudioPatternMixerChannelCommand>(tm, patternId, channelId);
            },
            "Vocals"));
        const uint32_t created = tm.getPatternManager().getPattern(patternId)->getMixerChannelId();
        check(tm.getChannelById(created) != nullptr && tm.getChannelById(created)->getName() == "Vocals",
              "explicit channel name honored");
    }

    if (g_failures != 0) {
        std::cout << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "All AddChannelAndRouteCommand checks passed\n";
    return 0;
}

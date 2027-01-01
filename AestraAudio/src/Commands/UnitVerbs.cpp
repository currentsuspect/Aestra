// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The commands that manage an Arsenal unit as a whole: rename, delete, mute, solo. Registered from
// CommandRegistry::initialize().
#include "Commands/CommandRegistry.h"
#include "Commands/DeleteUnitCommand.h"
#include "Commands/RenameUnitCommand.h"
#include "Commands/SetUnitMuteCommand.h"
#include "Commands/SetUnitSoloCommand.h"
#include "CommandRegistryFlags.h"
#include "Models/TrackManager.h"

#include <algorithm>
#include <memory>
#include <string>

namespace Aestra {
namespace Audio {

namespace {
using namespace RegistryFlags;
} // namespace

void registerUnitVerbs(CommandRegistry& reg) {
    reg.registerCommand("rename_unit", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto unitRaw = requireFlag(flags, "unit");
        if (!unitRaw) return nullptr;
        auto unitOpt = safeStoull(*unitRaw);
        if (!unitOpt) return nullptr;
        if (!tm->getUnitManager().getUnit(*unitOpt))
            return CommandRegistry::fail("no such unit: " + std::string(*unitRaw));
        auto nameRaw = requireFlag(flags, "name");
        if (!nameRaw) return nullptr;
        return std::make_unique<RenameUnitCommand>(*tm, *unitOpt, std::string(*nameRaw));
    });

    reg.registerCommand("delete_unit", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto unitRaw = requireFlag(flags, "unit");
        if (!unitRaw) return nullptr;
        auto unitOpt = safeStoull(*unitRaw);
        if (!unitOpt) return nullptr;
        if (!tm->getUnitManager().getUnit(*unitOpt))
            return CommandRegistry::fail("no such unit: " + std::string(*unitRaw));
        const auto order = tm->getUnitManager().getAllUnitIDs();
        const auto at = std::find(order.begin(), order.end(), *unitOpt);
        return std::make_unique<DeleteUnitCommand>(*tm, *unitOpt, static_cast<size_t>(at - order.begin()));
    });

    reg.registerCommand("mute_unit", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto unitRaw = requireFlag(flags, "unit");
        if (!unitRaw) return nullptr;
        auto unitOpt = safeStoull(*unitRaw);
        if (!unitOpt) return nullptr;
        if (!tm->getUnitManager().getUnit(*unitOpt))
            return CommandRegistry::fail("no such unit: " + std::string(*unitRaw));
        auto stateRaw = requireFlag(flags, "state");
        if (!stateRaw) return nullptr;
        return std::make_unique<SetUnitMuteCommand>(tm->getUnitManager(), *unitOpt, parseFlagBool(*stateRaw));
    });

    reg.registerCommand("solo_unit", [](const auto& flags, const CommandContext& ctx) -> std::unique_ptr<ICommand> {
        TrackManager* tm = ctx.trackManager;
        if (!tm) return nullptr;
        auto unitRaw = requireFlag(flags, "unit");
        if (!unitRaw) return nullptr;
        auto unitOpt = safeStoull(*unitRaw);
        if (!unitOpt) return nullptr;
        if (!tm->getUnitManager().getUnit(*unitOpt))
            return CommandRegistry::fail("no such unit: " + std::string(*unitRaw));
        auto stateRaw = requireFlag(flags, "state");
        if (!stateRaw) return nullptr;
        return std::make_unique<SetUnitSoloCommand>(tm->getUnitManager(), *unitOpt, parseFlagBool(*stateRaw));
    });
}

} // namespace Audio
} // namespace Aestra

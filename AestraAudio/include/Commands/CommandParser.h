#pragma once

#include "Commands/CommandContext.h"
#include "Commands/CommandResult.h"
#include "Commands/MuseGrammar.h"

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Aestra {
namespace Audio {

class CommandHistory;
class ICommand;

class CommandParser {
public:
    /**
     * @brief Execute a verb from an already-tokenised flag map.
     *
     * Schema lookup, flag validation, registry build, and execution through
     * CommandHistory. MuseService's JSON surface enters here.
     */
    CommandResult execute(const std::string& verb,
                          const std::unordered_map<std::string, std::string>& flags,
                          CommandHistory& history,
                          const CommandContext& context);

    /**
     * @brief Validate and build a command without executing it.
     *
     * The front half of execute(): schema lookup, unknown-flag rejection,
     * flag validation, and registry build. Batch execution uses this to
     * validate each member against the current state immediately before
     * executing it. Returns nullptr with outStatus/outMessage set on failure.
     */
    std::unique_ptr<ICommand> buildValidated(
        const std::string& verb,
        const std::unordered_map<std::string, std::string>& flags,
        CommandStatus& outStatus,
        std::string& outMessage,
        const CommandContext& context);

    /**
     * If @p cmd is a verb that creates something (unit, track, lane, clip,
     * pattern, effect slot), fill out.createdId / createdIdText / createdKind
     * and a message naming it. Returns false when it is such a verb but
     * nothing was created (execute() threw and was swallowed): the caller
     * must report a failure. Returns true otherwise, with hasCreatedId telling
     * whether there was anything to report.
     *
     * One function for single verbs and batch members, so the two cannot
     * report created objects differently.
     */
    static bool describeCreated(const ICommand& cmd, CommandResult& out);

private:
    bool validateFlags(
        const CommandSchema& schema,
        const std::unordered_map<std::string, std::string>& parsed,
        std::string& outError);
    bool convertAndValidateValue(
        const FlagSchema& flag,
        const std::string& rawValue,
        std::string& outError);
};

} // namespace Audio
} // namespace Aestra

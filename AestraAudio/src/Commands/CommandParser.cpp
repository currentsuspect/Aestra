#include "Commands/CommandParser.h"

#include "AestraUUID.h"
#include "Commands/AddChannelCommand.h"
#include "Commands/AddUnitCommand.h"
#include "Commands/ArrangePatternCommand.h"
#include "Commands/ClonePatternCommand.h"
#include "Commands/CommandHistory.h"
#include "Commands/CommandRegistry.h"
#include "Commands/CreateLaneCommand.h"
#include "Commands/CreateTrackWithLaneCommand.h"
#include "Commands/DuplicateClipCommand.h"
#include "Commands/EffectCommands.h"
#include "Commands/ImportAudioClipCommand.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <sstream>

namespace Aestra {
namespace Audio {

static std::vector<std::string> splitWhitespace(const std::string& input) {
    std::vector<std::string> tokens;
    std::istringstream stream(input);
    std::string token;
    while (stream >> token) {
        tokens.push_back(token);
    }
    return tokens;
}

namespace {

// "valid flags: --track, --effect, --slot" — an error that only says what was
// wrong makes the caller guess again; one that names the schema's flags is the
// answer to the mistake. add_effect --plugin was reported as "unknown flag"
// with no hint that the flag is called --effect, and an agent had to read the
// manifest to find out.
std::string validFlagsText(const CommandSchema& schema) {
    if (schema.flags.empty())
        return "valid flags: none — this verb takes no flags";
    std::string out = "valid flags: ";
    for (size_t i = 0; i < schema.flags.size(); ++i) {
        if (i)
            out += ", ";
        out += "--" + schema.flags[i].name;
    }
    return out;
}

// Levenshtein distance, bounded by the strings' length (both are short).
size_t editDistance(const std::string& a, const std::string& b) {
    std::vector<size_t> previous(b.size() + 1), current(b.size() + 1);
    for (size_t j = 0; j <= b.size(); ++j)
        previous[j] = j;
    for (size_t i = 1; i <= a.size(); ++i) {
        current[0] = i;
        for (size_t j = 1; j <= b.size(); ++j) {
            const size_t substitution = previous[j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1);
            current[j] = std::min({previous[j] + 1, current[j - 1] + 1, substitution});
        }
        previous.swap(current);
    }
    return previous[b.size()];
}

// " (did you mean --effect?)" when the caller's flag is close to one the verb has.
// Only offered when the guess is genuinely near: a suggestion for an unrelated
// name reads as a licence to use it.
std::string closestFlagSuggestion(const CommandSchema& schema, const std::string& given) {
    const std::string* best = nullptr;
    size_t bestDistance = std::string::npos;
    for (const auto& flag : schema.flags) {
        const size_t distance = editDistance(given, flag.name);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = &flag.name;
        }
    }
    const size_t allowed = given.size() <= 4 ? 1 : 2;
    if (!best || bestDistance > allowed)
        return {};
    return " (did you mean --" + *best + "?)";
}

} // namespace

CommandResult CommandParser::parse(const std::string& input, CommandHistory& history,
                                   const CommandContext& context) {
    CommandResult result;
    result.commandId = 0;

    auto startTime = std::chrono::steady_clock::now();

    // 1. Split input on whitespace, first token = verb
    std::vector<std::string> tokens = splitWhitespace(input);
    if (tokens.empty()) {
        result.status = CommandStatus::ParseError;
        result.message = "empty input";
        result.executionMs = 0.0;
        return result;
    }

    result.verb = tokens[0];
    tokens.erase(tokens.begin());

    // 2. Tokenise remaining tokens into {"flag": "value"} map
    std::string tokeniseError;
    auto parsedFlags = tokeniseFlags(tokens, tokeniseError);
    if (!tokeniseError.empty()) {
        result.status = CommandStatus::ParseError;
        result.message = std::move(tokeniseError);
        auto endTime = std::chrono::steady_clock::now();
        result.executionMs = std::chrono::duration<double, std::milli>(endTime - startTime).count();
        return result;
    }

    // 3. Shared back half: schema lookup, validation, build, execute
    CommandResult executed = execute(result.verb, parsedFlags, history, context);
    auto endTime = std::chrono::steady_clock::now();
    executed.executionMs = std::chrono::duration<double, std::milli>(endTime - startTime).count();
    return executed;
}

std::unique_ptr<ICommand> CommandParser::buildValidated(
    const std::string& verb,
    const std::unordered_map<std::string, std::string>& flags,
    CommandStatus& outStatus,
    std::string& outMessage,
    const CommandContext& context) {
    // Look up verb in MuseGrammar::allCommands()
    const auto& allCmds = MuseGrammar::allCommands();
    const CommandSchema* schema = nullptr;
    for (const auto& cmd : allCmds) {
        if (cmd.verb == verb) {
            schema = &cmd;
            break;
        }
    }

    if (!schema) {
        outStatus = CommandStatus::ParseError;
        outMessage = "unknown command: " + verb;
        return nullptr;
    }

    // Reject flags the schema does not define — accepting them would let a
    // caller believe intent was honoured when it was silently dropped.
    for (const auto& entry : flags) {
        bool known = false;
        for (const auto& flagSchema : schema->flags) {
            if (flagSchema.name == entry.first) {
                known = true;
                break;
            }
        }
        if (!known) {
            outStatus = CommandStatus::ValidationError;
            outMessage = "unknown flag for " + verb + ": --" + entry.first + " — " + validFlagsText(*schema) +
                         closestFlagSuggestion(*schema, entry.first);
            return nullptr;
        }
    }

    // Validate required flags present and values within type + range
    std::string validationError;
    if (!validateFlags(*schema, flags, validationError)) {
        outStatus = CommandStatus::ValidationError;
        outMessage = std::move(validationError);
        return nullptr;
    }

    // Build ICommand via registry
    auto cmd = CommandRegistry::instance().build(verb, flags, context);
    if (!cmd) {
        outStatus = CommandStatus::ExecutionError;
        const std::string reason = CommandRegistry::consumeLastBuildError();
        outMessage = reason.empty() ? "failed to build command for: " + verb : reason;
        return nullptr;
    }

    outStatus = CommandStatus::Success;
    outMessage.clear();
    return cmd;
}

CommandResult CommandParser::execute(const std::string& verb,
                                     const std::unordered_map<std::string, std::string>& flags,
                                     CommandHistory& history,
                                     const CommandContext& context) {
    CommandResult result;
    result.commandId = 0;
    result.verb = verb;

    auto startTime = std::chrono::steady_clock::now();
    const auto finish = [&](CommandResult& r) -> CommandResult& {
        auto endTime = std::chrono::steady_clock::now();
        r.executionMs = std::chrono::duration<double, std::milli>(endTime - startTime).count();
        return r;
    };

    CommandStatus buildStatus = CommandStatus::Success;
    std::string buildMessage;
    auto cmd = buildValidated(verb, flags, buildStatus, buildMessage, context);
    if (!cmd) {
        result.status = buildStatus;
        result.message = std::move(buildMessage);
        return finish(result);
    }

    const bool undoable = cmd->changesProjectState();

    // Execute through CommandHistory; only a successful execution is undoable.
    try {
        auto shared = std::shared_ptr<ICommand>(std::move(cmd));
        if (history.isTransactionActive()) {
            // A deferred transaction executes its members at commit, so there
            // is nothing to execute or describe yet.
            history.pushAndExecute(shared);
            result.undoable = undoable;
        } else {
            // Execute, then record only what actually happened. A creating
            // command that returned without creating anything (a vanished
            // channel, a refused lane) must not reach the undo stack: the next
            // undo would pop that no-op instead of reverting the user's last
            // real edit. A throw is an error, not a silent "ok".
            shared->execute();
            // Every verb that creates something reports what it created, so an
            // agent never has to diff a list (or parse the message) to address it.
            if (!describeCreated(*shared, result)) {
                result.status = CommandStatus::ExecutionError;
                result.undoable = false;
                return finish(result);
            }
            result.undoable = history.pushExecuted(shared) && undoable;
        }
        if (result.hasCreatedId) {
            result.status = CommandStatus::Success;
            return finish(result);
        }
    } catch (const std::exception& e) {
        result.status = CommandStatus::ExecutionError;
        result.message = e.what();
        return finish(result);
    }

    result.status = CommandStatus::Success;
    result.message = "ok";
    return finish(result);
}

std::unordered_map<std::string, std::string> CommandParser::tokeniseFlags(
    const std::vector<std::string>& tokens,
    std::string& outError)
{
    std::unordered_map<std::string, std::string> result;
    size_t i = 0;
    while (i < tokens.size()) {
        const std::string& token = tokens[i];

        if (token.size() < 3 || token[0] != '-' || token[1] != '-') {
            outError = "expected flag (e.g. --name), got: " + token;
            return {};
        }

        std::string key = token.substr(2);
        ++i;

        if (i >= tokens.size()) {
            outError = "flag --" + key + " requires a value";
            return {};
        }

        result[key] = tokens[i];
        ++i;
    }
    return result;
}

bool CommandParser::validateFlags(
    const CommandSchema& schema,
    const std::unordered_map<std::string, std::string>& parsed,
    std::string& outError)
{
    for (const auto& flag : schema.flags) {
        auto it = parsed.find(flag.name);

        if (flag.required && it == parsed.end()) {
            outError = "missing required flag: --" + flag.name + " — " + validFlagsText(schema);
            return false;
        }

        if (it == parsed.end())
            continue;

        if (!convertAndValidateValue(flag, it->second, outError))
            return false;
    }

    // Warn about unknown flags (not an error, but they'll be ignored)
    for (const auto& kv : parsed) {
        bool found = false;
        for (const auto& flag : schema.flags) {
            if (flag.name == kv.first) {
                found = true;
                break;
            }
        }
        if (!found) {
            // Unknown flags are silently ignored in v1
        }
    }

    return true;
}

bool CommandParser::convertAndValidateValue(
    const FlagSchema& flag,
    const std::string& rawValue,
    std::string& outError)
{
    switch (flag.type) {
    case FlagType::String:
        return true;

    case FlagType::Id: {
        // Exactly the form queries print, so a listed id round-trips verbatim.
        AestraUUID parsed;
        if (!AestraUUID::tryParse(rawValue, parsed)) {
            outError = "flag --" + flag.name + " requires a 32-character hex id as returned by the list_* queries, got: " +
                       rawValue;
            return false;
        }
        if (parsed.low == 0 && parsed.high == 0) {
            outError = "flag --" + flag.name + " is the null id, which addresses no object: " + rawValue;
            return false;
        }
        return true;
    }

    case FlagType::Int: {
        char* end = nullptr;
        errno = 0;
        long val = std::strtol(rawValue.c_str(), &end, 10);
        if (errno == ERANGE) {  // saturated to LONG_MIN/LONG_MAX: not the integer that was typed
            outError = "flag --" + flag.name + " requires an integer in range, got: " + rawValue;
            return false;
        }
        if (end == rawValue.c_str() || *end != '\0') {
            outError = "flag --" + flag.name + " requires an integer, got: " + rawValue;
            return false;
        }
        if (!std::isnan(flag.minValue) && val < static_cast<long>(flag.minValue)) {
            outError = "flag --" + flag.name + " minimum is " + std::to_string(flag.minValue) + ", got: " + rawValue;
            return false;
        }
        if (!std::isnan(flag.maxValue) && val > static_cast<long>(flag.maxValue)) {
            outError = "flag --" + flag.name + " maximum is " + std::to_string(flag.maxValue) + ", got: " + rawValue;
            return false;
        }
        return true;
    }

    case FlagType::Float: {
        char* end = nullptr;
        double val = std::strtod(rawValue.c_str(), &end);
        // NaN compares false against every bound, and inf (typed, or 1e999 overflowing) sails past a
        // max check on one side: a non-finite value is not a number an agent can mean here.
        if (!std::isfinite(val)) {
            outError = "flag --" + flag.name + " requires a finite number, got: " + rawValue;
            return false;
        }
        if (end == rawValue.c_str() || *end != '\0') {
            outError = "flag --" + flag.name + " requires a number, got: " + rawValue;
            return false;
        }
        if (!std::isnan(flag.minValue) && val < flag.minValue) {
            outError = "flag --" + flag.name + " minimum is " + std::to_string(flag.minValue) + ", got: " + rawValue;
            return false;
        }
        if (!std::isnan(flag.maxValue) && val > flag.maxValue) {
            outError = "flag --" + flag.name + " maximum is " + std::to_string(flag.maxValue) + ", got: " + rawValue;
            return false;
        }
        return true;
    }

    case FlagType::Bool: {
        std::string lower;
        lower.reserve(rawValue.size());
        for (char c : rawValue) lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        if (lower != "true" && lower != "false" && lower != "1" && lower != "0" && lower != "yes" && lower != "no") {
            outError = "flag --" + flag.name + " requires a boolean (true/false/1/0), got: " + rawValue;
            return false;
        }
        return true;
    }
    }

    return true;
}


bool CommandParser::describeCreated(const ICommand& cmd, CommandResult& out) {
    // CommandHistory::pushAndExecute swallows a throwing execute(), so each
    // branch confirms the object exists before reporting it.
    const auto created = [&](uint64_t numericId, std::string text, const char* kind, std::string message) {
        out.createdId = numericId;
        out.createdIdText = std::move(text);
        out.createdKind = kind;
        out.hasCreatedId = true;
        out.message = std::move(message);
        return true;
    };
    const auto failed = [&](std::string message) {
        out.message = std::move(message);
        return false;
    };
    if (const auto* clone = dynamic_cast<const ClonePatternCommand*>(&cmd)) {
        if (!clone->getClonedPatternId().isValid()) return failed("failed to clone pattern");
        const uint64_t pid = clone->getClonedPatternId().value;
        return created(pid, {}, "pattern", "cloned pattern -> " + std::to_string(pid));
    }
    // add_effect: the slot is how the effect is addressed afterwards.
    if (const auto* addEffect = dynamic_cast<const AddEffectCommand*>(&cmd)) {
        if (!addEffect->wasExecuted()) return failed("failed to add effect");
        const auto slot = static_cast<uint64_t>(addEffect->getSlotIndex());
        return created(slot, {}, "slot", "added effect in slot " + std::to_string(slot));
    }
    if (const auto* addUnit = dynamic_cast<const AddUnitCommand*>(&cmd)) {
        const UnitID unit = addUnit->getCreatedUnitId();
        if (unit == UnitID{0}) return failed("failed to add unit");
        return created(static_cast<uint64_t>(unit), {}, "unit", "added unit " + std::to_string(unit));
    }
    if (const auto* addTrack = dynamic_cast<const CreateTrackWithLaneCommand*>(&cmd)) {
        const uint32_t channel = addTrack->getChannelId();
        if (addTrack->getTrackId() == 0 || channel == 0) return failed("failed to add track");
        return created(channel, {}, "track", "added track " + std::to_string(channel));
    }
    if (const auto* addChannel = dynamic_cast<const AddChannelCommand*>(&cmd)) {
        const uint32_t channel = addChannel->getCreatedChannelId();
        if (channel == 0) return failed("failed to add channel");
        return created(channel, {}, "channel", "added channel " + std::to_string(channel));
    }
    if (const auto* lane = dynamic_cast<const CreateLaneCommand*>(&cmd)) {
        if (!lane->getLaneId().isValid()) return failed("failed to add lane");
        return created(0, lane->getLaneId().toString(), "lane", "added lane " + lane->getLaneId().toString());
    }
    const auto clip = [&](ClipInstanceID id, const char* what) {
        if (!id.isValid()) return failed(std::string("failed to ") + what);
        return created(0, id.toString(), "clip", std::string(what) + " -> " + id.toString());
    };
    if (const auto* imported = dynamic_cast<const ImportAudioClipCommand*>(&cmd))
        return clip(imported->getClipId(), "add clip");
    if (const auto* dup = dynamic_cast<const DuplicateClipCommand*>(&cmd))
        return clip(dup->getDuplicateId(), "duplicate clip");
    if (const auto* arranged = dynamic_cast<const ArrangePatternCommand*>(&cmd))
        return clip(arranged->getClipId(), "arrange pattern");
    // set_effect_param: report the value the plugin now displays, so a caller
    // that set "3.5k" learns it landed on "3.5kHz" without a follow-up query.
    if (const auto* setParam = dynamic_cast<const SetEffectParamCommand*>(&cmd)) {
        out.displayText = setParam->displayValue();
        if (!out.displayText.empty()) out.message = "set to " + out.displayText;
    }
    return true;
}

} // namespace Audio
} // namespace Aestra

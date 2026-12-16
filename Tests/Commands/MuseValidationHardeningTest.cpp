// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// MuseValidationHardeningTest — hostile numbers and hostile strings at the agent surface (#1485, #1486):
//   * CommandParser validation rejects non-finite floats (NaN compares false against every bound, so it
//     used to sail through min/max checks) and strtol-overflowing integers.
//   * SessionLog escapes every caller-controlled string, so a forged quote cannot inject JSON fields.

#include "Commands/CommandParser.h"
#include "Commands/CommandRegistry.h"
#include "Commands/MuseService.h"
#include "Commands/SessionLog.h"
#include "Core/AudioEngine.h"
#include "Core/ProjectTempo.h"
#include "Models/TrackManager.h"

#include "AestraJSON.h"
#include "../Support/TestTempDirectory.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <unordered_map>

using namespace Aestra;
using namespace Aestra::Audio;

namespace {

int g_failures = 0;

void check(bool condition, const std::string& label) {
    if (condition) {
        std::cout << "PASS: " << label << "\n";
    } else {
        std::cout << "FAIL: " << label << "\n";
        ++g_failures;
    }
}

} // namespace

int main() {
    const Tests::ScopedTempDirectory tempDirScope{"MuseValidationHardening"};
    auto trackManager = std::make_shared<TrackManager>();
    trackManager->getUnitManager().setPatternManager(&trackManager->getPatternManager());

    AudioEngine engine;
    engine.setSampleRate(48000);
    engine.setBufferConfig(4096, 2);
    MuseService::wireHeadlessEngine(trackManager, engine);
    if (!engine.initialize()) {
        std::cout << "FAIL: engine initialize\n";
        return 1;
    }
    CommandRegistry::initialize();

    CommandParser parser;
    CommandContext ctx{&engine, trackManager.get()};
    CommandHistory history;

    const auto builds = [&](const char* verb, std::unordered_map<std::string, std::string> flags,
                            CommandStatus& status, std::string& message) {
        return parser.buildValidated(verb, flags, status, message, ctx);
    };

    {   // NaN: every `<`/`>` bound comparison against NaN is false, so it used to pass validation.
        CommandStatus status = CommandStatus::Success;
        std::string message;
        auto cmd = builds("set_bpm", {{"value", "nan"}}, status, message);
        check(!cmd && status == CommandStatus::ValidationError, "set_bpm value=nan is rejected at validation");
    }
    {   // Overflow to infinity (1e999) and the literal inf are not finite numbers either.
        CommandStatus status = CommandStatus::Success;
        std::string message;
        check(!builds("set_bpm", {{"value", "inf"}}, status, message) && status == CommandStatus::ValidationError,
              "set_bpm value=inf is rejected at validation");
        status = CommandStatus::Success;
        check(!builds("set_bpm", {{"value", "1e999"}}, status, message) && status == CommandStatus::ValidationError,
              "set_bpm value=1e999 is rejected at validation");
    }
    {   // An ordinary in-range value still builds.
        CommandStatus status = CommandStatus::Success;
        std::string message;
        auto cmd = builds("set_bpm", {{"value", "120"}}, status, message);
        check(cmd != nullptr, "set_bpm value=120 builds");
    }
    {   // strtol overflow on an unbounded Int flag saturated to LONG_MAX and passed.
        CommandStatus status = CommandStatus::Success;
        std::string message;
        auto cmd = builds("delete_track", {{"track", "999999999999999999999999999999999999999"}}, status, message);
        check(!cmd && status == CommandStatus::ValidationError,
              "delete_track track=<overflow> is rejected at validation");
    }

    {   // changeProjectTempo: an unusable tempo must not be written anywhere. The engine and playlist
        // already guard; the timeline clock did not, so bpm=0 poisoned the tempo map while the other
        // two kept the old value (sweep probe, 15 Dec 2026).
        const double bpmBefore = trackManager->getPlaylistModel().getBPM();
        const double clockBefore = trackManager->getTimelineClock().getCurrentTempo();
        changeProjectTempo(engine, trackManager.get(), 0.0f);
        check(trackManager->getPlaylistModel().getBPM() == bpmBefore &&
                  trackManager->getTimelineClock().getCurrentTempo() == clockBefore,
              "tempo 0 changes nothing anywhere");
        changeProjectTempo(engine, trackManager.get(), std::numeric_limits<float>::quiet_NaN());
        check(trackManager->getPlaylistModel().getBPM() == bpmBefore &&
                  trackManager->getTimelineClock().getCurrentTempo() == clockBefore,
              "tempo NaN changes nothing anywhere");
        changeProjectTempo(engine, trackManager.get(), 140.0f);
        check(trackManager->getPlaylistModel().getBPM() == 140.0 &&
                  trackManager->getTimelineClock().getCurrentTempo() == 140.0,
              "a valid tempo still applies everywhere");
    }

    {   // SessionLog: a forged field in the raw input must stay inert text inside the JSON string.
        const std::string logPath = (tempDirScope.path() / "session.jsonl").string();
        CommandResult result;
        result.status = CommandStatus::Success;
        result.commandId = 7;
        result.verb = "set_bpm\"";
        result.executionMs = 1.5;
        const std::string raw = "x\", \"forged\": true, \"tail\": \"\nnext line";
        {
            SessionLog log(logPath);
            log.append(result, {{"ke\"y", "va\"l\\ue\n"}}, raw);
        }
        std::ifstream in(logPath, std::ios::binary);
        const std::string contents((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        bool consumedAll = false;
        const JSON parsed = JSON::parseStrict(contents, consumedAll);
        check(consumedAll && parsed.isObject(), "the session record parses as one JSON document");
        check(!parsed.has("forged"), "no forged top-level field was injected");
        check(parsed["cmd"].asString() == result.verb, "the verb round-trips exactly");
        check(parsed["raw"].asString() == raw, "the raw input round-trips exactly (quote and newline included)");
        check(parsed["args"].isObject() && parsed["args"]["ke\"y"].asString() == "va\"l\\ue\n",
              "argument keys and values round-trip exactly");
    }

    if (g_failures == 0) {
        std::cout << "MuseValidationHardeningTest: all checks passed\n";
        return 0;
    }
    std::cout << g_failures << " check(s) failed\n";
    return 1;
}

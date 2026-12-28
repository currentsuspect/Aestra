// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// QA campaign (Dec 2026) regressions for the smaller Muse state findings. Each case is the minimised
// repro from the campaign's state fuzzer (MuseStateFuzzTest); see docs/testing/adversarial-qa-report.md.
//
//   QA-002  play/stop are recorded as undo steps and wipe the redo stack.
//           add_track, undo, play, stop, redo -> redo must still restore the track.
//   QA-003  add_lane creates a lane with no owning track; save+load then invents track 1.
//           add_lane, save, load -> the reloaded project must equal the saved one.
//   QA-005  delete_pattern on a unit's default pattern leaves defaultPatternId dangling.
//           add_unit, add_unit, delete_pattern 2, save, load -> the reloaded project must equal the saved one.
//   QA-006  a batch refused at execution time leaves load_sample's sampler plugin on the unit, with no undo step.
//           add_unit, batch[load_sample, arrange_pattern on a missing lane] -> project unchanged.
//   QA-007  names longer than the save verifier's 4096-byte limit are accepted, then every save fails.
//           add_unit, rename_pattern with 4097 bytes -> either the rename is refused or the save succeeds.
//
// Run one case with its id as the argument (e.g. QaMuseStateRegressionTest QA-002); no argument runs all.

#include "../../Source/Core/ProjectSerializer.h"
#include "AudioEngine.h"
#include "Commands/CommandRegistry.h"
#include "Commands/MuseService.h"
#include "Models/TrackManager.h"
#include "Plugin/PluginManager.h"
#include "AestraJSON.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <vector>

using namespace Aestra::Audio;
namespace fs = std::filesystem;

namespace {

int g_failures = 0;

void check(bool cond, const std::string& what) {
    std::cout << (cond ? "  ok   " : "  FAIL ") << what << "\n";
    if (!cond)
        ++g_failures;
}

std::shared_ptr<TrackManager> makeManager() {
    auto tm = std::make_shared<TrackManager>();
    tm->setOutputSampleRate(48000);
    tm->setInputSampleRate(48000);
    tm->setInputChannelCount(0);
    tm->getUnitManager().setPatternManager(&tm->getPatternManager());
    tm->getPlaylistModel().setPatternManager(&tm->getPatternManager());
    return tm;
}

struct Rig {
    std::shared_ptr<TrackManager> tm = makeManager();
    AudioEngine engine;
    std::unique_ptr<MuseService> service;
    Rig() {
        engine.setSampleRate(48000);
        engine.setBufferConfig(256, 2);
        MuseService::wireHeadlessEngine(tm, engine);
        engine.initialize();
        service = std::make_unique<MuseService>(tm.get(), &engine);
    }
    // Setup steps must succeed: a refused setup step is a harness failure, never a silent pass.
    Aestra::JSON run(const std::string& line, bool setup = true) {
        const std::string out = service->handleRequest(line);
        std::cout << "    " << line.substr(0, 110) << "\n      -> " << out.substr(0, 150) << "\n";
        Aestra::JSON resp = Aestra::JSON::parse(out);
        if (setup)
            check(resp.has("status") && resp["status"].asString() == "ok", "setup step accepted");
        return resp;
    }
};

// Serialized project without the integrity hash, which changes with any byte.
std::string snapshot(const std::shared_ptr<TrackManager>& tm) {
    std::string text;
    try {
        auto r = ProjectSerializer::serialize(tm, tm->getPlaylistModel().getBPM(), 0.0, 2);
        text = r.ok ? r.contents : "<serialize failed>";
    } catch (const std::exception& e) {
        return std::string("<serialize threw: ") + e.what() + ">";
    }
    std::istringstream in(text);
    std::string line, out;
    while (std::getline(in, line))
        if (line.find("\"hash\":") == std::string::npos)
            out += line + "\n";
    return out;
}

struct TempDir {
    fs::path path;
    TempDir() {
        std::random_device rd;
        path = fs::temp_directory_path() / ("Aestra_tests") / ("QaMuseState_" + std::to_string(rd()));
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

void writeTone(const fs::path& p) {
    const uint32_t frames = 4800, rate = 48000;
    std::ofstream f(p, std::ios::binary);
    auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    f.write("RIFF", 4);
    u32(36 + frames * 2);
    f.write("WAVEfmt ", 8);
    u32(16);
    u16(1);
    u16(1);
    u32(rate);
    u32(rate * 2);
    u16(2);
    u16(16);
    f.write("data", 4);
    u32(frames * 2);
    for (uint32_t i = 0; i < frames; ++i)
        u16(static_cast<uint16_t>(static_cast<int16_t>((i % 100) * 160 - 8000)));
}

// Saves, loads into a fresh manager, and reports whether the reloaded project equals the saved one.
bool roundTrips(const std::shared_ptr<TrackManager>& tm, std::string& why) {
    TempDir dir;
    const fs::path file = dir.path / "rt.aes";
    const std::string saved = snapshot(tm);
    if (!ProjectSerializer::save(file.string(), tm, tm->getPlaylistModel().getBPM(), 0.0)) {
        why = "(save failed)";
        return false;
    }
    auto fresh = makeManager();
    auto res = ProjectSerializer::load(file.string(), fresh);
    if (!res.ok) {
        why = "(load failed: " + res.errorMessage + ")";
        return false;
    }
    const std::string reloaded = snapshot(fresh);
    if (reloaded == saved)
        return true;
    // First differing line, for the log.
    std::istringstream a(saved), b(reloaded);
    std::string la, lb;
    while (std::getline(a, la) && std::getline(b, lb))
        if (la != lb)
            break;
    why = "(first difference: saved '" + la + "' reloaded '" + lb + "')";
    return false;
}

void qa002() {
    std::cout << "QA-002: play/stop must not wipe the redo history\n";
    Rig r;
    r.run(R"({"id":1,"verb":"add_track","args":{}})");
    r.run(R"({"id":2,"verb":"undo","args":{}})");
    r.run(R"({"id":3,"verb":"play","args":{}})");
    r.run(R"({"id":4,"verb":"stop","args":{}})");
    auto redo = r.run(R"({"id":5,"verb":"redo","args":{}})", false);
    check(redo.has("status") && redo["status"].asString() == "ok", "redo after play/stop still restores the track");
}

void qa003() {
    std::cout << "QA-003: a lane added on its own survives save+load unchanged\n";
    Rig r;
    r.run(R"({"id":1,"verb":"add_lane","args":{}})");
    std::string why;
    const bool ok = roundTrips(r.tm, why);
    check(ok, "reloaded project equals the saved one " + why);
}

void qa005() {
    std::cout << "QA-005: deleting a unit's default pattern leaves no dangling reference\n";
    Rig r;
    r.run(R"({"id":1,"verb":"add_unit","args":{}})");
    r.run(R"({"id":2,"verb":"add_unit","args":{}})");
    r.run(R"({"id":3,"verb":"delete_pattern","args":{"pattern":2}})");
    std::string why;
    const bool ok = roundTrips(r.tm, why);
    check(ok, "reloaded project equals the saved one " + why);
}

void qa006() {
    std::cout << "QA-006: a refused batch leaves the project as it was\n";
    TempDir dir;
    const fs::path tone = dir.path / "tone.wav";
    writeTone(tone);
    Rig r;
    r.run(R"({"id":1,"verb":"add_unit","args":{}})");
    const std::string before = snapshot(r.tm);
    const size_t undoBefore = r.tm->getCommandHistory().getUndoStack().size();
    Aestra::JSON cmd = Aestra::JSON::object();
    cmd.set("id", Aestra::JSON(2.0));
    cmd.set("verb", Aestra::JSON(std::string("batch")));
    Aestra::JSON load = Aestra::JSON::object();
    load.set("verb", Aestra::JSON(std::string("load_sample")));
    Aestra::JSON loadArgs = Aestra::JSON::object();
    loadArgs.set("unit", Aestra::JSON(1.0));
    loadArgs.set("file", Aestra::JSON(tone.string()));
    load.set("args", loadArgs);
    Aestra::JSON arrange = Aestra::JSON::object();
    arrange.set("verb", Aestra::JSON(std::string("arrange_pattern")));
    Aestra::JSON arrangeArgs = Aestra::JSON::object();
    arrangeArgs.set("pattern", Aestra::JSON(1.0));
    arrangeArgs.set("start", Aestra::JSON(0.0));
    arrangeArgs.set("track", Aestra::JSON(5.0));
    arrange.set("args", arrangeArgs);
    Aestra::JSON commands = Aestra::JSON::array();
    commands.push(load);
    commands.push(arrange);
    Aestra::JSON args = Aestra::JSON::object();
    args.set("commands", commands);
    cmd.set("args", args);
    auto resp = r.run(cmd.toString(), false);
    check(resp.has("status") && resp["status"].asString() != "ok", "the batch is refused (lane 5 does not exist)");
    check(snapshot(r.tm) == before, "the refused batch left the project unchanged");
    check(r.tm->getCommandHistory().getUndoStack().size() == undoBefore, "the refused batch left no undo step");
}

void qa007() {
    std::cout << "QA-007: a name the model accepts must not block saving\n";
    Rig r;
    r.run(R"({"id":1,"verb":"add_unit","args":{}})");
    const std::string longName(4097, 'A');
    auto resp =
        r.run(R"({"id":2,"verb":"rename_pattern","args":{"pattern":1,"name":")" + longName + R"("}})", false);
    const bool refused = !(resp.has("status") && resp["status"].asString() == "ok");
    TempDir dir;
    const bool saved =
        ProjectSerializer::save((dir.path / "long.aes").string(), r.tm, r.tm->getPlaylistModel().getBPM(), 0.0);
    check(refused || saved, std::string("rename refused or save succeeds (rename ") + (refused ? "refused" : "accepted") +
                                ", save " + (saved ? "ok" : "failed") + ")");
}

} // namespace

int main(int argc, char** argv) {
    PluginManager::getInstance().initialize();
    CommandRegistry::initialize();
    const std::vector<std::pair<std::string, std::function<void()>>> cases = {
        {"QA-002", qa002}, {"QA-003", qa003}, {"QA-005", qa005}, {"QA-006", qa006}, {"QA-007", qa007}};
    const std::string only = argc > 1 ? argv[1] : "";
    bool ran = false;
    for (const auto& [id, fn] : cases) {
        if (!only.empty() && only != id)
            continue;
        fn();
        ran = true;
    }
    if (!ran) {
        std::cerr << "unknown case: " << only << "\n";
        return 2;
    }
    std::cout << (g_failures ? "FAILED: " : "PASSED: ") << g_failures << " failing check(s)\n";
    return g_failures ? 1 : 0;
}

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// QA campaign finding QA-001 (Dec 2026): undo/redo of a note edit whose pattern no longer exists makes
// PatternManager::applyPatch -> getOrCreatePattern mint an empty "ghost" pattern (payload = monostate).
// ProjectSerializer::serialize then calls std::get<MidiPayload> on it and throws std::bad_variant_access,
// so every save and autosave of that session fails by exception from then on.
//
// Two routes reach it:
//   1. Muse: clone_pattern -> add_notes on the clone -> undo, undo -> redo, redo. ClonePatternCommand's redo
//      mints a fresh id (documented), so the add_notes redo patches the old id.
//   2. The app: edit notes in a pattern (EditPatternNotesCommand, pushed already executed), delete that pattern
//      with the Pattern Browser's Delete button (PatternManager::removePattern, not undoable), then undo.
//      Route 2 is driven here through the same model calls the panel makes; the click itself is not run.
//
// Expected: the project stays serializable after any undo/redo sequence, and no pattern without a payload appears.

#include "../../Source/Core/ProjectSerializer.h"
#include "AudioEngine.h"
#include "Commands/CommandRegistry.h"
#include "Commands/EditPatternNotesCommand.h"
#include "Commands/MuseService.h"
#include "Models/TrackManager.h"
#include "Plugin/PluginManager.h"

#include <exception>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace Aestra::Audio;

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

// Serializes and reports whether it worked, catching the exception the bug throws.
bool serializes(const std::shared_ptr<TrackManager>& tm, std::string& why) {
    try {
        auto r = ProjectSerializer::serialize(tm, 120.0, 0.0, 0);
        why = r.ok ? "" : "serialize returned ok=false";
        return r.ok;
    } catch (const std::exception& e) {
        why = std::string("serialize threw: ") + e.what();
        return false;
    }
}

size_t ghostPatterns(TrackManager& tm) {
    size_t n = 0;
    for (const auto& p : tm.getPatternManager().getAllPatterns())
        if (p && !p->isMidi() && !p->isAudio())
            ++n;
    return n;
}

void museRoute() {
    std::cout << "Route 1: Muse clone_pattern + add_notes, undo twice, redo twice\n";
    auto tm = makeManager();
    AudioEngine engine;
    engine.setSampleRate(48000);
    engine.setBufferConfig(256, 2);
    MuseService::wireHeadlessEngine(tm, engine);
    engine.initialize();
    MuseService service(tm.get(), &engine);
    auto run = [&](const std::string& line) {
        const std::string resp = service.handleRequest(line);
        return resp.find("\"status\":\"ok\"") != std::string::npos;
    };
    auto notesIn = [&](uint64_t id) -> long {
        const PatternSource* p = tm->getPatternManager().getPattern(PatternID{id});
        if (!p || !p->isMidi())
            return -1;
        return static_cast<long>(std::get<MidiPayload>(p->payload).notes.size());
    };
    check(run(R"({"id":1,"verb":"add_unit","args":{}})"), "add_unit succeeds");
    check(run(R"({"id":2,"verb":"clone_pattern","args":{"pattern":1}})"), "clone_pattern succeeds");
    check(run(R"({"id":3,"verb":"add_notes","args":{"pattern":2,"unit":1,"notes":"0,60,1;1,64,1"}})"),
          "add_notes on the clone succeeds");
    check(notesIn(2) == 2, "the clone holds the two notes");
    check(run(R"({"id":4,"verb":"undo","args":{}})"), "undo add_notes succeeds");
    check(run(R"({"id":5,"verb":"undo","args":{}})"), "undo clone succeeds");
    check(notesIn(2) == -1, "the clone is gone after undoing it");
    check(run(R"({"id":6,"verb":"redo","args":{}})"), "redo clone succeeds");
    check(run(R"({"id":7,"verb":"redo","args":{}})"), "redo add_notes succeeds");
    check(notesIn(2) == 2, "the redos bring the clone back, under its id, with both notes");
    std::string why;
    check(ghostPatterns(*tm) == 0, "no pattern without a payload after the redos");
    const bool ok = serializes(tm, why);
    check(ok, "project still serializes after the redos " + why);
}

void museBatchRoute() {
    std::cout << "Route 3: Muse batch of clone_pattern + add_notes, undo, redo\n";
    auto tm = makeManager();
    AudioEngine engine;
    engine.setSampleRate(48000);
    engine.setBufferConfig(256, 2);
    MuseService::wireHeadlessEngine(tm, engine);
    engine.initialize();
    MuseService service(tm.get(), &engine);
    auto run = [&](const std::string& line) {
        const std::string resp = service.handleRequest(line);
        return resp.find("\"status\":\"ok\"") != std::string::npos;
    };
    auto notesIn = [&](uint64_t id) -> long {
        const PatternSource* p = tm->getPatternManager().getPattern(PatternID{id});
        if (!p || !p->isMidi())
            return -1;
        return static_cast<long>(std::get<MidiPayload>(p->payload).notes.size());
    };
    check(run(R"({"id":1,"verb":"add_unit","args":{}})"), "add_unit succeeds");
    check(run(R"({"id":2,"verb":"batch","args":{"commands":[)"
              R"({"verb":"clone_pattern","args":{"pattern":1}},)"
              R"({"verb":"add_notes","args":{"pattern":2,"unit":1,"notes":"0,60,1;1,64,1"}}]}})"),
          "the batch succeeds");
    check(notesIn(2) == 2, "the batch's clone holds the two notes");
    check(run(R"({"id":3,"verb":"undo","args":{}})"), "undo the batch succeeds");
    check(notesIn(2) == -1, "the clone is gone after undoing the batch");
    check(run(R"({"id":4,"verb":"redo","args":{}})"), "redo the batch succeeds");
    check(notesIn(2) == 2, "redoing the batch brings the clone back, under its id, with both notes");
    check(ghostPatterns(*tm) == 0, "no pattern without a payload after the batch redo");
    std::string why;
    const bool ok = serializes(tm, why);
    check(ok, "project still serializes after the batch redo " + why);
}

void appRoute() {
    std::cout << "Route 2: note edit, Pattern Browser delete, undo\n";
    auto tm = makeManager();
    auto& pm = tm->getPatternManager();
    MidiPayload payload;
    const PatternID pat = pm.createMidiPattern("Hook", 4.0, payload);
    // The editor mutates first, then pushes the command as already executed.
    std::vector<MidiNote> before;
    std::vector<MidiNote> after(1);
    after[0].pitch = 60;
    after[0].durationBeats = 1.0;
    after[0].velocity = 0.8f;
    pm.applyPatch(pat, [&](PatternSource& p) { std::get<MidiPayload>(p.payload).notes = after; });
    tm->getCommandHistory().pushExecuted(std::make_shared<EditPatternNotesCommand>(pm, pat, before, after));
    // PatternBrowserPanel delete button: removePattern directly (pattern is not on the timeline).
    pm.removePattern(pat);
    tm->getCommandHistory().undo();
    std::string why;
    check(ghostPatterns(*tm) == 0, "no pattern without a payload after the undo");
    const bool ok = serializes(tm, why);
    check(ok, "project still serializes after the undo " + why);
}

} // namespace

int main() {
    Aestra::Audio::PluginManager::getInstance().initialize();
    CommandRegistry::initialize();
    museRoute();
    museBatchRoute();
    appRoute();
    std::cout << (g_failures ? "FAILED" : "PASSED") << " (" << g_failures << " failure(s))\n";
    return g_failures ? 1 : 0;
}

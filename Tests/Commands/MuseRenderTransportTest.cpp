// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// #1273: a Muse render is offline. render_song, verify_render and render_pattern drive the
// engine by hand and must leave the user's transport as they found it: playing stays playing
// at the same playhead and cue, paused stays paused, Arsenal playback keeps its pattern, and
// the pattern scheduler holds what live playback scheduled, not the render's set. A render is
// refused while a take is recording, in-process and before the app would hand it elsewhere.
#include "AestraJSON.h"
#include "Commands/CommandRegistry.h"
#include "Commands/MuseService.h"
#include "Core/AudioEngine.h"
#include "Models/TrackManager.h"
#include "Models/UnitManager.h"
#include "Plugin/PluginManager.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

using Aestra::Audio::AudioEngine;
using Aestra::Audio::CommandRegistry;
using Aestra::Audio::MuseService;
using Aestra::Audio::PatternID;
using Aestra::Audio::PatternPlaybackEngine;
using Aestra::Audio::TrackManager;
using Aestra::JSON;

namespace {

namespace fs = std::filesystem;
int g_failures = 0;

void check(bool condition, const std::string& label) {
    std::cout << (condition ? "PASS: " : "FAIL: ") << label << "\n";
    if (!condition)
        ++g_failures;
}

JSON call(MuseService& service, const std::string& request) {
    return JSON::parse(service.handleRequest(request));
}

std::string status(const JSON& response) {
    return response.has("status") ? response["status"].asString() : "<missing>";
}

std::string message(const JSON& response) {
    return response.has("message") ? response["message"].asString() : "";
}

// Paths go through JSON, never pasted into text: a Windows temp path has backslashes.
std::string request(double id, const std::string& verb, JSON args) {
    JSON req = JSON::object();
    req.set("id", JSON(id));
    req.set("verb", JSON(verb));
    req.set("args", args);
    return req.toString();
}

JSON fileArgs(const std::string& file) {
    JSON args = JSON::object();
    args.set("file", JSON(file));
    args.set("tail", JSON(0.0));
    return args;
}

std::string writeClickWav(const fs::path& path) {
    const uint32_t sampleRate = 48000;
    const uint32_t numFrames = 480;
    std::FILE* f = std::fopen(path.string().c_str(), "wb");
    if (!f)
        return "";
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f);
    u32(36 + numFrames * 2);
    std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16);
    u16(1);
    u16(1);
    u32(sampleRate);
    u32(sampleRate * 2);
    u16(2);
    u16(16);
    std::fwrite("data", 1, 4, f);
    u32(numFrames * 2);
    for (uint32_t i = 0; i < numFrames; ++i) {
        const int16_t s = (i % 2 == 0) ? 29000 : -29000;
        std::fwrite(&s, 2, 1, f);
    }
    std::fclose(f);
    return path.string();
}

// A sustained 220 Hz tone, long enough to outlast a held note.
std::string writeToneWav(const fs::path& path, uint32_t numFrames) {
    const uint32_t sampleRate = 48000;
    std::FILE* f = std::fopen(path.string().c_str(), "wb");
    if (!f)
        return "";
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f);
    u32(36 + numFrames * 2);
    std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16);
    u16(1);
    u16(1);
    u32(sampleRate);
    u32(sampleRate * 2);
    u16(2);
    u16(16);
    std::fwrite("data", 1, 4, f);
    u32(numFrames * 2);
    for (uint32_t i = 0; i < numFrames; ++i) {
        const auto s = static_cast<int16_t>(12000.0 * std::sin(2.0 * 3.14159265358979 * 220.0 * i / sampleRate));
        std::fwrite(&s, 2, 1, f);
    }
    std::fclose(f);
    return path.string();
}

// What the live app does between requests: the device callback runs blocks.
void pump(AudioEngine& engine, int blocks) {
    std::vector<float> buffer(512 * 2, 0.0f);
    for (int i = 0; i < blocks; ++i) {
        engine.processBlock(buffer.data(), nullptr, 512, 0.0);
        engine.performNonRealtimeMaintenance();
    }
}

using Schedule = std::vector<PatternPlaybackEngine::InstanceSnapshot>;

bool sameSchedule(const Schedule& a, const Schedule& b) {
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].patternId != b[i].patternId || a[i].instanceId != b[i].instanceId ||
            a[i].startBeat != b[i].startBeat || a[i].sourceStartBeat != b[i].sourceStartBeat ||
            a[i].sourceEndBeat != b[i].sourceEndBeat)
            return false;
    }
    return true;
}

// Everything about the live transport a render must not change.
struct LiveState {
    bool playing = false;
    bool paused = false;
    bool patternMode = false;
    double position = 0.0;
    double cue = 0.0;
    uint64_t arsenalPattern = 0;
    bool engineTransport = false;
    uint64_t engineSamplePos = 0;
    Schedule schedule;
};

LiveState capture(TrackManager& tm, AudioEngine& engine) {
    LiveState s;
    s.playing = tm.isPlaying();
    s.paused = tm.isPaused();
    s.patternMode = tm.isPatternMode();
    s.position = tm.getPosition();
    s.cue = tm.getPlayStartPosition();
    s.arsenalPattern = tm.scheduledArsenalPattern().value;
    s.engineTransport = engine.isTransportPlaying();
    s.engineSamplePos = engine.getGlobalSamplePos();
    s.schedule = tm.getPatternPlaybackEngine().snapshotInstances();
    return s;
}

void expectUnchanged(const LiveState& before, const LiveState& after, const std::string& what) {
    check(after.playing == before.playing, what + ": playing flag unchanged");
    check(after.paused == before.paused, what + ": paused flag unchanged");
    check(after.patternMode == before.patternMode, what + ": pattern mode unchanged");
    check(after.position == before.position,
          what + ": playhead unchanged (" + std::to_string(before.position) + " -> " +
              std::to_string(after.position) + ")");
    check(after.cue == before.cue, what + ": cue unchanged");
    check(after.arsenalPattern == before.arsenalPattern, what + ": Arsenal pattern unchanged");
    check(after.engineTransport == before.engineTransport, what + ": engine transport unchanged");
    check(after.engineSamplePos == before.engineSamplePos,
          what + ": engine playhead unchanged (" + std::to_string(before.engineSamplePos) + " -> " +
              std::to_string(after.engineSamplePos) + ")");
    check(sameSchedule(before.schedule, after.schedule),
          what + ": scheduler holds the live set again (" + std::to_string(before.schedule.size()) + " -> " +
              std::to_string(after.schedule.size()) + " instances)");
}

} // namespace

int main() {
    if (!Aestra::Audio::PluginManager::getInstance().initialize()) {
        std::cout << "FAIL: plugin manager initialize\n";
        return 1;
    }
    const fs::path dir = fs::temp_directory_path() / "muse_render_transport";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);

    auto tm = std::make_shared<TrackManager>();
    tm->getUnitManager().setPatternManager(&tm->getPatternManager());
    tm->setOutputSampleRate(48000.0);
    AudioEngine engine;
    engine.setSampleRate(48000);
    engine.setBufferConfig(4096, 2);
    MuseService::wireHeadlessEngine(tm, engine);
    if (!engine.initialize()) {
        std::cout << "FAIL: engine initialize\n";
        return 1;
    }
    CommandRegistry::initialize();
    MuseService service(tm.get(), &engine);

    // A 16-beat song: one 8-beat kick pattern arranged at beats 0 and 8.
    const std::string sample = writeClickWav(dir / "click.wav");
    check(!sample.empty(), "test sample written");
    JSON r = call(service, R"({"id": 1, "verb": "add_unit", "args": {"name": "Kick"}})");
    check(status(r) == "ok", "add unit");
    JSON load = JSON::object();
    load.set("unit", JSON(1.0));
    load.set("file", JSON(sample));
    r = call(service, request(2, "load_sample", load));
    check(status(r) == "ok", "load sample");
    r = call(service, R"({"id": 3, "verb": "set_steps", "args": {"pattern": 1, "unit": 1, "pitch": 60, )"
                      R"("steps": "x---x---x---x---x---x---x---x---"}})");
    check(status(r) == "ok", "kick row");
    r = call(service, R"({"id": 4, "verb": "arrange_pattern", "args": {"pattern": 1, "track": 0, "start": 0}})");
    check(status(r) == "ok", "arrange at beat 0");
    r = call(service, R"({"id": 5, "verb": "arrange_pattern", "args": {"pattern": 1, "track": 0, "start": 8}})");
    check(status(r) == "ok", "arrange at beat 8");

    const std::string out = (dir / "render.wav").string();
    JSON firstHalf = fileArgs(out);
    firstHalf.set("start", JSON(0.0));
    firstHalf.set("end", JSON(8.0));
    JSON pattern = fileArgs(out);
    pattern.set("pattern", JSON(1.0));

    // --- idle: the render still has every clip (the offline schedule is complete) ---
    {
        const LiveState before = capture(*tm, engine);
        r = call(service, request(10, "render_song", fileArgs(out)));
        check(status(r) == "ok", "idle render_song ok (" + message(r) + ")");
        check(status(r) == "ok" && r["result"]["peakDb"].asNumber() > -60.0, "idle render_song has the kicks");
        expectUnchanged(before, capture(*tm, engine), "idle render_song");
        check(tm->getPatternPlaybackEngine().snapshotInstances().empty(),
              "idle render_song leaves no instance of its own behind");
    }

    // --- playing at beat 10 (5 s at 120 BPM) ---------------------------------------
    tm->setPosition(5.0);
    tm->play();
    pump(engine, 4);
    check(tm->isPlaying() && engine.isTransportPlaying(), "transport playing from beat 10");
    {
        const LiveState before = capture(*tm, engine);
        // The render starts before the playhead, at a clip the live transport has already passed.
        r = call(service, request(11, "render_song", firstHalf));
        check(status(r) == "ok", "render_song while playing ok (" + message(r) + ")");
        check(status(r) == "ok" && r["result"]["peakDb"].asNumber() > -60.0,
              "render_song while playing renders the clip before the playhead");
        expectUnchanged(before, capture(*tm, engine), "render_song while playing");

        r = call(service, request(12, "verify_render", fileArgs(out)));
        check(status(r) == "ok" && r["result"]["verdict"].asString() == "pass",
              "verify_render while playing passes (" + message(r) + ")");
        expectUnchanged(before, capture(*tm, engine), "verify_render while playing");

        r = call(service, request(13, "render_pattern", pattern));
        check(status(r) == "ok", "render_pattern while playing ok (" + message(r) + ")");
        check(status(r) == "ok" && r["result"]["peakDb"].asNumber() > -60.0, "render_pattern has the kicks");
        expectUnchanged(before, capture(*tm, engine), "render_pattern while playing");

        // A clip drag moves the playlist on every motion and reschedules only on release. A
        // render in between hands back the schedule playback had, not one rebuilt from the
        // playlist with the drag's timing in it.
        const auto& live = tm->getScheduledTimelineInstances();
        // The one behind the playhead too: a loop or a seek can go back to it.
        const bool bothClips = live.size() == 2 && live[0].startBeat == 0.0 && live[1].startBeat == 8.0;
        check(bothClips, "the live set holds both clips, in song order");
        if (bothClips) {
            const auto clipId = live[1].clipId;
            tm->getPlaylistModel().setClipStartBeat(clipId, 12.0);
            const LiveState midDrag = capture(*tm, engine);
            check(sameSchedule(before.schedule, midDrag.schedule), "mid-drag: the scheduler still has the old timing");
            r = call(service, request(14, "render_song", fileArgs(out)));
            check(status(r) == "ok", "render_song mid-drag ok (" + message(r) + ")");
            expectUnchanged(midDrag, capture(*tm, engine), "render_song mid-drag");
            tm->getPlaylistModel().setClipStartBeat(clipId, 8.0);
        }
    }

    // --- paused at beat 10 -----------------------------------------------------------
    tm->pause();
    pump(engine, 2);
    check(tm->isPaused() && !tm->isPlaying(), "transport paused");
    {
        const LiveState before = capture(*tm, engine);
        r = call(service, request(20, "render_song", fileArgs(out)));
        check(status(r) == "ok", "render_song while paused ok");
        expectUnchanged(before, capture(*tm, engine), "render_song while paused");
        r = call(service, request(21, "render_pattern", pattern));
        check(status(r) == "ok", "render_pattern while paused ok");
        expectUnchanged(before, capture(*tm, engine), "render_pattern while paused");
    }
    tm->stop();
    pump(engine, 2);

    // --- a transport command still queued when the render starts -------------------------
    // The audio callback has not drained it yet. The render applies it first, so it neither
    // restores the state before it nor lets the command land in the middle of the render.
    tm->setPosition(5.0);
    tm->play();
    pump(engine, 4);
    tm->pause(); // queued, not applied
    r = call(service, request(22, "render_pattern", pattern));
    check(status(r) == "ok" && r["result"]["peakDb"].asNumber() > -60.0,
          "render_pattern with a pause queued has the kicks (" + message(r) + ")");
    check(tm->isPaused() && !engine.isTransportPlaying(), "a pause queued before render_pattern stays a pause");
    tm->stop();
    pump(engine, 2);
    tm->setPosition(5.0);
    tm->play(); // queued, not applied
    r = call(service, request(23, "render_pattern", pattern));
    check(status(r) == "ok" && r["result"]["peakDb"].asNumber() > -60.0,
          "render_pattern with a play queued has the kicks (" + message(r) + ")");
    check(tm->isPlaying() && engine.isTransportPlaying(), "a play queued before render_pattern keeps playing");
    r = call(service, request(24, "render_song", fileArgs(out)));
    check(status(r) == "ok" && tm->isPlaying() && engine.isTransportPlaying(),
          "render_song after it keeps playing too");
    tm->stop();
    pump(engine, 2);
    // A backlog longer than one block drains (16 commands): the pause behind it still lands.
    tm->setPosition(5.0);
    tm->play();
    pump(engine, 4);
    {
        Aestra::Audio::AudioQueueCommand playCmd;
        playCmd.type = Aestra::Audio::AudioQueueCommandType::SetTransportState;
        playCmd.value1 = 1.0f;
        playCmd.samplePos = Aestra::Audio::kTransportPreservePosition;
        for (int i = 0; i < 40; ++i)
            engine.commandQueue().push(playCmd);
    }
    tm->pause(); // queued behind 40 plays
    r = call(service, request(25, "render_pattern", pattern));
    check(status(r) == "ok", "render_pattern with a queued backlog ok (" + message(r) + ")");
    check(tm->isPaused() && !engine.isTransportPlaying(), "a pause queued behind a backlog stays a pause");
    tm->stop();
    pump(engine, 2);
    // Matching flags over a backlog: 16 pauses then a play, all still queued while playing. The
    // render must not apply the pauses mid-render, and the live playhead must not move.
    tm->setPosition(5.0);
    tm->play();
    pump(engine, 4);
    {
        const auto readAll = [](const std::filesystem::path& path) {
            std::ifstream in(path, std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        };
        r = call(service, request(26, "render_pattern", pattern));
        const std::string clean = readAll(out);
        check(status(r) == "ok" && !clean.empty(), "clean render_pattern while playing ok");

        // The metronome is for the person playing, never for the file.
        engine.loadMetronomeClicks(sample, sample);
        engine.setMetronomeEnabled(true);
        r = call(service, request(271, "render_pattern", pattern));
        check(status(r) == "ok" && readAll(out) == clean, "render_pattern leaves the metronome out of the file");
        check(engine.isMetronomeEnabled(), "render_pattern leaves the metronome on for the user");
        engine.setMetronomeEnabled(false);
        const uint64_t livePos = engine.getGlobalSamplePos();
        Aestra::Audio::AudioQueueCommand cmd;
        cmd.type = Aestra::Audio::AudioQueueCommandType::SetTransportState;
        cmd.samplePos = Aestra::Audio::kTransportPreservePosition;
        cmd.value1 = 0.0f;
        for (int i = 0; i < 16; ++i)
            engine.commandQueue().push(cmd);
        cmd.value1 = 1.0f;
        engine.commandQueue().push(cmd);
        r = call(service, request(27, "render_pattern", pattern));
        check(status(r) == "ok" && readAll(out) == clean,
              "render_pattern over a queued pause/play backlog renders the same audio");
        check(tm->isPlaying() && engine.isTransportPlaying(), "a pause/play backlog leaves it playing");
        check(engine.getGlobalSamplePos() == livePos, "draining the backlog doesn't move the live playhead (" +
                                                          std::to_string(livePos) + " -> " +
                                                          std::to_string(engine.getGlobalSamplePos()) + ")");

        // A live block that took 16 commands carries a 17th (a second transport command) to
        // its next block. The queue is then empty and the flags agree, but a seek is pending.
        pump(engine, 2);
        cmd.value1 = 1.0f;
        cmd.samplePos = Aestra::Audio::kTransportPreservePosition;
        for (int i = 0; i < 16; ++i)
            engine.commandQueue().push(cmd);
        const uint64_t seekPos = 3 * 48000;
        cmd.samplePos = seekPos;
        engine.commandQueue().push(cmd);
        pump(engine, 1);
        check(engine.commandQueue().empty() && engine.getGlobalSamplePos() != seekPos,
              "the seek is carried, not yet applied (queue empty " + std::to_string(engine.commandQueue().empty()) +
                  ", at " + std::to_string(engine.getGlobalSamplePos()) + ")");
        r = call(service, request(28, "render_pattern", pattern));
        check(status(r) == "ok" && readAll(out) == clean, "render_pattern with a carried seek renders the same audio");
        check(tm->isPlaying() && engine.isTransportPlaying() && engine.getGlobalSamplePos() == seekPos,
              "a carried seek lands before the render (" + std::to_string(engine.getGlobalSamplePos()) + ")");
    }
    tm->stop();
    pump(engine, 2);

    // --- a live start held for its schedule ------------------------------------------------
    // The app parks a play start (silent, playhead still) until its notes are queued. A render
    // that begins while a start is parked hands the playhead back where it was parked.
    engine.setHoldStartForSchedule(true);
    tm->setPosition(5.0);
    tm->play();
    {
        std::vector<float> block(512 * 2, 0.0f);
        engine.processBlock(block.data(), nullptr, 512, 0.0); // no maintenance yet: the notes are not queued
    }
    {
        const uint64_t heldPos = engine.getGlobalSamplePos();
        check(engine.isTransportPlaying() && heldPos == 5 * 48000,
              "the live start is parked at its playhead (" + std::to_string(heldPos) + ")");
        r = call(service, request(29, "render_song", fileArgs(out)));
        check(status(r) == "ok", "render_song while a start is parked ok (" + message(r) + ")");
        check(engine.getGlobalSamplePos() == heldPos, "a parked start keeps its playhead through render_song (" +
                                                          std::to_string(engine.getGlobalSamplePos()) + ")");
        r = call(service, request(32, "render_pattern", pattern));
        check(status(r) == "ok", "render_pattern after it ok (" + message(r) + ")");
        check(engine.getGlobalSamplePos() == heldPos,
              "and through render_pattern (" + std::to_string(engine.getGlobalSamplePos()) + ")");
    }
    engine.setHoldStartForSchedule(false);
    tm->stop();
    pump(engine, 2);

    // --- a timeline loop over beats 0-8 ----------------------------------------------------
    engine.setLoopRegion(0.0, 8.0);
    engine.setLoopEnabled(true);
    const uint64_t loopEnd = 8 * 24000;
    {
        // A seek placed exactly on the loop end plays on from it (the engine's rule for a placed
        // playhead). The render hands it back there, not folded into the loop.
        tm->setPosition(2.0);
        tm->play();
        pump(engine, 4);
        Aestra::Audio::AudioQueueCommand seek;
        seek.type = Aestra::Audio::AudioQueueCommandType::SetTransportState;
        seek.value1 = 1.0f;
        seek.samplePos = loopEnd;
        engine.commandQueue().push(seek);
        r = call(service, request(33, "render_pattern", pattern));
        check(status(r) == "ok", "render_pattern with a seek to the loop end queued ok (" + message(r) + ")");
        check(engine.getGlobalSamplePos() == loopEnd,
              "a seek to the loop end is handed back there (" + std::to_string(engine.getGlobalSamplePos()) + ")");
        pump(engine, 1);
        check(engine.getGlobalSamplePos() == loopEnd + 512,
              "and playback goes on from it (" + std::to_string(engine.getGlobalSamplePos()) + ")");
        tm->stop();
        pump(engine, 2);

        // A playhead that reached the loop end by playing wraps on its next block, render or not.
        tm->setPosition(0.0);
        tm->play();
        pump(engine, static_cast<int>(loopEnd / 512));
        check(engine.getGlobalSamplePos() == loopEnd,
              "the playhead played up to the loop end (" + std::to_string(engine.getGlobalSamplePos()) + ")");
        r = call(service, request(34, "render_pattern", pattern));
        check(status(r) == "ok", "render_pattern at the loop end ok (" + message(r) + ")");
        pump(engine, 1);
        check(engine.getGlobalSamplePos() == 512, "a playhead at the loop end still wraps after the render (" +
                                                      std::to_string(engine.getGlobalSamplePos()) + ")");

        // Played up to the loop end, then paused and played again there: a restart is a placed
        // playhead, which plays on from the loop end, render or not.
        const auto seekToLoopEnd = [&] {
            pump(engine, static_cast<int>((loopEnd - 512) / 512));
            check(engine.getGlobalSamplePos() == loopEnd,
                  "the playhead played up to the loop end again (" + std::to_string(engine.getGlobalSamplePos()) + ")");
            for (const float playing : {0.0f, 1.0f}) {
                Aestra::Audio::AudioQueueCommand edge;
                edge.type = Aestra::Audio::AudioQueueCommandType::SetTransportState;
                edge.value1 = playing;
                edge.samplePos = loopEnd;
                engine.commandQueue().push(edge);
            }
        };
        seekToLoopEnd();
        pump(engine, 1);
        check(engine.getGlobalSamplePos() == loopEnd + 512,
              "with no render, a restart on the loop end plays on from it (" +
                  std::to_string(engine.getGlobalSamplePos()) + ")");
        tm->stop();
        pump(engine, 2);
        tm->setPosition(0.0);
        tm->play();
        pump(engine, 1);
        seekToLoopEnd();
        r = call(service, request(41, "render_pattern", pattern));
        check(status(r) == "ok", "render_pattern with a restart on the loop end queued ok (" + message(r) + ")");
        pump(engine, 1);
        check(engine.getGlobalSamplePos() == loopEnd + 512,
              "a restart on the loop end still plays on from it after the render (" +
                  std::to_string(engine.getGlobalSamplePos()) + ")");
    }
    engine.setLoopEnabled(false);
    tm->stop();
    pump(engine, 2);

    // --- a render that fails before it starts, while a long note sounds ------------------------
    // The output folder does not exist, so the exporter gives up before rendering. The live
    // schedule must not have been replaced: putting it back would strike the sounding note again.
    {
        const std::string tone = writeToneWav(dir / "tone.wav", 48000 * 6);
        r = call(service, R"({"id": 35, "verb": "add_unit", "args": {"name": "Pad"}})");
        check(status(r) == "ok", "add pad unit");
        r = call(service, R"({"id": 36, "verb": "list_units", "args": {}})");
        double padUnit = 0.0;
        double padPattern = 0.0;
        const JSON& units = r["result"]["units"];
        for (size_t i = 0; i < units.size(); ++i) {
            if (units[i]["name"].asString() == "Pad") {
                padUnit = units[i]["id"].asNumber();
                padPattern = units[i]["defaultPatternId"].asNumber();
            }
        }
        check(padUnit > 0.0 && padPattern > 0.0, "pad unit and its pattern");
        JSON loadTone = JSON::object();
        loadTone.set("unit", JSON(padUnit));
        loadTone.set("file", JSON(tone));
        r = call(service, request(37, "load_sample", loadTone));
        check(status(r) == "ok", "load tone");
        JSON note = JSON::object();
        note.set("pattern", JSON(padPattern));
        note.set("unit", JSON(padUnit));
        note.set("pitch", JSON(60.0));
        note.set("start", JSON(0.0));
        note.set("duration", JSON(3.5));
        r = call(service, request(38, "add_note", note));
        check(status(r) == "ok", "long pad note (" + message(r) + ")");
        JSON arrange = JSON::object();
        arrange.set("pattern", JSON(padPattern));
        arrange.set("track", JSON(0.0));
        arrange.set("start", JSON(16.0));
        r = call(service, request(39, "arrange_pattern", arrange));
        check(status(r) == "ok", "arrange the pad at beat 16 (" + message(r) + ")");

        const fs::path missing = dir / "no_such_folder" / "render.wav";
        // Play from beat 17, inside the note, and listen to the blocks after an optional failed render.
        const auto listen = [&](const char* failingVerb, uint64_t seekTo = 0) {
            tm->stop();
            pump(engine, 2);
            tm->setPosition(8.5);
            tm->play();
            pump(engine, 8);
            if (seekTo > 0) {
                Aestra::Audio::AudioQueueCommand seek;
                seek.type = Aestra::Audio::AudioQueueCommandType::SetTransportState;
                seek.value1 = 1.0f;
                seek.samplePos = seekTo;
                engine.commandQueue().push(seek);
            }
            if (failingVerb) {
                r = call(service, request(70, failingVerb, fileArgs(missing.string())));
                check(status(r) != "ok", std::string(failingVerb) + " into a missing folder fails (" + status(r) +
                                             ": " + message(r) + ")");
            }
            std::vector<float> heard;
            std::vector<float> block(512 * 2, 0.0f);
            for (int i = 0; i < 8; ++i) {
                engine.processBlock(block.data(), nullptr, 512, 0.0);
                engine.performNonRealtimeMaintenance();
                heard.insert(heard.end(), block.begin(), block.end());
            }
            return heard;
        };
        const std::vector<float> reference = listen(nullptr);
        float peak = 0.0f;
        for (float v : reference)
            peak = std::max(peak, std::fabs(v));
        check(peak > 0.05f, "the long note is sounding (" + std::to_string(peak) + ")");
        check(listen(nullptr) == reference, "listening twice hears the same blocks");
        check(listen("render_song") == reference, "a render_song that fails before rendering leaves the note alone");
        check(listen("verify_render") == reference, "so does a verify_render that fails before rendering");

        // A seek still queued when the render fails: the render applied it, and live playback goes
        // on exactly as if the seek had reached the live callback, a start held for its schedule too.
        const uint64_t seekTo = 9 * 48000;
        for (const bool hold : {false, true}) {
            engine.setHoldStartForSchedule(hold);
            const std::string mode = hold ? " (start held for its schedule)" : "";
            const std::vector<float> seekReference = listen(nullptr, seekTo);
            for (const char* verb : {"render_song", "verify_render"}) {
                check(listen(verb, seekTo) == seekReference,
                      std::string(verb) + " that fails with a seek queued plays on as the seek would have" + mode);
            }
        }
        engine.setHoldStartForSchedule(false);
    }
    tm->stop();
    pump(engine, 2);

    // --- Arsenal playing pattern 1 ----------------------------------------------------
    tm->playPatternInArsenal(PatternID{1}, 0.0);
    engine.setPatternPlaybackMode(true, 8.0); // the app arms the engine side wherever it starts pattern playback
    pump(engine, 4);
    check(tm->isPlaying() && tm->isPatternMode(), "Arsenal playing");
    {
        const LiveState before = capture(*tm, engine);
        r = call(service, request(30, "render_song", fileArgs(out)));
        check(status(r) == "ok" && r["result"]["peakDb"].asNumber() > -60.0,
              "render_song during Arsenal playback renders the song");
        expectUnchanged(before, capture(*tm, engine), "render_song during Arsenal playback");
        check(engine.isPatternPlaybackMode(), "engine still in pattern mode after render_song");
        r = call(service, request(31, "render_pattern", pattern));
        check(status(r) == "ok", "render_pattern during Arsenal playback ok");
        expectUnchanged(before, capture(*tm, engine), "render_pattern during Arsenal playback");
        check(engine.isPatternPlaybackMode(), "engine still in pattern mode after render_pattern");
    }
    tm->stopArsenalPlayback(false);
    engine.setPatternPlaybackMode(false, 4.0);
    pump(engine, 2);

    // --- recording: every render verb is refused, the take keeps running ----------------
    tm->setInputChannelCount(1);
    tm->setMaxRecordingSeconds(5.0);
    tm->setRecordingProjectPath((dir / "take.aes").string());
    const auto laneId = tm->getPlaylistModel().createLane("Vox");
    auto* voxChannel = tm->addChannel("Vox");
    check(voxChannel != nullptr, "vox channel");
    voxChannel->setInputChannelIndex(0);
    const uint64_t voxTrack = tm->createTrack(laneId, "Vox", voxChannel->getChannelId());
    tm->setTrackArmed(voxTrack, true);
    tm->record();
    tm->onTransportStateApplied(true, 0, 48000.0);
    check(tm->isRecording(), "take recording");
    // The app stops the device stream around a render (setOfflineRenderStreamHooks). A refused
    // render must not: stopping the stream would interrupt the take.
    int streamPauses = 0;
    int streamResumes = 0;
    service.setOfflineRenderStreamHooks(
        [&streamPauses] {
            ++streamPauses;
            return true;
        },
        [&streamResumes] { ++streamResumes; });
    {
        // Built separately: copying a JSON value shares it. The arguments only have to get as far as the
        // refusal, which comes before they are read.
        const auto clipArgs = [&out](bool withFile) {
            JSON args = JSON::object();
            JSON ids = JSON::array();
            ids.push(JSON("0"));
            args.set("clips", ids);
            if (withFile)
                args.set("file", JSON(out));
            return args;
        };
        const struct {
            const char* verb;
            JSON args;
        } verbs[] = {{"render_song", fileArgs(out)},
                     {"verify_render", fileArgs(out)},
                     {"render_pattern", pattern},
                     {"render_bounce", clipArgs(true)},
                     {"bounce_in_place", clipArgs(false)}};
        double id = 40;
        for (const auto& v : verbs) {
            fs::remove(out, ec);
            r = call(service, request(id++, v.verb, v.args));
            check(status(r) == "execution_error" && message(r).find("recording") != std::string::npos,
                  std::string(v.verb) + " refused while recording (" + status(r) + ": " + message(r) + ")");
            check(!fs::exists(out), std::string(v.verb) + " wrote no file while recording");
            check(tm->isRecording(), std::string(v.verb) + ": the take is still recording");
        }

        // The app hands renders to a helper process (FD-104). That must not happen during a
        // take either: the refusal comes first.
        bool offloaded = false;
        service.setRenderOffload([&offloaded](const std::string&, const std::string&, MuseService::Reply reply) {
            offloaded = true;
            reply(R"({"status": "ok"})");
            return true;
        });
        std::string deferredReply;
        service.handleRequestDeferred(request(50, "render_song", fileArgs(out)),
                                      [&deferredReply](std::string s) { deferredReply = std::move(s); });
        check(!offloaded, "a render is not handed to the helper while recording");
        const JSON deferred = deferredReply.empty() ? JSON::object() : JSON::parse(deferredReply);
        check(status(deferred) == "execution_error", "the deferred path refuses it (" + deferredReply + ")");
        service.setRenderOffload({});
        check(streamPauses == 0 && streamResumes == 0,
              "no refused render stopped the device stream (" + std::to_string(streamPauses) + " pauses, " +
                  std::to_string(streamResumes) + " resumes)");
    }
    tm->record(); // disarm: finalize the take
    check(!tm->isRecording(), "take finished");
    r = call(service, request(60, "render_song", fileArgs(out)));
    check(status(r) == "ok", "render_song works again once the take is finished");
    check(streamPauses == 1 && streamResumes == 1, "a render that runs still stops and restarts the stream");
    service.setOfflineRenderStreamHooks({}, {});

    fs::remove_all(dir, ec);
    if (g_failures > 0) {
        std::cout << "MuseRenderTransportTest: " << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "MuseRenderTransportTest: all checks passed\n";
    return 0;
}

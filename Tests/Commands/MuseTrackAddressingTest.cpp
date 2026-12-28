// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// MuseTrackAddressingTest — #1042: list_tracks gave each track an `id` that track verbs do not accept, so an agent
// echoing it edited the wrong track. Each entry now carries `track`, the exact value track verbs take.

#include "Commands/CommandRegistry.h"
#include "Commands/MuseGrammar.h"
#include "Commands/MuseService.h"
#include "Core/AudioEngine.h"
#include "Models/TrackManager.h"

#include "AestraJSON.h"

#include <cmath>
#include <iostream>
#include <memory>
#include <string>

using Aestra::JSON;
using Aestra::Audio::AudioEngine;
using Aestra::Audio::CommandRegistry;
using Aestra::Audio::MuseService;
using Aestra::Audio::TrackManager;

namespace {
int g_failures = 0;
void check(bool cond, const std::string& what) {
    std::cout << (cond ? "PASS: " : "FAIL: ") << what << "\n";
    if (!cond)
        ++g_failures;
}
int g_id = 1;
JSON call(MuseService& s, const std::string& verb, const std::string& args) {
    return JSON::parse(s.handleRequest("{\"id\": " + std::to_string(g_id++) + ", \"verb\": \"" + verb +
                                       "\", \"args\": {" + args + "}}"));
}
} // namespace

int main() {
    auto tracks = std::make_shared<TrackManager>();
    AudioEngine engine;
    engine.setSampleRate(48000);
    MuseService::wireHeadlessEngine(tracks, engine);
    CommandRegistry::initialize();
    MuseService s(tracks.get(), &engine);

    for (const char* name : {"ALPHA", "BRAVO", "CHARLIE"})
        call(s, "add_track", std::string("\"name\": \"") + name + "\"");

    // An agent reads ALPHA's handle and passes it straight back.
    JSON list = call(s, "list_tracks", "");
    JSON alpha;
    for (size_t i = 0; i < list["result"]["tracks"].size(); ++i)
        if (list["result"]["tracks"][i]["name"].asString() == "ALPHA")
            alpha = list["result"]["tracks"][i];
    check(alpha.has("track"), "list_tracks gives each track a `track` handle");
    const std::string handle = alpha.has("track") ? std::to_string(static_cast<long long>(alpha["track"].asNumber())) : "-1";
    call(s, "set_volume", "\"track\": " + handle + ", \"value\": 0.25");

    list = call(s, "list_tracks", "");
    bool alphaChanged = false, othersUntouched = true;
    for (size_t i = 0; i < list["result"]["tracks"].size(); ++i) {
        JSON t = list["result"]["tracks"][i];
        const bool isAlpha = t["name"].asString() == "ALPHA";
        const bool changed = std::abs(t["volume"].asNumber() - 0.25) < 1e-6;
        if (isAlpha) alphaChanged = changed;
        else if (changed) othersUntouched = false;
    }
    check(alphaChanged && othersUntouched, "echoing `track` into set_volume edits ALPHA and nothing else");

    // The schema says which field to pass back, and that plain `play` is not the UI's Play button (#1000).
    const std::string schema = Aestra::Audio::MuseGrammar::schemaToJsonString();
    check(schema.find("transport.play") != std::string::npos, "the play verb points agents at transport.play");

    // "Add a track" adds a track (owner, 22 Dec): the row the + Track button makes, not a mixer channel alone.
    {
        auto tm = std::make_shared<TrackManager>();
        AudioEngine eng;
        eng.setSampleRate(48000);
        MuseService::wireHeadlessEngine(tm, eng);
        MuseService m(tm.get(), &eng);
        auto& playlist = tm->getPlaylistModel();
        const auto ok = [&](const std::string& verb, const std::string& args) {
            return call(m, verb, args)["status"].asString() == "ok";
        };
        const auto row = [&](size_t i) { return playlist.getLane(playlist.getLaneId(i)); };

        call(m, "add_track", "\"name\": \"Keys\"");
        check(playlist.getLaneCount() == 1 && tm->getTracks().size() == 1 && tm->getChannelCount() == 1,
              "add_track makes one row, one track and one channel");
        check(row(0) && row(0)->name == "Keys" && tm->getTrackForLane(row(0)->id) &&
                  tm->getTrackForLane(row(0)->id)->channelId == tm->getChannel(0)->getChannelId(),
              "the row has the name and plays through its own channel");
        const JSON bus = call(m, "add_channel", "\"name\": \"Bus\"");
        check(bus["result"]["createdKind"].asString() == "channel" && playlist.getLaneCount() == 1 && tm->getChannelCount() == 2,
              "add_channel makes a bus: no row");
        call(m, "add_track", "\"name\": \"Bass\"");

        // Channels: Keys 0, Bus 1, Bass 2. Rows: Keys 0, Bass 1. Track 2 is Bass for every command.
        const std::string beat = "\"pattern\": " + std::to_string(tm->getPatternManager().createMidiPattern("Beat", 4.0, {}).value);
        check(ok("arrange_pattern", beat + ", \"track\": 2, \"start\": 0") && row(1)->clips.size() == 1 && row(0)->clips.empty(),
              "a clip for track 2 lands on Bass, with a bus in between");
        check(!ok("arrange_pattern", beat + ", \"track\": 1, \"start\": 0"), "a clip for the bus is refused");
        check(playlist.getLaneCount() == 2 && row(1)->clips.size() == 1, "and changes nothing");
        const JSON rows = call(m, "list_clips", "");
        check(rows["result"]["lanes"][1]["track"].asNumber() == 2, "list_clips says Bass's row is track 2");
        check(ok("rename_track", "\"track\": 2, \"name\": \"Sub\"") && row(1)->name == "Sub" && tm->getChannel(2)->getName() == "Sub",
              "a rename shows on the row and the mixer");

        check(ok("delete_track", "\"track\": 0") && playlist.getLaneCount() == 1 && tm->getTracks().size() == 1,
              "delete_track takes the row with it");
        call(m, "undo", "");
        check(playlist.getLaneCount() == 2 && row(0)->name == "Keys" && tm->getTracks().size() == 2, "undo brings the track back in its place");
    }

    // With no track yet, placing a pattern still makes the row it lands on, and undo takes it away.
    {
        auto tm = std::make_shared<TrackManager>();
        AudioEngine eng;
        eng.setSampleRate(48000);
        MuseService::wireHeadlessEngine(tm, eng);
        MuseService m(tm.get(), &eng);
        const auto beat = std::to_string(tm->getPatternManager().createMidiPattern("Beat", 4.0, {}).value);
        call(m, "arrange_pattern", "\"pattern\": " + beat + ", \"track\": 0, \"start\": 0");
        check(tm->getPlaylistModel().getLaneCount() == 1, "a pattern placed in an empty project makes a row");
        call(m, "undo", "");
        check(tm->getPlaylistModel().getLaneCount() == 0, "undo takes the row away");
    }

    // A fader move keeps the channel it moved. Undoing the new track used to destroy that channel, so redo wrote through
    // freed memory (the + Track button had this too).
    {
        auto tm = std::make_shared<TrackManager>();
        AudioEngine eng;
        eng.setSampleRate(48000);
        MuseService::wireHeadlessEngine(tm, eng);
        MuseService m(tm.get(), &eng);
        call(m, "add_track", "\"name\": \"A\"");
        const auto* channel = tm->getChannel(0);
        const uint64_t trackId = tm->getTracks()[0]->trackId;
        call(m, "set_volume", "\"track\": 0, \"value\": 0.25");
        for (const char* verb : {"undo", "undo", "redo", "redo"}) call(m, verb, "");
        check(tm->getChannelCount() == 1 && tm->getChannel(0) == channel, "redo gives back the same channel");
        check(std::abs(tm->getChannel(0)->getVolume() - 0.25f) < 1e-6f, "with the fader where it was put");
        check(tm->getTracks().size() == 1 && tm->getTracks()[0]->trackId == trackId, "and the same track");
    }

    std::cout << (g_failures == 0 ? "ALL PASS\n" : "FAILURES\n");
    return g_failures == 0 ? 0 : 1;
}

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Muse hears what a unit's sample is (measure_sound) and manages units (rename, delete, mute, solo).
//
// The case that started it: a garage stab of Cm9 played on D is Dm9, but the pattern only holds a D, so Muse
// took a run of ninth chords for a one-note melody (owner's garage song, 24 Dec 2026).
#include "Commands/CommandRegistry.h"
#include "Commands/MuseService.h"
#include "Core/AudioEngine.h"
#include "Harmony/SoundNotes.h"
#include "Models/TrackManager.h"
#include "Plugin/PluginManager.h"

#include "AestraJSON.h"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <string>
#include <vector>

using namespace Aestra::Audio;
using Aestra::JSON;

namespace {

int g_failures = 0;
constexpr double kPi = 3.14159265358979323846;
constexpr uint32_t kRate = 48000;

void check(bool ok, const std::string& label) {
    std::cout << (ok ? "PASS: " : "FAIL: ") << label << "\n";
    if (!ok) ++g_failures;
}

/// Notes with six fading overtones each, dying away like a stab.
std::vector<float> stab(const std::vector<int>& pitches, double seconds = 1.0) {
    std::vector<float> out(static_cast<size_t>(seconds * kRate));
    for (size_t i = 0; i < out.size(); ++i) {
        const double t = static_cast<double>(i) / kRate;
        double s = 0.0;
        for (int p : pitches)
            for (int k = 1; k <= 6; ++k)
                s += std::sin(2.0 * kPi * 440.0 * std::pow(2.0, (p - 69) / 12.0) * k * t) / (k * k);
        out[i] = static_cast<float>(0.08 * s * std::exp(-4.0 * t));
    }
    return out;
}

std::vector<float> noise() {
    std::mt19937 rng(7);
    std::vector<float> out(kRate / 2);
    for (size_t i = 0; i < out.size(); ++i)
        out[i] = static_cast<float>((static_cast<double>(rng()) / 2147483648.0 - 1.0) * 0.5 * std::exp(-static_cast<double>(i) / 6000.0));
    return out;
}

void writeWav(const std::string& path, const std::vector<float>& x) {
    std::ofstream f(path, std::ios::binary);
    const auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    const auto u16 = [&](uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    const auto bytes = static_cast<uint32_t>(x.size() * 2);
    f << "RIFF"; u32(36 + bytes); f << "WAVEfmt "; u32(16); u16(1); u16(1); u32(kRate); u32(kRate * 2); u16(2); u16(16);
    f << "data"; u32(bytes);
    for (float s : x) u16(static_cast<uint16_t>(static_cast<int16_t>(std::lround(s * 32767.0f))));
}

JSON ask(MuseService& muse, const std::string& verb, const std::string& args) {
    return JSON::parse(muse.handleRequest("{\"id\":1,\"verb\":\"" + verb + "\",\"args\":" + args + "}"));
}
bool ok(JSON r) { return r.has("status") && r["status"].asString() == "ok"; }

} // namespace

int main() {
    // --- What is in a sound ---
    const auto chord = Harmony::hearNotes(stab({48, 51, 55, 58, 62}), 1, kRate);
    check(chord.pitched && chord.chord == "Cm9" && chord.root == 0, "a sampled Cm9 is heard as Cm9: " + chord.chord);
    check(chord.notes.size() == 5 && chord.notes.front().pitch == 48 && chord.notes.back().pitch == 62,
          "with its five notes, and none of their overtones: " + std::to_string(chord.notes.size()));
    check(Harmony::hearNotes(stab({50, 54, 57}), 1, kRate).chord == "D", "a major triad on D is D");
    const auto note = Harmony::hearNotes(stab({45}), 1, kRate);
    check(note.pitched && note.notes.size() == 1 && note.root == 9 && note.chord.empty(), "one note is a note, not a chord");
    const auto fifth = Harmony::hearNotes(stab({48, 55}), 1, kRate).chord;
    check(fifth != "C" && fifth != "Cm", "a bare fifth is not called major or minor: " + fifth);
    check(!Harmony::hearNotes(noise(), 1, kRate).pitched, "a burst of noise has no notes");
    check(!Harmony::hearNotes({}, 1, kRate).pitched && !Harmony::hearNotes(std::vector<float>(kRate, 0.0f), 2, kRate).pitched,
          "nothing, and silence, have no notes");

    // --- Over Muse ---
    const std::string file = (std::filesystem::temp_directory_path() / "muse_sound_verbs_cm9.wav").generic_string();
    writeWav(file, stab({48, 51, 55, 58, 62}));
    if (!PluginManager::getInstance().initialize()) return 1;
    const auto shared = std::make_shared<TrackManager>();
    TrackManager& tm = *shared;
    tm.getUnitManager().setPatternManager(&tm.getPatternManager());
    AudioEngine engine;
    engine.setSampleRate(kRate);
    engine.setBufferConfig(4096, 2);
    MuseService::wireHeadlessEngine(shared, engine);
    if (!engine.initialize()) return 1;
    CommandRegistry::initialize();
    MuseService muse(&tm, &engine);
    check(ok(ask(muse, "add_unit", "{\"name\":\"Stab\"}")) && ok(ask(muse, "add_unit", "{\"name\":\"Hat\"}")), "two units");
    const auto ids = tm.getUnitManager().getAllUnitIDs();
    if (ids.size() != 2) return 1;
    const std::string stabId = std::to_string(ids[0]), hatId = std::to_string(ids[1]);
    check(!ok(ask(muse, "measure_sound", "{\"unit\":" + stabId + "}")), "a unit with no sample says so");
    check(ok(ask(muse, "load_sample", "{\"unit\":" + stabId + ",\"file\":\"" + file + "\"}")), "its sample loads");
    JSON heard = ask(muse, "measure_sound", "{\"unit\":" + stabId + "}");
    check(ok(heard) && heard["result"]["chord"].asString() == "Cm9", "Muse is told the unit plays Cm9");
    check(ok(heard) && std::fabs(heard["result"]["seconds"].asNumber() - 1.0) < 0.01, "and how long it is");
    check(ok(ask(muse, "measure_sound", "{\"file\":\"" + file + "\"}")), "a file works without loading it");
    check(!ok(ask(muse, "measure_sound", "{}")) && !ok(ask(muse, "measure_sound", "{\"unit\":999}")) &&
              !ok(ask(muse, "measure_sound", "{\"file\":\"/no/such.wav\"}")),
          "no target, a missing unit and a missing file are refused");

    auto& units = tm.getUnitManager();
    check(ok(ask(muse, "rename_unit", "{\"unit\":" + stabId + ",\"name\":\"Ibiza\"}")) && units.getUnit(ids[0])->name == "Ibiza", "rename");
    check(ok(ask(muse, "mute_unit", "{\"unit\":" + stabId + ",\"state\":true}")) && units.getUnit(ids[0])->isMuted, "mute");
    check(ok(ask(muse, "mute_unit", "{\"unit\":" + stabId + ",\"state\":false}")) && !units.getUnit(ids[0])->isMuted, "unmute");
    check(ok(ask(muse, "solo_unit", "{\"unit\":" + hatId + ",\"state\":true}")) && units.getUnit(ids[1])->isSolo, "solo");
    check(ok(ask(muse, "delete_unit", "{\"unit\":" + stabId + "}")) && !units.getUnit(ids[0]), "delete");
    check(ok(ask(muse, "undo", "{}")) && units.getUnit(ids[0]) && units.getAllUnitIDs() == ids, "undo brings it back, in its place");
    check(!ok(ask(muse, "delete_unit", "{\"unit\":999}")) && !ok(ask(muse, "rename_unit", "{\"unit\":999,\"name\":\"x\"}")),
          "a unit that is not there is refused");
    std::error_code ec;
    std::filesystem::remove(file, ec);
    std::cout << (g_failures ? "FAILED\n" : "ALL PASSED\n");
    return g_failures ? 1 : 0;
}

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// SavedProjectRenderParityTest (#1332): a project saved to disk and loaded into a FRESH TrackManager and
// AudioEngine renders the way the song it was saved from renders.
//
// Background bounces and AestraHeadless --check both render a copy of the saved project, not the live song. Found
// on a real beat: the copy kept sounding after the patterns ended, was quieter on the loud hits, and the headless
// binary reported the built-in EQ as a missing plugin and rendered nearly silent.
//
// The project here has the pieces of that beat: a sampler unit played by two MIDI pattern clips, each SHORTER than
// its pattern (only the clip's part may sound), the built-in EQ on that channel with a non-default output gain, and an
// audio clip on a second channel.
//
//   1. the in-memory song and its saved-and-reloaded copy render to the same samples, window by window, at the
//      song's rate and at another one (a 48 kHz session bounced at 44.1 kHz);
//   2. after the last clip ends (and the sample's own ring-out), both renders are silent;
//   3. the shipped AestraHeadless --check loads it with no missing plugins and renders it the same way;
//   4. a unit whose instrument is not installed is reported as a missing plugin, not loaded as a silent unit.

#include "../../Source/Core/ProjectSerializer.h"
#include "../AestraCore/include/AestraJSON.h"
#include "../Support/TestTempDirectory.h"
#include "Core/AudioEngine.h"
#include "Headless/OfflineProjectRender.h"
#include "IO/MiniAudioDecoder.h"
#include "Models/PatternSource.h"
#include "Models/TrackManager.h"
#include "Models/UnitManager.h"
#include "Plugin/AestraEQ.h"
#include "Plugin/PluginManager.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#ifndef _WIN32
#include <sys/wait.h>
#endif

#ifndef AESTRA_HEADLESS_EXE
#error "AESTRA_HEADLESS_EXE must name the AestraHeadless binary"
#endif

using namespace Aestra;
using namespace Aestra::Audio;
namespace fs = std::filesystem;

namespace {

int g_failures = 0;

void check(bool condition, const std::string& message) {
    std::cout << (condition ? "PASS: " : "FAIL: ") << message << "\n";
    if (!condition)
        ++g_failures;
}

constexpr uint32_t kRate = 48000;
constexpr double kBpm = 120.0;         // 0.5 s per beat
constexpr double kClipBeats = 4.0;     // the first clip plays the first 4 beats ...
constexpr double kPatternBeats = 8.0;  // ... of an 8-beat pattern
constexpr double kSecondClipAt = 4.0;  // the second plays its first 2 beats, from beat 4
constexpr double kSecondClipBeats = 2.0;
constexpr double kSongBeats = kSecondClipAt + kSecondClipBeats;
constexpr double kSampleSeconds = 0.4; // each hit rings out within this

// 16-bit mono WAV: a 220 Hz tone with a fast exponential decay, so each hit is a clear, short event.
bool writeHitWav(const fs::path& path) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out)
        return false;
    const auto numSamples = static_cast<uint32_t>(kSampleSeconds * kRate);
    auto u32 = [&](uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
    const uint32_t dataSize = numSamples * 2u;
    out.write("RIFF", 4);
    u32(36u + dataSize);
    out.write("WAVE", 4);
    out.write("fmt ", 4);
    u32(16);
    u16(1);
    u16(1);
    u32(kRate);
    u32(kRate * 2);
    u16(2);
    u16(16);
    out.write("data", 4);
    u32(dataSize);
    for (uint32_t i = 0; i < numSamples; ++i) {
        const double t = static_cast<double>(i) / kRate;
        const double fade = (numSamples - i) < 64 ? (numSamples - i) / 64.0 : 1.0; // no click at the end
        const double x = 0.8 * std::exp(-t * 12.0) * std::sin(2.0 * 3.14159265358979323846 * 220.0 * t) * fade;
        const auto s = static_cast<int16_t>(std::lround(x * 32767.0));
        out.write(reinterpret_cast<const char*>(&s), sizeof(s));
    }
    return static_cast<bool>(out);
}

// Lane 1: a sampler unit on its own channel, the channel carrying the built-in EQ at a non-default output gain, and two
// clips (4 beats, then 2) of an 8-beat pattern with a hit on every beat. Lane 2: the hit as an audio clip at beat 0.5.
bool buildSong(TrackManager& tm, const fs::path& sample) {
    tm.setOutputSampleRate(static_cast<double>(kRate));
    auto& playlist = tm.getPlaylistModel();
    playlist.setPatternManager(&tm.getPatternManager());
    playlist.setBPM(kBpm);

    MixerChannel* channel = tm.addChannel("Hits");
    const PlaylistLaneID lane = playlist.createLane("Hits");
    if (!channel || !lane.isValid())
        return false;

    auto& plugins = PluginManager::getInstance();
    auto sampler = plugins.createInstanceById("com.Aestrastudios.sampler");
    auto eq = plugins.createInstanceById("com.Aestrastudios.eq");
    if (!sampler || !eq)
        return false;
    sampler->initialize(kRate, 512);
    sampler->activate();

    auto& units = tm.getUnitManager();
    const UnitID unit = units.createUnit("Hit", UnitType::Sampler);
    units.attachPlugin(unit, "com.Aestrastudios.sampler", sampler);
    units.setUnitEnabled(unit, true);
    units.setUnitAudioClip(unit, sample.string());
    units.setUnitMixerChannel(unit, channel->getChannelId());
    units.assignUnitToTimelineLane(unit, 0);

    if (!channel->getEffectChain().insertPlugin(0, eq))
        return false;
    // Not the default: a reload that drops the EQ's state (or the EQ) changes the level.
    eq->setParameter(Plugins::AestraEQ::kParamOutputGain, 0.75f);

    MidiPayload payload;
    for (int beat = 0; beat < static_cast<int>(kPatternBeats); ++beat) {
        MidiNote n;
        n.pitch = 60;
        n.startBeat = beat;
        n.durationBeats = 0.25;
        n.velocity = 0.9f;
        n.unitId = unit;
        payload.notes.push_back(n);
    }
    const PatternID pattern = tm.getPatternManager().createMidiPattern("Hits", kPatternBeats, payload);
    if (pattern.value == 0)
        return false;
    if (!playlist.addClipFromPattern(lane, pattern, 0.0, kClipBeats).isValid() ||
        !playlist.addClipFromPattern(lane, pattern, kSecondClipAt, kSecondClipBeats).isValid())
        return false;

    MixerChannel* audioChannel = tm.addChannel("Audio");
    const PlaylistLaneID audioLane = playlist.createLane("Audio");
    const ClipSourceID source = tm.getSourceManager().getOrCreateSource(sample.string());
    if (!audioChannel || !audioLane.isValid() || source.value == 0)
        return false;
    // Decoded and attached, as an import does; a reload decodes it again from the path.
    auto buffer = std::make_shared<AudioBufferData>();
    if (!decodeAudioFile(sample.string(), buffer->interleavedData, buffer->sampleRate, buffer->numChannels) ||
        buffer->numChannels == 0)
        return false;
    buffer->numFrames = buffer->interleavedData.size() / buffer->numChannels;
    tm.getSourceManager().attachBuffer(tm.getSourceManager().getSource(source), buffer);
    AudioSlicePayload slice;
    slice.audioSourceId = source;
    slice.slices.push_back({0.0, kSampleSeconds * kRate});
    const double sampleBeats = kSampleSeconds * kBpm / 60.0;
    const PatternID audio = tm.getPatternManager().createAudioPattern("Audio", sampleBeats, slice);
    if (audio.value == 0)
        return false;
    tm.getPatternManager().setPatternMixerChannel(audio, audioChannel->getChannelId());
    return playlist.addClipFromPattern(audioLane, audio, 0.5, sampleBeats).isValid();
}

struct Render {
    bool ok = false;
    std::vector<float> samples; // interleaved
    uint32_t channels = 0;
    uint32_t rate = 0;
};

Render render(TrackManager& tm, double bpm, const fs::path& wav, uint32_t rate = kRate) {
    AudioEngine engine; // fresh, as a background bounce or the headless check has
    OfflineRenderRequest request;
    request.outputPath = wav.string();
    request.sampleRate = rate;
    request.bitDepth = AudioExporter::BitDepth::Float_32;
    request.tempoBpm = bpm;
    Render r;
    r.ok = renderProjectOffline(engine, tm, request).ok() && decodeAudioFile(wav.string(), r.samples, r.rate, r.channels);
    return r;
}

Render readWav(const fs::path& wav) {
    Render r;
    r.ok = decodeAudioFile(wav.string(), r.samples, r.rate, r.channels);
    return r;
}

// A NaN compares false with everything, so a level of a corrupted render can read as silence: check it first.
bool allFinite(const Render& r) {
    return std::all_of(r.samples.begin(), r.samples.end(), [](float s) { return std::isfinite(s); });
}

double rmsDb(const Render& r, double fromSec, double toSec) {
    if (r.channels == 0)
        return -200.0;
    const size_t frames = r.samples.size() / r.channels;
    const size_t a = std::min(frames, static_cast<size_t>(fromSec * r.rate));
    const size_t b = std::min(frames, static_cast<size_t>(toSec * r.rate));
    if (b <= a)
        return -200.0;
    double sum = 0.0;
    for (size_t i = a * r.channels; i < b * r.channels; ++i)
        sum += static_cast<double>(r.samples[i]) * r.samples[i];
    const double rms = std::sqrt(sum / static_cast<double>((b - a) * r.channels));
    return rms > 1e-10 ? 20.0 * std::log10(rms) : -200.0;
}

double peakDb(const Render& r) {
    double p = 0.0;
    for (float s : r.samples)
        p = std::max(p, static_cast<double>(std::fabs(s)));
    return p > 1e-10 ? 20.0 * std::log10(p) : -200.0;
}

// Window by window (50 ms), the two renders' levels agree within 0.1 dB wherever either is audible.
void expectSameRender(const Render& expected, const Render& actual, const std::string& what) {
    check(actual.ok && actual.channels == expected.channels && actual.rate == expected.rate,
          what + ": renders, in the same format");
    check(allFinite(expected) && allFinite(actual), what + ": no NaN or Inf in either render");
    check(actual.samples.size() == expected.samples.size(),
          what + ": same length (" + std::to_string(actual.samples.size()) + " vs " +
              std::to_string(expected.samples.size()) + " samples)");
    const double seconds =
        expected.channels && expected.rate ? static_cast<double>(expected.samples.size() / expected.channels) / expected.rate
                                           : 0.0;
    int worstWindow = -1;
    double worst = 0.0;
    for (int w = 0; w * 0.05 < seconds; ++w) {
        const double e = rmsDb(expected, w * 0.05, (w + 1) * 0.05);
        const double a = rmsDb(actual, w * 0.05, (w + 1) * 0.05);
        if (std::max(e, a) < -70.0)
            continue; // both silent
        const double diff = std::fabs(e - a);
        if (diff > worst) {
            worst = diff;
            worstWindow = w;
        }
    }
    std::ostringstream detail;
    detail << what << ": every 50 ms window within 0.1 dB (worst " << worst << " dB";
    if (worstWindow >= 0)
        detail << " at " << worstWindow * 0.05 << " s: " << rmsDb(expected, worstWindow * 0.05, worstWindow * 0.05 + 0.05)
               << " vs " << rmsDb(actual, worstWindow * 0.05, worstWindow * 0.05 + 0.05) << " dBFS";
    detail << ")";
    check(worst <= 0.1, detail.str());
    check(std::fabs(peakDb(expected) - peakDb(actual)) <= 0.1,
          what + ": same peak (" + std::to_string(peakDb(expected)) + " vs " + std::to_string(peakDb(actual)) +
              " dBFS)");
}

int run(const std::string& command) {
#ifdef _WIN32
    return std::system(("\"" + command + "\"").c_str()); // cmd.exe strips one pair of outer quotes
#else
    const int status = std::system(command.c_str());
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

JSON readJson(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return JSON::parse(ss.str());
}

} // namespace

int main() {
    const Tests::ScopedTempDirectory dir{"SavedProjectRenderParity"};
    const fs::path sample = dir.path() / "hit.wav";
    const fs::path project = dir.path() / "parity.aes";
    check(writeHitWav(sample), "write the hit sample");
    check(PluginManager::getInstance().initialize(PluginManager::InitialScan::Defer), "plugin registry initialises");

    auto song = std::make_shared<TrackManager>();
    check(buildSong(*song, sample), "build the song: sampler unit, EQ insert, two short clips of a long pattern, audio");
    if (g_failures > 0)
        return 1;

    const Render live = render(*song, kBpm, dir.path() / "live.wav");
    check(live.ok && allFinite(live) && peakDb(live) > -30.0, "the song itself renders, finite and audible");

    // The last hit is at beat 5 (the second clip's beat 1), 2.5 s, and rings out by 2.5 + 0.4 s. After that, silence.
    const double silentFrom = (kSongBeats - 1.0) * 60.0 / kBpm + kSampleSeconds + 0.05;
    check(rmsDb(live, silentFrom, 1e9) < -80.0,
          "the song is silent after its clip ends (" + std::to_string(rmsDb(live, silentFrom, 1e9)) + " dBFS)");

    const Render live44 = render(*song, kBpm, dir.path() / "live44.wav", 44100);
    check(live44.ok && live44.rate == 44100, "and renders at 44.1 kHz from its 48 kHz session");

    check(ProjectSerializer::save(project.string(), song, kBpm, 0.0), "save the project");

    // --- 1 and 2: load into a fresh TrackManager the way the headless check does, render on a fresh engine ---
    {
        auto copy = std::make_shared<TrackManager>();
        copy->setOutputSampleRate(static_cast<double>(kRate));
        copy->setInputSampleRate(static_cast<double>(kRate));
        copy->setInputChannelCount(0);
        const ProjectSerializer::LoadResult load = ProjectSerializer::load(project.string(), copy);
        check(load.ok, "the saved project loads: " + load.errorMessage);
        check(load.missingPlugins.empty() && load.missingAssets.empty(), "with nothing missing");
        const Render reloaded = render(*copy, load.tempo, dir.path() / "reloaded.wav");
        expectSameRender(live, reloaded, "the reloaded copy");
        check(rmsDb(reloaded, silentFrom, 1e9) < -80.0, "the reloaded copy is silent after the clip ends (" +
                                                             std::to_string(rmsDb(reloaded, silentFrom, 1e9)) +
                                                             " dBFS)");
    }
    {
        auto copy = std::make_shared<TrackManager>();
        copy->setOutputSampleRate(44100.0);
        copy->setInputSampleRate(44100.0);
        copy->setInputChannelCount(0);
        const ProjectSerializer::LoadResult load = ProjectSerializer::load(project.string(), copy);
        check(load.ok, "the saved project loads for a 44.1 kHz render");
        expectSameRender(live44, render(*copy, load.tempo, dir.path() / "reloaded44.wav", 44100),
                         "the reloaded copy at 44.1 kHz");
    }

    // --- 3: the shipped CLI, in its own process (nothing registered for it beforehand) ---
    {
        const fs::path out = dir.path() / "headless.wav";
        const fs::path report = dir.path() / "headless.json";
        const std::string command = std::string("\"") + AESTRA_HEADLESS_EXE + "\" --check \"" + project.string() +
                                    "\" --out \"" + out.string() + "\" --report \"" + report.string() + "\" --sr " +
                                    std::to_string(kRate);
        const int code = run(command);
        const JSON r = fs::exists(report) ? readJson(report) : JSON::object();
        check(r.has("load") && r["load"]["missingPlugins"].asArray().empty(),
              "AestraHeadless --check finds the built-in sampler and EQ (no missing plugins)");
        check(code == 0, "AestraHeadless --check passes the project (exit " + std::to_string(code) + ")");
        expectSameRender(live, readWav(out), "AestraHeadless --check");
    }

    // --- 4: a unit whose instrument is not installed here is a missing plugin, named by the unit ---
    {
        JSON root = readJson(project);
        bool renamed = false;
        if (root.has("arsenal") && root["arsenal"].has("units")) {
            for (size_t i = 0; i < root["arsenal"]["units"].size(); ++i) {
                JSON& unit = root["arsenal"]["units"][i];
                if (unit.has("pluginId") && unit["pluginId"].asString() == "com.Aestrastudios.sampler") {
                    unit.set("pluginId", JSON("com.example.not-installed"));
                    renamed = true;
                }
            }
        }
        check(renamed, "the saved project names the unit's instrument");
        const fs::path elsewhere = dir.path() / "not-installed.aes";
        std::ofstream(elsewhere, std::ios::binary | std::ios::trunc) << root.toString(2);
        auto copy = std::make_shared<TrackManager>();
        copy->setOutputSampleRate(static_cast<double>(kRate));
        const ProjectSerializer::LoadResult load = ProjectSerializer::load(elsewhere.string(), copy);
        bool reported = false;
        for (const auto& missing : load.missingPlugins)
            reported = reported || (missing.pluginId == "com.example.not-installed" && missing.location == "Hit");
        check(load.ok && reported, "a unit's instrument that is not installed is reported missing, on that unit");
    }

    if (g_failures == 0) {
        std::cout << "SavedProjectRenderParityTest: all checks passed\n";
        return 0;
    }
    std::cout << "SavedProjectRenderParityTest: " << g_failures << " check(s) failed\n";
    return 1;
}

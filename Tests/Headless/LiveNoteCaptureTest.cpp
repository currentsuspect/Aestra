// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// LiveNoteCaptureTest — live notes played while a take runs come out as notes at the song position they sounded at
// (FD-114, record MIDI), in the timeline and in the Arsenal's pattern mode. Nothing is kept when the song is stopped
// or no take is running.

#include "Core/AudioEngine.h"
#include "Models/LiveNoteTake.h"
#include "Models/PatternManager.h"
#include "Models/UnitManager.h"
#include "Playback/PatternPlaybackEngine.h"
#include "Playback/TimelineClock.h"
#include "Plugin/SamplerPlugin.h"

#include <cmath>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace Aestra::Audio;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "  PASS " : "  FAIL ") << what << "\n";
    if (!ok) ++g_failures;
}
void require(bool ok, const char* what) {
    if (!ok) { std::cerr << "[FAIL] setup: " << what << "\n"; std::exit(1); }
}

void run(bool patternMode) {
    std::cout << (patternMode ? "[pattern mode]\n" : "[timeline]\n");
    constexpr uint32_t sampleRate = 48000;
    constexpr uint32_t blockSize = 256;
    constexpr uint32_t channels = 2;
    UnitManager unitManager;
    PatternManager patternManager;
    TimelineClock clock(120.0);
    PatternPlaybackEngine playbackEngine(&clock, &patternManager, &unitManager);

    // Built-in sampler with an injected 0.25 s constant-tone sample — core-mode,
    // no premium plugins, no file I/O.
    auto sampler = std::make_shared<Plugins::SamplerPlugin>();
    require(sampler->initialize(sampleRate, blockSize), "SamplerPlugin failed to initialize");
    sampler->activate();
    {
        const uint32_t sampleFrames = sampleRate / 4;
        std::vector<float> data(sampleFrames, 0.0f);
        for (uint32_t i = 0; i < sampleFrames; ++i) {
            data[i] = 0.5f * std::sin(2.0 * 3.14159265358979 * 220.0 * (static_cast<double>(i) / sampleRate));
        }
        require(sampler->loadSampleData("live-midi-test-tone", std::move(data), sampleRate, 1),
                "loadSampleData failed");
    }

    UnitID unitId = unitManager.createUnit("Live Sampler", UnitType::Sampler);
    unitManager.attachPlugin(unitId, "com.Aestrastudios.sampler", sampler);
    unitManager.setUnitEnabled(unitId, true);
    unitManager.setUnitMixerChannel(unitId, MASTER_MIXER_CHANNEL_ID); // route directly to master in Arsenal mode
    unitManager.captureUnitPluginState(unitId);

    AudioEngine engine;
    require(engine.initialize(), "AudioEngine failed to initialize");
    engine.setSampleRate(sampleRate);
    engine.setBufferConfig(blockSize, channels);
    engine.setBPM(120.0f);
    engine.setUnitManager(&unitManager);
    engine.setPatternPlaybackEngine(&playbackEngine);
        engine.setPatternPlaybackMode(patternMode, 4.0);

    std::vector<float> output(blockSize * channels, 0.0f);
    const auto render = [&](uint32_t blocks) {
        for (uint32_t b = 0; b < blocks; ++b) engine.processBlock(output.data(), nullptr, blockSize, 0.0);
    };
    auto& stamps = engine.liveNoteStamps();
    StampedMidiEvent ev;

    // Stopped, then rolling without a take: nothing is kept.
    stamps.setRecording(true);
    engine.postLiveMidiEvent(unitId, 0x90, 60, 100);
    render(2);
    check(!stamps.pop(ev), "a note played while the song is stopped is not recorded");
    stamps.setRecording(false);
    engine.setTransportPlaying(true);
    render(4);
    engine.postLiveMidiEvent(unitId, 0x90, 60, 100);
    render(2);
    check(!stamps.pop(ev), "nor is one played with no take running");

    // A take: half a second in, one second long. The typing keyboard and a hardware one both count.
    stamps.setRecording(true);
    const uint64_t on = engine.getGlobalSamplePos();
    engine.postLiveMidiEvent(unitId, 0x90, 64, 127);
    render(50);
    const uint64_t second = engine.getGlobalSamplePos();
    engine.postHardwareMidiEvent(unitId, 0x90, 67, 64);
    render(50);
    const uint64_t off = engine.getGlobalSamplePos();
    engine.postLiveMidiEvent(unitId, 0x80, 64, 0);
    engine.postHardwareMidiEvent(unitId, 0x80, 67, 0);
    engine.postLiveMidiEvent(unitId + 999, 0x90, 70, 100);
    render(1);
    require(second > on && off > second, "the song did not roll");

    const double framesPerBeat = sampleRate * 60.0 / 120.0;
    LiveNoteTake take(0.0, stamps.place().pass);
    while (stamps.pop(ev)) take.add(ev);
    const auto notes = take.finish(stamps.place().beat, stamps.place().pass);
    check(notes.size() == 2, "both notes are kept, and one for a sound that is not there is not");
    if (notes.size() == 2) {
        const double oneBlock = blockSize / framesPerBeat;
        const auto isClose = [&](double beat, uint64_t frame) { return std::fabs(beat - frame / framesPerBeat) <= oneBlock * 1.01; };
        check(notes[0].pitch == 64 && isClose(notes[0].startBeat, on), "the first starts where it was played");
        check(notes[1].pitch == 67 && isClose(notes[1].startBeat, second), "so does the second, from the other keyboard");
        check(isClose(notes[0].startBeat + notes[0].durationBeats, off), "and it lasts as long as the key was down");
    }
    check(stamps.takeLost() == 0, "nothing was lost");
    if (patternMode) return;

    // The same beat, before and after a tempo change; and a loop going round is counted.
    const uint64_t half = engine.getGlobalSamplePos() * 2;
    engine.setBPM(60.0f);
    engine.setGlobalSamplePos(half);
    render(2);
    const double beat = static_cast<double>(engine.getGlobalSamplePos()) / sampleRate;
    engine.postLiveMidiEvent(unitId, 0x90, 72, 100);
    render(1);
    check(stamps.pop(ev) && std::fabs(ev.beat - beat) < 0.05, "after a tempo change a note is still on the beat it was played");
    check(std::fabs(stamps.place().beat - beat) < 0.05, "and so is the place the song is at");
    const uint32_t pass = stamps.place().pass;
    engine.setLoopRegion(0.0, 1.0);
    engine.setLoopEnabled(true);
    engine.setGlobalSamplePos(sampleRate / 2);
    render(sampleRate / blockSize);
    check(stamps.place().pass == pass + 1, "the loop going round once is counted once");
}
} // namespace

int main() {
    run(false);
    run(true);
    std::cout << (g_failures ? "[FAIL] LiveNoteCaptureTest\n" : "[PASS] LiveNoteCaptureTest\n");
    return g_failures ? 1 : 0;
}

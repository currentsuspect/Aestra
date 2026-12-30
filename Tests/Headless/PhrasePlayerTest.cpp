// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// PhrasePlayerTest
// An idea from Muse is heard before it is kept: a short phrase on the unit's own sound, while the transport stands
// still. Checks its timing, that a new one or a stop ends it cleanly, and that Play makes it give way.

#include "Core/AudioEngine.h"
#include "IO/MiniAudioDecoder.h"
#include "Models/TrackManager.h"
#include "Models/PatternManager.h"
#include "Models/UnitManager.h"
#include "Playback/NoteExpression.h"
#include "Playback/PatternPlaybackEngine.h"
#include "Playback/TimelineClock.h"
#include "Plugin/SamplerPlugin.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace {
void require(bool cond, const char* msg) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        std::exit(1);
    }
}
} // namespace

int main() {
    using namespace Aestra::Audio;
    constexpr uint32_t sampleRate = 48000;
    constexpr uint32_t blockSize = 256;
    constexpr uint32_t channels = 2;

    {   // A block with no room for the note's end: it is told in the next one.
        PhrasePlayer player;
        auto midi = std::make_unique<MidiBuffer>();
        const PatternPlaybackEngine::UnitMidiRoute route(7, midi.get());
        player.play({{7, 0, 100, 60, 100}});
        player.render(&route, 1, 64, false);
        require(midi->getEventCount() == 1, "the note starts");
        while (midi->addNoteOn(2, 1, 1, 0)) {}
        player.render(&route, 1, 64, false);
        midi->clear();
        player.render(&route, 1, 64, false);
        require(midi->getEventCount() == 1 && midi->getEvent(0).data[0] == 0x80, "its end is not lost to a full block");
    }
    {   // The scheduler's own reading of a pitched sampler's note.
        UnitInfo pitched;
        pitched.type = UnitType::PitchedSampler;
        MidiNote step;
        step.startBeat = 1.0;
        step.durationBeats = 1.0;
        step.gate = 0.1f;
        MidiPayload around;
        around.notes = {step};
        require(std::fabs(heardNote(around, step, &pitched).endBeat - 1.1) < 1e-6, "its gate shortens it");
        require(std::fabs(heardNote(around, step, nullptr).endBeat - 2.0) < 1e-6, "another sound's note is as long as it is drawn");
        require(!heardNote(around, step, &pitched).slides, "a note on its own slides nowhere");
        MidiNote next = step;
        next.startBeat = 1.25;
        around.notes[0].slide = step.slide = true;
        around.notes.push_back(next);
        const HeardNote slid = heardNote(around, step, &pitched);
        require(slid.slides && std::fabs(slid.endBeat - 1.25) < 1e-6, "a slide is held into the next step, and says so");
        MidiPayload pair, swung; // from the first step into the second, which full swing starts later
        step.startBeat = 0.0;
        next.startBeat = 0.25;
        pair.notes = swung.notes = {step, next};
        swung.notes[1].startBeat += swingDelayBeats(0.25, 1.0f);
        require(std::fabs(heardNote(pair, swung, 1.0f, step, &pitched).endBeat - swung.notes[1].startBeat) < 1e-6, "with swing it waits for that step");
        require(std::fabs(heardNote(pair, pair, 0.0f, step, &pitched).endBeat - 0.25) < 1e-6, "and without swing it does not");
    }

    UnitManager unitManager;
    PatternManager patternManager;
    TimelineClock clock(120.0);
    PatternPlaybackEngine playbackEngine(&clock, &patternManager, &unitManager);

    // A 2 s sustained tone, full sustain and a short release: what you hear is how long the note is held.
    auto sampler = std::make_shared<Plugins::SamplerPlugin>();
    require(sampler->initialize(sampleRate, blockSize), "SamplerPlugin failed to initialize");
    sampler->activate();
    sampler->setEnvelope(0.002f, 0.01f, 1.0f, 0.01f);
    {
        std::vector<float> data(sampleRate * 2, 0.0f);
        for (size_t i = 0; i < data.size(); ++i) {
            data[i] = 0.5f * static_cast<float>(
                                 std::sin(2.0 * 3.14159265358979 * 220.0 * static_cast<double>(i) / sampleRate));
        }
        require(sampler->loadSampleData("phrase-tone", std::move(data), sampleRate, 1),
                "loadSampleData failed");
    }
    const UnitID unitId = unitManager.createUnit("Phrase Sampler", UnitGroup::Synth);
    unitManager.attachPlugin(unitId, "com.Aestrastudios.sampler", sampler);
    unitManager.setUnitEnabled(unitId, true);
    unitManager.setUnitMixerChannel(unitId, MASTER_MIXER_CHANNEL_ID);
    unitManager.captureUnitPluginState(unitId);

    AudioEngine engine;
    require(engine.initialize(), "AudioEngine failed to initialize");
    engine.setSampleRate(sampleRate);
    engine.setBufferConfig(blockSize, channels);
    engine.setBPM(120.0f);
    engine.setUnitManager(&unitManager);
    engine.setPatternPlaybackEngine(&playbackEngine);
    engine.setPatternPlaybackMode(true, 2.0);

    std::vector<float> out(blockSize * channels, 0.0f);
    bool songPlays = false; // then its notes are planned ahead of each block, as the app does
    // Peak of the output over the next `seconds`.
    auto peakOver = [&](double seconds) {
        float peak = 0.0f;
        const uint32_t blocks = static_cast<uint32_t>(seconds * sampleRate / blockSize);
        for (uint32_t b = 0; b < blocks; ++b) {
            std::fill(out.begin(), out.end(), 0.0f);
            if (songPlays) engine.refillNoteSchedule();
            engine.processBlock(out.data(), nullptr, blockSize, 0.0);
            for (float v : out)
                peak = std::max(peak, std::fabs(v));
        }
        return peak;
    };
    peakOver(0.1);

    // Where the output is loud, in tenths of a second: the middle of each, so a note that starts or ends on the line
    // belongs to one of them only. Counted in frames, since a tenth is not a whole number of blocks.
    auto listen = [&](double seconds) {
        std::string heard;
        double now = 0.0;
        const auto until = [&](double when) {
            float peak = 0.0f;
            for (; now < when; now += static_cast<double>(blockSize) / sampleRate) peak = std::max(peak, peakOver(1.01 * blockSize / sampleRate));
            return peak;
        };
        for (int i = 0; i < static_cast<int>(seconds * 10 + 0.5); ++i) {
            until(i * 0.1 + 0.03);
            heard += until(i * 0.1 + 0.08) > 0.02f ? '#' : '.';
        }
        return heard;
    };
    const auto note = [&](double at, double length, int pitch) {
        return PhraseNote{unitId, static_cast<uint32_t>(at * sampleRate), static_cast<uint32_t>(length * sampleRate), static_cast<uint8_t>(pitch), 100};
    };
    PhrasePlayer& phrase = engine.phrasePlayer();
    const auto at = [&](const std::string& heard, const char* wanted, const char* what) {
        std::printf("%s %s: %s\n", heard == wanted ? "[PASS]" : "[FAIL]", what, heard.c_str());
        require(heard == wanted, what);
    };

    require(!phrase.isPlaying(), "silent until asked");
    require(phrase.play({note(0.0, 0.2, 60), note(0.5, 0.2, 64), note(1.0, 0.1, 67)}), "a phrase starts");
    require(phrase.isPlaying(), "it says it plays");
    at(listen(1.4), "##...##...#...", "three notes at their times, transport stopped");
    require(!phrase.isPlaying(), "and it says when it is over");
    require(!engine.isTransportPlaying(), "the transport never moved");

    phrase.play({note(0.0, 3.0, 60)});
    peakOver(0.2);
    phrase.play({note(0.3, 0.2, 62)});
    at(listen(0.7), "...##..", "a new phrase cuts the one before, held notes too");

    phrase.play({note(0.0, 3.0, 60), note(0.0, 3.0, 64), note(0.0, 3.0, 67)});
    peakOver(0.2);
    phrase.stop();
    at(listen(0.5), ".....", "stop lets every note go");
    require(!phrase.isPlaying(), "and it is over");

    // A key struck again as it ends, the way a line repeats a note: both are heard, and nothing hangs.
    phrase.play({note(0.0, 0.2, 60), note(0.2, 0.2, 60)});
    at(listen(0.8), "####....", "a repeated key");

    // The same key struck again inside a longer note: the first one's end is not the second one's.
    phrase.play({note(0.0, 0.2, 60), note(0.1, 0.4, 60)});
    at(listen(0.8), "#####...", "a key struck again rings for its own length");

    // Muted while a note sounds, and heard again after the note is over: the note is over too.
    phrase.play({note(0.0, 0.4, 60)});
    peakOver(0.2);
    unitManager.setUnitMute(unitId, true);
    peakOver(0.6);
    unitManager.setUnitMute(unitId, false);
    peakOver(0.05); // the release it was owed
    at(listen(0.4), "....", "a note that ended under a mute does not come back");

    require(!phrase.play({}), "an empty phrase is not one");
    std::vector<PhraseNote> many(5000, note(0.0, 0.05, 60));
    phrase.play(many);
    peakOver(0.3);
    at(listen(0.3), "...", "far too many notes end like the rest");

    // Flipping through full ideas: each starts, though the one before had most of its notes to go.
    std::vector<PhraseNote> full;
    for (int i = 0; i < 1000; ++i) full.push_back(note(0.1 + i * 0.01, 0.005, 40 + i % 40));
    for (int i = 0; i < 6; ++i) {
        require(phrase.play(full), "a full phrase starts over the last one");
        peakOver(0.02);
    }
    phrase.stop();
    peakOver(0.1);

    // The song's last sound is taken away while a phrase plays: the phrase still runs out, and does not wait for a new one.
    UnitManager nobody;
    phrase.play({note(0.0, 0.3, 60)});
    peakOver(0.1);
    engine.setUnitManager(&nobody);
    peakOver(0.4);
    require(!phrase.isPlaying(), "a phrase with no sounds left ends on time");
    engine.setUnitManager(&unitManager);
    peakOver(0.1);
    at(listen(0.3), "...", "and does not come back with the sounds");

    // A track bounced while a phrase plays: the phrase is for the ears only, and stays out of the file.
    {
        auto tracks = std::make_shared<TrackManager>();
        const auto channel = tracks->addChannel("Keys");
        engine.setTrackManager(tracks);
        phrase.play({note(0.0, 3.0, 60)});
        require(peakOver(0.2) > 0.0f, "the phrase is already sounding when the bounce starts");
        unitManager.setUnitMixerChannel(unitId, channel->getChannelId());
        const auto file = std::filesystem::temp_directory_path() / ("aestra_phrase_bounce_" + std::to_string(std::random_device{}()) + ".wav");
        require(engine.bounceRangeToWav(0.0, 2.0, file.string(), 0), "the track bounces");
        std::vector<float> bounced;
        uint32_t rate = 0, width = 0;
        const bool read = decodeAudioFile(file.string(), bounced, rate, width);
        std::filesystem::remove(file);
        require(read && bounced.size() > sampleRate, "and the file opens");
        float peak = 0.0f;
        for (float v : bounced) peak = std::max(peak, std::fabs(v));
        std::printf("%s a preview stays out of a bounced track: %f\n", peak == 0.0f ? "[PASS]" : "[FAIL]", peak);
        require(peak == 0.0f, "a preview stays out of a bounced track");
        phrase.stop();
        unitManager.setUnitMixerChannel(unitId, MASTER_MIXER_CHANNEL_ID);
        peakOver(0.2);
    }

    phrase.play({note(0.0, 3.0, 60)});
    peakOver(0.2);
    engine.setTransportPlaying(true); // nothing is scheduled, so anything heard is the phrase
    peakOver(0.1);
    at(listen(0.4), "....", "Play makes the phrase stop");
    require(!phrase.isPlaying(), "and it does not come back");

    // The song starts on the very key the phrase is holding: the phrase lets go first, or its end would be the song's.
    MidiNote first;
    first.pitch = 60;
    first.durationBeats = 1.9;
    first.velocity = 0.8f;
    first.unitId = unitId;
    MidiPayload song;
    song.notes = {first};
    const PatternID songId = patternManager.createMidiPattern("Song", 2.0, song);
    engine.setHoldStartForSchedule(true); // Play waits for its notes, so the first block has them and the phrase's end
    for (const bool held : {false, true}) {
        songPlays = false;
        engine.setTransportPlaying(false);
        peakOver(0.2);
        if (held) phrase.play({note(0.0, 3.0, 60)});
        peakOver(0.2);
        engine.setGlobalSamplePos(0);
        engine.setTransportPlaying(true);
        playbackEngine.rewindScheduledInstances();
        playbackEngine.schedulePatternInstance(songId, 0.0, 1);
        songPlays = true;
        at(listen(0.6), "######", held ? "the song's first note rings, on the key the phrase held" : "the song's first note rings");
    }
    return 0;
}

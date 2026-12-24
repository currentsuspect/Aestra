// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The Rumble instrument plays the approved voice (FD-80, SPEC-025 R2): note for note the same samples as
// RumbleVoice::render, at any block size, levelled, mono-identical, with slide, cut-off and saved sounds.

#include "Plugin/PluginHost.h"
#include "RumbleInstance.h"
#include "RumblePresetBank.h"
#include "Presets/PresetLibrary.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

using Aestra::Audio::MidiBuffer;
using namespace Aestra::Plugins;

namespace {
int failures = 0;
void check(bool condition, const std::string& message) {
    if (!condition) {
        ++failures;
        std::cerr << "failed: " << message << '\n';
    }
}

struct Note {
    uint64_t frame;
    bool on;
    uint8_t pitch;
    uint8_t velocity = 127; // full velocity plays the approved sound exactly
};

// Plays notes through process() in blocks and returns the left channel; checks right equals left.
std::vector<float> play(RumbleInstance& rumble, const std::vector<Note>& notes, uint64_t frames, uint32_t block) {
    std::vector<float> out;
    out.reserve(frames);
    std::vector<float> left(block), right(block);
    float* outputs[2] = {left.data(), right.data()};
    for (uint64_t start = 0; start < frames; start += block) {
        const uint32_t n = static_cast<uint32_t>(std::min<uint64_t>(block, frames - start));
        MidiBuffer midi;
        for (const Note& note : notes) {
            if (note.frame >= start && note.frame < start + n) {
                const uint32_t offset = static_cast<uint32_t>(note.frame - start);
                if (note.on) {
                    midi.addNoteOn(1, note.pitch, note.velocity, offset);
                } else {
                    midi.addNoteOff(1, note.pitch, 0, offset);
                }
            }
        }
        rumble.process(nullptr, outputs, 0, 2, n, &midi, nullptr);
        for (uint32_t i = 0; i < n; ++i) {
            if (left[i] != right[i] || !std::isfinite(left[i])) {
                check(false, "output is finite and the same on both sides");
                return out;
            }
            out.push_back(left[i]);
        }
    }
    return out;
}

void ready(RumbleInstance& rumble, double rate, uint32_t block) {
    rumble.initialize(rate, block);
    rumble.activate();
    check(rumble.waitForLevels(30000), "levels for C3 to C6 are found");
}

// The DAW's root note is C3 (MIDI 60, Aestra's naming). Pressing it plays the sound at its home pitch, the
// low C0 (MIDI 24) the sketch was approved at, the way a sampler plays its root key (founder, 2026-11-12).
void c3PlaysTheSoundAtItsHomePitch() {
    const RumbleSound sound = rumbleSoundOf(kRumbleFactoryPresets[0]);
    const auto reference = RumbleVoice::render(sound, 24, 48000.0);
    RumbleInstance rumble;
    rumble.setSound(sound);
    ready(rumble, 48000.0, 256);
    const auto out = play(rumble, {{0, true, 60}, {4800, false, 60}}, reference.size(), 256);
    double worst = 0.0;
    for (size_t i = 0; i < out.size(); ++i) {
        worst = std::max(worst, std::fabs(static_cast<double>(out[i]) - reference[i]));
    }
    check(worst < 1.0e-6, "key C3 plays the sound at C0 (worst " + std::to_string(worst) + ")");
}

void playsTheApprovedVoiceExactly() {
    // Every starting sound at two notes in one block size, and the first at every block size and more notes.
    for (size_t index = 0; index < kRumbleFactoryPresets.size(); ++index) {
        const auto& preset = kRumbleFactoryPresets[index];
        const RumbleSound sound = rumbleSoundOf(preset);
        const std::vector<int> notes = index == 0 ? std::vector<int>{24, 29, 36, 43} : std::vector<int>{29, 36};
        const std::vector<uint32_t> blocks = index == 0 ? std::vector<uint32_t>{1, 64, 127, 512} : std::vector<uint32_t>{127};
        for (int note : notes) {
            const auto reference = RumbleVoice::render(sound, note, 48000.0);
            for (uint32_t block : blocks) {
                RumbleInstance rumble;
                rumble.setSound(sound);
                ready(rumble, 48000.0, block);
                const auto out = play(rumble, {{0, true, static_cast<uint8_t>(note + 36)}, {4800, false, static_cast<uint8_t>(note + 36)}},
                                      reference.size() + 2000, block);
                double worst = 0.0;
                for (size_t i = 0; i < out.size(); ++i) {
                    const double expected = i < reference.size() ? reference[i] : 0.0;
                    worst = std::max(worst, std::fabs(out[i] - expected));
                }
                check(worst < 1.0e-6, std::string(preset.name) + " note " + std::to_string(note) + " block " +
                                          std::to_string(block) + " plays the approved sound (worst " + std::to_string(worst) + ")");
            }
        }
    }
}

void everyNoteIsLevelled() {
    RumbleInstance rumble;
    rumble.setSound(rumbleSoundOf(kRumbleFactoryPresets[5])); // Hard clip: the loudest raw sound
    ready(rumble, 44100.0, 256);
    for (int note = 60; note <= 96; note += 5) {
        const auto out = play(rumble, {{0, true, static_cast<uint8_t>(note)}}, 44100 * 5, 256);
        float peak = 0.0f;
        for (float v : out) {
            peak = std::max(peak, std::fabs(v));
        }
        check(std::fabs(peak - 0.85f) < 1.0e-4f, "note " + std::to_string(note) + " peaks at the levelled 0.85, got " + std::to_string(peak));
    }
}

void aKeyOutsideTheRangeIsLevelledWhenPlayed() {
    RumbleInstance rumble;
    ready(rumble, 48000.0, 128);
    play(rumble, {{0, true, 108}}, 48000, 128); // C7, above the range: borrows the nearest level and asks for its own
    bool levelled = false;
    for (int i = 0; i < 400 && !levelled; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        const auto out = play(rumble, {{0, true, 108}}, 48000 * 2, 128);
        float peak = 0.0f;
        for (float v : out) {
            peak = std::max(peak, std::fabs(v));
        }
        levelled = std::fabs(peak - 0.85f) < 1.0e-4f;
    }
    check(levelled, "a key played outside C3 to C6 gets its own exact level soon after");
}

void aNewNoteCutsTheOldOneCleanly() {
    RumbleInstance rumble;
    rumble.setSound(rumbleSoundOf(kRumbleFactoryPresets[3])); // Long tail: still loud when cut
    ready(rumble, 48000.0, 256);
    const auto out = play(rumble, {{0, true, 65}, {200, false, 65}, {24000, true, 67}}, 72000, 256);
    float peak = 0.0f;
    for (float v : out) {
        peak = std::max(peak, std::fabs(v));
    }
    check(peak <= 0.99f, "a cut never pushes the output past full scale (" + std::to_string(peak) + ")");
    RumbleInstance solo;
    solo.setSound(rumbleSoundOf(kRumbleFactoryPresets[3]));
    ready(solo, 48000.0, 256);
    const auto alone = play(solo, {{0, true, 67}}, 48000, 256);
    // 30 ms after the cut the old note is gone: only the new note sounds.
    double worst = 0.0;
    for (size_t i = 24000 + 1440; i < 24000 + 4800; ++i) {
        worst = std::max(worst, static_cast<double>(std::fabs(out[i] - alone[i - 24000])));
    }
    check(worst < 1.0e-6, "the old note is gone 30 ms after a new one starts");
}

void slideOnlyWhenNotesOverlapAndSlideIsOn() {
    RumbleSound glide = rumbleSoundOf(kRumbleFactoryPresets[6]); // Glide lead: Slide 0.5
    RumbleInstance rumble;
    rumble.setSound(glide);
    ready(rumble, 48000.0, 64);
    const auto slid = play(rumble, {{0, true, 65}, {9600, true, 72}, {14400, false, 65}}, 30000, 64);
    RumbleInstance fresh;
    fresh.setSound(glide);
    ready(fresh, 48000.0, 64);
    const auto restarted = play(fresh, {{0, true, 65}, {9000, false, 65}, {9600, true, 72}}, 30000, 64);
    double differs = 0.0;
    for (size_t i = 9600; i < 14400; ++i) {
        differs = std::max(differs, static_cast<double>(std::fabs(slid[i] - restarted[i])));
    }
    check(differs > 0.05, "an overlapping note with Slide on bends the ringing note instead of starting again");

    glide[RumbleSound::Slide] = 0.0;
    RumbleInstance off;
    off.setSound(glide);
    ready(off, 48000.0, 64);
    RumbleInstance offFresh;
    offFresh.setSound(glide);
    ready(offFresh, 48000.0, 64);
    const auto a = play(off, {{0, true, 65}, {9600, true, 72}}, 20000, 64);
    const auto b = play(offFresh, {{0, true, 65}, {9000, false, 65}, {9600, true, 72}}, 20000, 64);
    double same = 0.0;
    for (size_t i = 0; i < a.size(); ++i) {
        same = std::max(same, static_cast<double>(std::fabs(a[i] - b[i])));
    }
    check(same < 1.0e-6, "with Slide off an overlapping note simply starts again");
}

void soundsSaveAndLoad() {
    RumbleInstance a;
    RumbleSound sound = rumbleSoundOf(kRumbleFactoryPresets[2]);
    sound[RumbleSound::Hold] = 0.77;
    sound.seed = 123456789u;
    a.setSound(sound);
    const auto state = a.saveState();
    RumbleInstance b;
    check(b.loadState(state), "a saved sound loads");
    const RumbleSound loaded = b.sound();
    for (size_t id = 0; id < RumbleSound::Count; ++id) {
        check(std::fabs(loaded[id] - static_cast<float>(sound[id])) < 1.0e-6, std::string("setting ") + RumbleInstance::parameterKey(static_cast<uint32_t>(id)) + " survives saving");
    }
    check(loaded.seed == sound.seed, "the click grain survives saving");
    const std::string oldEngine = R"({"schema":"rumble-preset","version":1,"params":{"AmpDecay":0.5}})";
    check(!b.loadState(std::vector<uint8_t>(oldEngine.begin(), oldEngine.end())), "the old engine's state is not taken as a sound");
    check(b.getParameterCount() == RumbleInstance::kParameterCount && b.getParameters().size() == RumbleInstance::kParameterCount, "fifteen sound settings and Velocity");
    b.setParameter(0, 7.0f);
    check(b.getParameter(0) == 1.0f, "settings are kept in range");
    check(!b.getParameterDisplay(RumbleSound::ClipType).empty(), "every setting has words");
}

void softerHitsPlayQuieter() {
    auto peakOf = [](const std::vector<float>& out) {
        float peak = 0.0f;
        for (float v : out) {
            peak = std::max(peak, std::fabs(v));
        }
        return peak;
    };
    for (float amount : {0.0f, 0.5f, 1.0f}) {
        RumbleInstance rumble;
        rumble.setParameter(RumbleInstance::kVelocity, amount);
        ready(rumble, 48000.0, 256);
        const float full = peakOf(play(rumble, {{0, true, 72, 127}}, 48000 * 2, 256));
        const float half = peakOf(play(rumble, {{0, true, 72, 64}}, 48000 * 2, 256));
        const float soft = peakOf(play(rumble, {{0, true, 72, 1}}, 48000 * 2, 256));
        check(std::fabs(full - 0.85f) < 1.0e-4f, "a full-velocity hit is the levelled sound at any Velocity setting");
        const double halfDb = 20.0 * std::log10(half / full);
        const double softDb = 20.0 * std::log10(soft / full);
        const double expectHalf = -amount * 30.0 * (1.0 - 64.0 / 127.0);
        const double expectSoft = -amount * 30.0 * (1.0 - 1.0 / 127.0);
        check(std::fabs(halfDb - expectHalf) < 0.01 && std::fabs(softDb - expectSoft) < 0.01,
              "Velocity " + std::to_string(amount) + ": velocity 64 is " + std::to_string(halfDb) + " dB, velocity 1 is " +
                  std::to_string(softDb) + " dB");
    }
    RumbleInstance saved;
    saved.setParameter(RumbleInstance::kVelocity, 0.8f);
    RumbleInstance loaded;
    loaded.loadState(saved.saveState());
    check(std::fabs(loaded.getParameter(RumbleInstance::kVelocity) - 0.8f) < 1.0e-6f, "Velocity is saved with the sound");
}

void inactiveIsSilent() {
    RumbleInstance rumble;
    rumble.initialize(48000.0, 64);
    std::vector<float> left(64, 0.3f), right(64, -0.3f);
    float* outputs[2] = {left.data(), right.data()};
    MidiBuffer midi;
    midi.addNoteOn(1, 36, 100, 0);
    rumble.process(nullptr, outputs, 0, 2, 64, &midi, nullptr);
    check(std::all_of(left.begin(), left.end(), [](float v) { return v == 0.0f; }), "an inactive Rumble writes silence");
}

void costsLittleToPlay() {
    RumbleInstance rumble;
    ready(rumble, 48000.0, 512);
    std::vector<Note> notes;
    for (uint64_t f = 0; f < 48000 * 10; f += 6000) {
        notes.push_back({f, true, static_cast<uint8_t>(65 + (f / 6000) % 8)});
        notes.push_back({f + 3000, false, static_cast<uint8_t>(65 + (f / 6000) % 8)});
    }
    const auto start = std::chrono::steady_clock::now();
    play(rumble, notes, 48000 * 10, 512);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::cout << "10 s of notes played in " << seconds * 1000.0 << " ms (" << seconds * 10.0 << " % of one core)\n";
    check(seconds < 2.0, "playing costs well under real time");
}
} // namespace

// Review findings on #1365: the output stays under full scale whatever is played, bad input never reaches the
// voice, a corrupt saved seed is refused safely, and a factory sound keeps its click grain wherever it is chosen.
void neverPastFullScale() {
    RumbleInstance rumble;
    RumbleSound loud = rumbleSoundOf(kRumbleFactoryPresets[5]); // Hard clip
    rumble.setSound(loud);
    rumble.initialize(48000.0, 64);
    rumble.activate(); // levels not waited for: the first notes use a guess
    std::vector<Note> notes;
    for (uint64_t f = 0; f < 48000; f += 300) notes.push_back({f, true, static_cast<uint8_t>(60 + (f / 300) % 13)});
    float peak = 0.0f;
    for (float v : play(rumble, notes, 48000, 64)) peak = std::max(peak, std::fabs(v));
    check(peak <= 0.99f, "fast overlapping notes before the levels are found stay under full scale (" + std::to_string(peak) + ")");

    RumbleInstance single;
    single.setSound(rumbleSoundOf(kRumbleFactoryPresets[0]));
    ready(single, 48000.0, 256);
    const auto reference = RumbleVoice::render(rumbleSoundOf(kRumbleFactoryPresets[0]), 24, 48000.0);
    const auto out = play(single, {{0, true, 60}}, reference.size(), 256);
    double worst = 0.0;
    for (size_t i = 0; i < out.size(); ++i) worst = std::max(worst, std::fabs(out[i] - static_cast<double>(reference[i])));
    check(worst < 1.0e-6, "a single note is still exactly the approved sound under the ceiling");
}

void badInputIsRefused() {
    RumbleInstance rumble;
    const RumbleSound before = rumble.sound();
    RumbleSound bad = before;
    bad[RumbleSound::Punch] = std::nan("");
    rumble.setSound(bad);
    check(std::isfinite(rumble.sound()[RumbleSound::Punch]), "a NaN setting keeps the old value");

    for (const char* seed : {"-5", "1e12", "4294967296"}) {
        const std::string state = std::string("{\"schema\":\"rumble-sound\",\"version\":2,\"params\":{},\"seed\":") + seed + "}";
        RumbleInstance r;
        const bool ok = r.loadState(std::vector<uint8_t>(state.begin(), state.end()));
        check(ok && r.sound().seed == rumbleDefaultSound().seed, std::string("an out-of-range seed (") + seed + ") falls back to the default");
    }
}

void factorySoundsKeepTheirGrain() {
    const auto presets = Aestra::Audio::Presets::factoryPresets("com.Aestrastudios.rumble");
    check(presets.size() == kRumbleFactoryPresets.size(), "the shared preset bar lists the seven sounds");
    for (size_t i = 0; i < presets.size() && i < kRumbleFactoryPresets.size(); ++i) {
        RumbleInstance r;
        check(r.loadState(presets[i].state), presets[i].name + " carries its state");
        check(r.sound().seed == kRumbleFactoryPresets[i].seed, presets[i].name + " keeps its own click grain");
    }
}

// R6 (first part): picking a sound plays it once, without a key or the transport, from the audio thread's own
// next block. The request is an atomic: nothing heavy or blocking on either side.
void anAuditionPlaysThePickedSound() {
    RumbleInstance rumble;
    rumble.setSound(rumbleSoundOf(kRumbleFactoryPresets[0]));
    ready(rumble, 48000.0, 256);
    rumble.audition(60);
    const auto reference = RumbleVoice::render(rumbleSoundOf(kRumbleFactoryPresets[0]), 24, 48000.0);
    const auto out = play(rumble, {}, reference.size(), 256);
    double worst = 0.0;
    for (size_t i = 0; i < out.size(); ++i) worst = std::max(worst, std::fabs(out[i] - static_cast<double>(reference[i])));
    check(worst < 1.0e-6, "an audition of C3 plays the sound at its home pitch, exactly (worst " + std::to_string(worst) + ")");
    const auto after = play(rumble, {}, 4800, 256);
    float rest = 0.0f;
    for (float v : after) rest = std::max(rest, std::fabs(v));
    check(rest == 0.0f, "and plays once");
}

// The pitch wheel of a connected keyboard: two semitones each way, and back at rest the approved sound exactly.
void thePitchWheelBendsTheRingingNote() {
    const auto tone = [](int wheel, bool reset) {
        RumbleInstance rumble;
        rumble.setSound(rumbleSoundOf(kRumbleFactoryPresets[0]));
        ready(rumble, 48000.0, 256);
        const auto send = [&](uint8_t status, uint8_t a, uint8_t b) {
            std::vector<float> left(256), right(256);
            float* outputs[2] = {left.data(), right.data()};
            MidiBuffer midi;
            const uint8_t bytes[3] = {status, a, b};
            midi.addEvent(0, bytes, 3);
            rumble.process(nullptr, outputs, 0, 2, 256, &midi, nullptr);
        };
        if (wheel != 8192) send(0xE0, wheel & 0x7F, static_cast<uint8_t>(wheel >> 7));
        if (reset) send(0xB0, 121, 0);
        return play(rumble, {{0, true, 72}}, 48000, 256);
    };
    // The body's pitch, from the time between its first and last upward zero crossing.
    const auto pitch = [](const std::vector<float>& x) {
        double first = -1.0, last = -1.0;
        int cycles = -1;
        for (size_t i = 14400; i + 1 < 33600; ++i)
            if (x[i] <= 0.0f && x[i + 1] > 0.0f) {
                last = static_cast<double>(i) + x[i] / (x[i] - x[i + 1]);
                if (first < 0.0) first = last;
                ++cycles;
            }
        return cycles > 0 ? 48000.0 * cycles / (last - first) : 0.0;
    };
    const auto rest = tone(8192, false);
    const auto semitones = [&](const std::vector<float>& x) { return 12.0 * std::log2(pitch(x) / pitch(rest)); };
    const double up = semitones(tone(16383, false)), down = semitones(tone(0, false));
    check(std::fabs(up - 2.0) < 0.05, "the wheel all the way up is two semitones (" + std::to_string(up) + ")");
    check(std::fabs(down + 2.0) < 0.05, "all the way down is two semitones (" + std::to_string(down) + ")");
    check(tone(16383, true) == rest, "after a reset the note is exactly the sound with the wheel never touched");
}

int main() {
    thePitchWheelBendsTheRingingNote();
    c3PlaysTheSoundAtItsHomePitch();
    playsTheApprovedVoiceExactly();
    everyNoteIsLevelled();
    aKeyOutsideTheRangeIsLevelledWhenPlayed();
    aNewNoteCutsTheOldOneCleanly();
    slideOnlyWhenNotesOverlapAndSlideIsOn();
    soundsSaveAndLoad();
    softerHitsPlayQuieter();
    inactiveIsSilent();
    costsLittleToPlay();
    neverPastFullScale();
    badInputIsRefused();
    factorySoundsKeepTheirGrain();
    anAuditionPlaysThePickedSound();
    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "RumbleInstanceTest passed\n";
    return 0;
}

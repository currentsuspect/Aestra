// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// The sampler under a real keyboard: sustain pedal, pitch wheel, mod wheel. Pitches are measured from the output.

#include "Plugin/SamplerPlugin.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

using namespace Aestra::Audio;

namespace {

constexpr uint32_t kSampleRate = 48000;
constexpr uint32_t kBlock = 256;
constexpr uint8_t kNote = 60;
constexpr uint8_t kVelocity = 110;
// A held 0.3-peak sine at velocity 110 measures ~0.0495 at the sampler output (velocity and pan law),
// so 'audible' is anything above 0.02 and 'silent' anything below 1e-4.
constexpr float kAudible = 0.02f;

int g_failures = 0;
void expect(bool ok, const std::string& what) {
    std::cout << "  " << (ok ? "PASS " : "FAIL ") << what << "\n";
    if (!ok) ++g_failures;
}

void le16(std::ofstream& o, uint16_t v) { o.put(char(v & 0xff)); o.put(char((v >> 8) & 0xff)); }
void le32(std::ofstream& o, uint32_t v) { le16(o, uint16_t(v & 0xffff)); le16(o, uint16_t(v >> 16)); }

// 2 s of 220 Hz sine at 0.3: longer than anything the test renders.
bool writeWav(const std::filesystem::path& path) {
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    const uint32_t frames = kSampleRate * 2, bytes = frames * 2;
    out.write("RIFF", 4); le32(out, 36 + bytes); out.write("WAVEfmt ", 8); le32(out, 16);
    le16(out, 1); le16(out, 1); le32(out, kSampleRate); le32(out, kSampleRate * 2); le16(out, 2); le16(out, 16);
    out.write("data", 4); le32(out, bytes);
    for (uint32_t i = 0; i < frames; ++i) {
        const double t = double(i) / kSampleRate;
        le16(out, uint16_t(int16_t(std::sin(6.28318530717958647692 * 220.0 * t) * 0.3 * 32767.0)));
    }
    return true;
}

struct Rig {
    Plugins::SamplerPlugin sampler;
    std::vector<float> l = std::vector<float>(kBlock), r = std::vector<float>(kBlock);
    bool init(const std::filesystem::path& wav, float release) {
        if (!sampler.initialize(kSampleRate, kBlock) || !sampler.loadSample(wav.string())) return false;
        sampler.setRootMidiNote(60);
        sampler.setMaxVoices(8);
        sampler.setEnvelope(0.001f, 0.05f, 1.0f, release); // full sustain: a held note never decays by itself
        sampler.activate();
        return true;
    }
    float block(const MidiBuffer* midi) {
        std::fill(l.begin(), l.end(), 0.0f);
        std::fill(r.begin(), r.end(), 0.0f);
        float* outs[] = {l.data(), r.data()};
        sampler.process(nullptr, outs, 0, 2, kBlock, midi, nullptr);
        float peak = 0.0f;
        for (float v : l) peak = std::max(peak, std::abs(v));
        return peak;
    }
};

void cc(MidiBuffer& m, uint8_t controller, uint8_t value) {
    const uint8_t d[3] = {0xB0, controller, value};
    m.addEvent(0, d, 3);
}

void wheel(MidiBuffer& m, int bend) { // 0..16383, 8192 at rest
    const uint8_t d[3] = {0xE0, static_cast<uint8_t>(bend & 0x7F), static_cast<uint8_t>(bend >> 7)};
    m.addEvent(0, d, 3);
}

float run(Rig& rig, int blocks) {
    float last = 0.0f;
    for (int b = 0; b < blocks; ++b) last = rig.block(nullptr);
    return last;
}

std::vector<float> record(Rig& rig, int blocks) {
    std::vector<float> out;
    for (int b = 0; b < blocks; ++b) {
        rig.block(nullptr);
        out.insert(out.end(), rig.l.begin(), rig.l.end());
    }
    return out;
}

// Frequency from the first to the last rising zero crossing, each placed between its two samples.
double hz(const std::vector<float>& v, size_t from, size_t to) {
    double first = -1.0, last = -1.0;
    int cycles = -1;
    for (size_t i = from + 1; i < to; ++i) {
        if (v[i - 1] < 0.0f && v[i] >= 0.0f) {
            last = double(i - 1) + v[i - 1] / double(v[i - 1] - v[i]);
            if (first < 0.0) first = last;
            ++cycles;
        }
    }
    return cycles > 0 ? cycles * double(kSampleRate) / (last - first) : 0.0;
}

} // namespace

int main() {
    const auto wav = std::filesystem::temp_directory_path() /
                     ("sampler_controllers_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".wav");
    if (!writeWav(wav)) { std::cerr << "[FAIL] cannot write wav\n"; return 1; }
    const auto start = [&](Rig& rig, int polyphony = 8) {
        if (!rig.init(wav, 0.010f)) { std::cerr << "[FAIL] init\n"; std::exit(1); }
        rig.sampler.setMaxVoices(polyphony);
    };
    const auto cents = [](double a, double b) { return 1200.0 * std::log2(a / b); };

    std::cout << "sustain pedal\n";
    {
        Rig rig; start(rig);
        MidiBuffer on; on.addNoteOn(1, kNote, kVelocity, 0); rig.block(&on);
        MidiBuffer off; off.addNoteOff(1, kNote, 0, 0); rig.block(&off);
        expect(run(rig, 8) < 1e-4f, "control: without the pedal, letting go ends the note");
    }
    {
        Rig rig; start(rig);
        MidiBuffer on; cc(on, 64, 127); on.addNoteOn(1, kNote, kVelocity, 0); rig.block(&on);
        MidiBuffer off; off.addNoteOff(1, kNote, 0, 0); rig.block(&off);
        expect(run(rig, 20) > kAudible, "with the pedal down the note keeps ringing after the key is up");
        MidiBuffer up; cc(up, 64, 0); rig.block(&up);
        expect(run(rig, 8) < 1e-4f, "and ends when the pedal comes up");
    }
    {
        Rig rig; start(rig);
        MidiBuffer on; cc(on, 64, 127); on.addNoteOn(1, kNote, kVelocity, 0); rig.block(&on);
        MidiBuffer up; cc(up, 64, 0); rig.block(&up);
        expect(run(rig, 20) > kAudible, "a key that is still held survives the pedal coming up");
    }
    {
        Rig rig; start(rig);
        MidiBuffer on; cc(on, 64, 127); on.addNoteOn(1, kNote, kVelocity, 0); rig.block(&on);
        MidiBuffer again; again.addNoteOff(1, kNote, 0, 0); again.addNoteOn(1, kNote, kVelocity, 0); rig.block(&again);
        MidiBuffer up; cc(up, 64, 0); rig.block(&up);
        expect(run(rig, 20) > kAudible, "the same key struck again: pedal up ends the first strike, not the held one");
        MidiBuffer off; off.addNoteOff(1, kNote, 0, 0); rig.block(&off);
        expect(run(rig, 8) < 1e-4f, "and letting go ends that one too");
    }

    std::cout << "pitch wheel\n";
    {
        Rig rig; start(rig);
        MidiBuffer on; on.addNoteOn(1, kNote, kVelocity, 0); rig.block(&on);
        const auto rest = record(rig, 40);
        MidiBuffer top; wheel(top, 16383); rig.block(&top);
        const auto up = record(rig, 60);
        MidiBuffer bottom; wheel(bottom, 0); rig.block(&bottom);
        const auto down = record(rig, 60);
        MidiBuffer centre; wheel(centre, 8192); rig.block(&centre);
        const auto back = record(rig, 60);
        const size_t from = 4800;
        const double f0 = hz(rest, 1000, rest.size());
        const double u = cents(hz(up, from, up.size()), f0), d = cents(hz(down, from, down.size()), f0);
        expect(std::abs(u - 200.0) < 1.0, "all the way up is two semitones (" + std::to_string(u) + " cents)");
        expect(std::abs(d + 200.0) < 1.0, "all the way down is two semitones (" + std::to_string(d) + " cents)");
        const double b = cents(hz(back, from, back.size()), f0);
        expect(std::abs(b) < 0.1, "back at rest is back in tune (" + std::to_string(b) + " cents)");
        // The wheel sends steps. The largest sample-to-sample move must stay what the sine itself makes at that pitch.
        float step = 0.0f, peak = 0.0f;
        for (size_t i = 1; i < up.size(); ++i) { step = std::max(step, std::abs(up[i] - up[i - 1])); peak = std::max(peak, std::abs(up[i])); }
        expect(step < peak * 2.0f * 3.14159265f * 260.0f / kSampleRate, "no click when the wheel jumps");
    }

    std::cout << "mod wheel\n";
    {
        Rig rig; start(rig);
        MidiBuffer on; cc(on, 1, 127); on.addNoteOn(1, kNote, kVelocity, 0); rig.block(&on);
        const auto out = record(rig, 180);
        double lo = 1e9, hi = 0.0;
        for (size_t at = 4800; at + 1200 < out.size(); at += 300) {
            const double f = hz(out, at, at + 1200);
            lo = std::min(lo, f); hi = std::max(hi, f);
        }
        const double swing = cents(hi, lo);
        expect(swing > 60.0 && swing < 110.0, "full mod wheel is a vibrato of about a semitone peak to peak (" + std::to_string(swing) + " cents)");
        const double middle = cents(hz(out, 4800, 4800 + size_t(3 * kSampleRate / 5.5)), 220.0);
        expect(std::abs(middle) < 6.0, "around the note, not above or below it (" + std::to_string(middle) + " cents)");
    }

    std::cout << "at rest nothing changes\n";
    {
        Rig a, b; start(a); start(b);
        MidiBuffer plain; plain.addNoteOn(1, kNote, kVelocity, 0);
        MidiBuffer touched; wheel(touched, 8192); cc(touched, 1, 0); cc(touched, 64, 0); cc(touched, 7, 90);
        touched.addNoteOn(1, kNote, kVelocity, 0);
        a.block(&plain); b.block(&touched);
        bool same = a.l == b.l;
        for (int i = 0; i < 60; ++i) { a.block(nullptr); b.block(nullptr); same = same && a.l == b.l && a.r == b.r; }
        expect(same, "resting wheels leave every sample identical");
    }

    std::cout << "stop and panic\n";
    {
        Rig rig; start(rig);
        MidiBuffer on; cc(on, 64, 127); wheel(on, 16383); on.addNoteOn(1, kNote, kVelocity, 0); rig.block(&on);
        MidiBuffer panic; cc(panic, 120, 0); cc(panic, 121, 0); cc(panic, 123, 0); rig.block(&panic);
        run(rig, 60);
        MidiBuffer next; next.addNoteOn(1, kNote, kVelocity, 0); rig.block(&next);
        const auto out = record(rig, 40);
        expect(std::abs(cents(hz(out, 1000, out.size()), 220.0)) < 1.0, "after a panic the next note is in tune");
        MidiBuffer off; off.addNoteOff(1, kNote, 0, 0); rig.block(&off);
        expect(run(rig, 8) < 1e-4f, "and the pedal is up");
    }

    std::error_code ec;
    std::filesystem::remove(wav, ec);
    if (g_failures == 0) std::cout << "SamplerControllersTest passed\n";
    return g_failures == 0 ? 0 : 1;
}

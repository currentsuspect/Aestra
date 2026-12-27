// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// A note's own pan and a hosted plugin. The pattern scheduler writes it as 0xA0 (key, 1..127) before the note-on. VST3 used
// to drop it and CLAP passed it on as key pressure; either way moving a note in the Pan lane did nothing on a hosted synth.
#include "Plugin/PluginFactory.h"
#include "Plugin/OutOfProcessPluginInstance.h"
#include "Plugin/VST3Host.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstevents.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

using namespace Aestra::Audio;
namespace SV = Steinberg::Vst;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "  ok   " : "  FAIL ") << what << "\n";
    if (!ok) ++g_failures;
}

/// Remembers the events it is given and plays a steady 0.5 on both sides once it has heard a note.
class RecordingSynth : public SV::IAudioProcessor {
public:
    using tresult = Steinberg::tresult;
    tresult PLUGIN_API queryInterface(const Steinberg::TUID, void**) override { return Steinberg::kNoInterface; }
    Steinberg::uint32 PLUGIN_API addRef() override { return 1; }
    Steinberg::uint32 PLUGIN_API release() override { return 1; }
    tresult PLUGIN_API setBusArrangements(SV::SpeakerArrangement*, Steinberg::int32, SV::SpeakerArrangement*,
                                          Steinberg::int32) override { return Steinberg::kResultOk; }
    tresult PLUGIN_API getBusArrangement(SV::BusDirection, Steinberg::int32, SV::SpeakerArrangement&) override {
        return Steinberg::kResultOk;
    }
    tresult PLUGIN_API canProcessSampleSize(Steinberg::int32) override { return Steinberg::kResultOk; }
    Steinberg::uint32 PLUGIN_API getLatencySamples() override { return 0; }
    tresult PLUGIN_API setupProcessing(SV::ProcessSetup&) override { return Steinberg::kResultOk; }
    tresult PLUGIN_API setProcessing(Steinberg::TBool) override { return Steinberg::kResultOk; }
    Steinberg::uint32 PLUGIN_API getTailSamples() override { return 0; }
    tresult PLUGIN_API process(SV::ProcessData& data) override {
        int from = events.empty() ? data.numSamples : 0;
        for (Steinberg::int32 i = 0; i < data.inputEvents->getEventCount(); ++i) {
            SV::Event e{};
            data.inputEvents->getEvent(i, e);
            from = std::min<int>(from, e.sampleOffset);
            events.push_back(e);
        }
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < data.numSamples; ++i) data.outputs[0].channelBuffers32[c][i] = i >= from ? 0.5f : 0.0f;
        return Steinberg::kResultOk;
    }
    std::vector<SV::Event> events;
};

struct Rig {
    RecordingSynth synth;
    VST3PluginInstance host;
    std::vector<float> left, right;
    explicit Rig(bool together) {
        VST3HostTestAccess::setProcessor(host, &synth);
        VST3HostTestAccess::setPansNotesTogether(host, together);
    }
    ~Rig() { VST3HostTestAccess::setProcessor(host, nullptr); }
    void play(const MidiBuffer& midi, uint32_t frames = 512) {
        std::vector<float> quiet(frames);
        left.assign(frames, 0.0f);
        right.assign(frames, 0.0f);
        const float* in[2] = {quiet.data(), quiet.data()};
        float* out[2] = {left.data(), right.data()};
        host.process(in, out, 2, 2, frames, &midi);
    }
};
void pan(MidiBuffer& m, uint32_t at, uint8_t key, uint8_t value) { const uint8_t b[3] = {0xA0, key, value}; m.addEvent(at, b, 3); }
void on(MidiBuffer& m, uint32_t at, uint8_t key) { const uint8_t b[3] = {0x90, key, 100}; m.addEvent(at, b, 3); }
void off(MidiBuffer& m, uint32_t at, uint8_t key) { const uint8_t b[3] = {0x80, key, 0}; m.addEvent(at, b, 3); }

void vst3SynthThatPansNotes() {
    std::cout << "a VST3 synth that can pan a note\n";
    Rig rig(false);
    MidiBuffer m;
    pan(m, 10, 60, 1);
    pan(m, 10, 64, 127);
    on(m, 10, 60);
    on(m, 10, 64);
    on(m, 10, 67);
    off(m, 200, 60);
    rig.play(m);
    const auto& e = rig.synth.events;
    check(e.size() == 6, "three notes, two pans and a note-off arrive (" + std::to_string(e.size()) + ")");
    if (e.size() != 6) return;
    const auto isPan = [&](size_t i, size_t note, double value) {
        return e[i].type == SV::Event::kNoteExpressionValueEvent && e[i].noteExpressionValue.typeId == SV::kPanTypeID &&
               e[i].noteExpressionValue.noteId == e[note].noteOn.noteId && e[i].noteExpressionValue.value == value &&
               e[i].sampleOffset == 10;
    };
    check(isPan(1, 0, 0.0) && isPan(3, 2, 1.0), "each pan follows its own note, hard left and hard right");
    check(e[0].noteOn.noteId != e[2].noteOn.noteId && e[2].noteOn.noteId != e[4].noteOn.noteId, "every note has its own id");
    check(e[5].type == SV::Event::kNoteOffEvent && e[5].noteOff.noteId == e[0].noteOn.noteId, "and is let go by that id");
    check(rig.left[400] == 0.5f && rig.right[400] == 0.5f, "the host leaves the audio alone");
}

// Stop is a MIDI controller (123), which VST3 has no event for: it was dropped, and a note held at Stop sounded on.
void stopEndsHeldNotes() {
    std::cout << "stop ends what a VST3 synth holds\n";
    Rig rig(false);
    MidiBuffer notes;
    on(notes, 0, 60);
    on(notes, 0, 64);
    off(notes, 100, 64);
    rig.play(notes);
    const auto held = rig.synth.events.empty() ? 0 : rig.synth.events[0].noteOn.noteId;
    rig.synth.events.clear();
    MidiBuffer stop;
    const uint8_t pedalUp[3] = {0xB0, 64, 0}, otherChannel[3] = {0xB1, 123, 0}, allOff[3] = {0xB0, 123, 0};
    stop.addEvent(0, otherChannel, 3);
    stop.addEvent(0, pedalUp, 3);
    rig.play(stop);
    check(rig.synth.events.empty(), "another channel's stop, or the pedal, ends nothing here");
    stop.addEvent(7, allOff, 3);
    stop.addEvent(9, allOff, 3);
    rig.play(stop);
    const auto& e = rig.synth.events;
    check(e.size() == 1 && e[0].type == SV::Event::kNoteOffEvent && e[0].noteOff.pitch == 60 && e[0].noteOff.noteId == held &&
              e[0].sampleOffset == 7,
          "the note still held ends once, by its id (" + std::to_string(e.size()) + " events)");
}

void vst3SynthThatCannot() {
    std::cout << "a VST3 synth that cannot\n";
    Rig rig(true);
    MidiBuffer centre;
    on(centre, 0, 60);
    rig.play(centre);
    check(rig.left == rig.right && rig.left[0] == 0.5f, "a centred note is not touched");

    MidiBuffer right;
    pan(right, 100, 62, 127);
    on(right, 100, 62);
    rig.play(right);
    check(rig.left[99] == 0.5f, "nothing moves before the note");
    check(rig.left[511] < 1e-4f && rig.right[511] == 0.5f, "a note panned right plays right");
    float step = 0.0f;
    for (size_t i = 1; i < rig.left.size(); ++i) step = std::max(step, std::abs(rig.left[i] - rig.left[i - 1]));
    check(step < 0.004f, "and the sound that was still ringing glides there (largest step " + std::to_string(step) + ")");

    MidiBuffer chord;
    pan(chord, 0, 60, 1);
    pan(chord, 0, 64, 127);
    on(chord, 0, 60);
    on(chord, 0, 64);
    rig.play(chord);
    check(std::abs(rig.left[511] - 0.5f) < 1e-4f && std::abs(rig.right[511] - 0.5f) < 1e-4f,
          "two notes together, left and right, share the middle");

    Rig fresh(true);
    MidiBuffer first;
    pan(first, 50, 60, 1);
    on(first, 50, 60);
    fresh.play(first);
    check(fresh.left[50] == 0.5f && fresh.right[50] == 0.0f, "a note out of silence starts where it belongs");
    for (const auto& e : rig.synth.events)
        if (e.type == SV::Event::kNoteExpressionValueEvent) return check(false, "it is not also sent the pan");
    check(true, "it is not also sent the pan");
}

void clapSynth(const char* helper) {
    std::cout << "a CLAP synth, in its own process\n";
    PluginInfo info;
    info.id = info.name = "__aestra_test_clap_note__";
    info.format = PluginFormat::CLAP;
    info.path = "/tmp/aestra-test-plugin.clap";
    info.numAudioInputs = info.numAudioOutputs = 2;
    OutOfProcessPluginFactory factory(helper);
    PluginInstancePtr created;
    factory.createPluginAsync(info, [&](PluginInstancePtr p) { created = std::move(p); });
    if (!created || !created->initialize(48000.0, 256)) return check(false, "the fake plugin starts");
    created->activate();
    check(!created->pansNotesTogether(), "the app does not claim it pans notes together");
    std::vector<float> a(256), b(256), c(256), d(256);
    const float* in[2] = {a.data(), b.data()};
    float* out[2] = {c.data(), d.data()};
    MidiBuffer m, none;
    pan(m, 10, 60, 127);
    on(m, 10, 60);
    created->process(in, out, 2, 2, 256, &m);
    auto& instance = *static_cast<OutOfProcessPluginInstance*>(created.get());
    std::string got;
    for (int i = 0; i < 100 && got.rfind("OK 2", 0) != 0; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        got = instance.sendRawCommandForTest("TESTNOTES");
    }
    check(got.find(" 0:10:0:0:60:0.787402:") != std::string::npos && got.find(" 4:10:0:0:60:1:") != std::string::npos,
          "the note arrives, then its pan as a note expression (" + got + ")");

    // Play: All Sound Off and the first note at once. Surge silences the whole block that carries the former.
    MidiBuffer play;
    const uint8_t soundOff[3] = {0xB0, 120, 0};
    play.addEvent(0, soundOff, 3);
    on(play, 0, 62);
    std::fill(a.begin(), a.end(), 0.5f); // audio in, as an effect gets
    created->process(in, out, 2, 2, 256, &play);
    for (int i = 0; i < 100 && got.rfind("OK 4", 0) != 0; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        got = instance.sendRawCommandForTest("TESTNOTES");
    }
    // The block number is the last field of an event.
    const auto blockOf = [&](const std::string& event) {
        const size_t at = got.find(event);
        if (at == std::string::npos) return -1;
        const std::string token = got.substr(at + 1, got.find(' ', at + 1) - at - 1);
        return std::stoi(token.substr(token.rfind(':') + 1));
    };
    const int ended = blockOf(" 1:0:0:0:60:"), started = blockOf(" 0:0:0:0:62:");
    check(ended > 0 && started > ended, "a first note is not in the block that silences the plugin (" + got + ")");
    const std::string heard = instance.sendRawCommandForTest("TESTHEARD");
    check(heard == "OK 1", "and the audio coming in is heard once, not again for the silencing (" + heard + ")");
}
} // namespace

int main(int argc, char** argv) {
    vst3SynthThatPansNotes();
    vst3SynthThatCannot();
    stopEndsHeldNotes();
    if (argc > 1 && std::filesystem::exists(argv[1])) clapSynth(argv[1]);
    std::cout << (g_failures == 0 ? "NotePanTest passed\n" : "NotePanTest FAILED\n");
    return g_failures == 0 ? 0 : 1;
}

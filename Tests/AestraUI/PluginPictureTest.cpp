// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// PluginPictureTest — the plugin pictures are measurements of the sound, and tell the truth about the plugin.

#include "../Support/NullRenderer.h"
#include "AestraDelayEditor.h"
#include "AestraDriftEditor.h"
#include "AestraFilterEditor.h"
#include "AestraLFOEditor.h"
#include "AestraLimitEditor.h"
#include "AestraOTTEditor.h"
#include "AestraSatEditor.h"
#include "AestraDeEsserEditor.h"
#include "AestraTransientEditor.h"
#include "Plugin/AestraDelay.h"
#include "Plugin/AestraDrift.h"
#include "Plugin/AestraFilter.h"
#include "Plugin/AestraLFO.h"
#include "Plugin/AestraLimit.h"
#include "Plugin/AestraOTT.h"
#include "Plugin/AestraSat.h"
#include "Plugin/AestraDeEsser.h"
#include "Plugin/AestraTransient.h"
#include "Plugin/AestraVerb.h"
#include "Plugin/EffectChain.h"
#include "PluginPicture.h"
#include "VerbPicture.h"

#include <cmath>
#include <iostream>
#include <memory>
#include <set>
#include <string>
#include <vector>

using namespace AestraUI;
using Aestra::Audio::EffectChain;
using Spectrum = EditorKit::PictureSpectrum;
using Verb = Aestra::Audio::Plugins::AestraVerb;

namespace {

int g_failures = 0;
constexpr double kRate = 48000.0;
constexpr uint32_t kBlock = 480; // 10 ms

void check(bool ok, const std::string& what) {
    std::cout << (ok ? "PASS: " : "FAIL: ") << what << "\n";
    if (!ok) ++g_failures;
}

void testSpectrumReadsTrueLevels() {
    Spectrum spectrum;
    Spectrum::Levels levels{};
    std::vector<float> x(Spectrum::kFft);
    for (double hz : {60.0, 1000.0, 9000.0}) {
        for (size_t i = 0; i < x.size(); ++i)
            x[i] = 0.25f * static_cast<float>(std::sin(6.283185307 * hz * static_cast<double>(i) / kRate));
        spectrum.measure(x.data(), kRate, levels);
        int loudest = 0;
        for (int p = 1; p < Spectrum::kPoints; ++p)
            if (levels[static_cast<size_t>(p)] > levels[static_cast<size_t>(loudest)]) loudest = p;
        const float octaves = std::abs(std::log2(Spectrum::frequencyAt(loudest) / static_cast<float>(hz)));
        const float db = levels[static_cast<size_t>(loudest)];
        check(octaves < 0.15f && std::abs(db + 12.04f) < 1.6f,
              std::to_string(static_cast<int>(hz)) + " Hz at -12 dB reads " + std::to_string(db) + " dB in its place");
    }
}

struct Rig {
    std::shared_ptr<Verb> verb = std::make_shared<Verb>();
    EffectChain chain;
    VerbPicture picture;
    double phase = 0.0;

    Rig() : picture((verb->initialize(kRate, kBlock), verb->activate(), verb)) {
        chain.prepare(kRate, kBlock);
        chain.insertPlugin(0, verb);
    }
    void run(double seconds, float level, double hz = 1000.0) {
        std::vector<float> l(kBlock), r(kBlock);
        const int blocks = static_cast<int>(std::lround(seconds * 100.0));
        for (int b = 0; b < blocks; ++b) {
            for (uint32_t i = 0; i < kBlock; ++i, phase += 6.283185307 * hz / kRate)
                l[i] = r[i] = level * static_cast<float>(std::sin(phase));
            float* io[2] = {l.data(), r.data()};
            chain.process(io, 2, kBlock);
            picture.update(0.01);
        }
    }
};

VerbPicture::Room twoSeconds() {
    VerbPicture::Room room;
    room.seconds = 2.0f;
    room.predelaySeconds = 0.1f;
    room.decaySecondsAt = [](float hz) { return hz > 4000.0f ? 0.5f : 2.0f; };
    return room;
}

void testTheRoomHoldsWhatArrived() {
    Rig rig;
    rig.picture.setRoom(twoSeconds());
    rig.run(0.5, 0.5f);
    const float arriving = rig.picture.arrivingDb(1000.0f);
    check(std::abs(arriving + 6.0f) < 1.6f, "the front line is the sound arriving now");
    check(rig.picture.heldDb(1000.0f, 0.05f) <= Spectrum::kFloorDb, "the room is silent until the predelay is over");
    rig.run(1.0, 0.0f);
    check(rig.picture.arrivingDb(1000.0f) < -100.0f, "silence arrives as silence");
    const float held = rig.picture.heldDb(1000.0f, 1.1f); // one second in a two second room: 30 dB down
    check(std::abs(held - (arriving - 30.0f)) < 2.0f, "a sound one second into a 2 s room is 30 dB down (" +
                                                          std::to_string(held - arriving) + ")");
    check(rig.picture.heldDb(1000.0f, 0.5f) < -100.0f, "and it stands where it arrived, with silence in front of it");
}

void testDampingAndCutsLowerTheirOwnFrequencies() {
    Rig rig;
    auto room = twoSeconds();
    rig.picture.setRoom(room);
    rig.run(0.5, 0.5f, 8000.0);
    const float arriving = rig.picture.arrivingDb(8000.0f);
    rig.run(0.5, 0.0f);
    check(rig.picture.heldDb(8000.0f, 0.6f) < arriving - 55.0f, "a damped top is gone in its own, shorter time");
    room.highCutHz = 1000.0f;
    Rig cut;
    cut.picture.setRoom(room);
    cut.run(0.5, 0.5f, 8000.0);
    check(cut.picture.heldDb(8000.0f, 0.1f) < arriving - 15.0f, "High Cut keeps the top out of the room");
}

void testFreezeHoldsTheRoom() {
    Rig rig;
    auto room = twoSeconds();
    rig.picture.setRoom(room);
    rig.run(1.0, 0.5f);
    const float before = rig.picture.heldDb(1000.0f, 0.5f);
    room.frozen = true;
    rig.picture.setRoom(room);
    rig.run(3.0, 0.0f);
    check(rig.picture.heldDb(1000.0f, 0.5f) == before, "a frozen room keeps its tail");
    rig.run(0.5, 0.5f, 5000.0);
    check(rig.picture.arrivingDb(5000.0f) > -10.0f, "the front line still shows what is playing");
    check(rig.picture.heldDb(1000.0f, 0.5f) == before, "and nothing new gets in");
}

void testAStoppedPluginGoesQuiet() {
    Rig rig;
    rig.picture.setRoom(twoSeconds());
    rig.run(0.5, 0.5f);
    for (int i = 0; i < 40; ++i) rig.picture.update(0.01); // the plugin is no longer run
    check(rig.picture.arrivingDb(1000.0f) < -100.0f, "a plugin that stops running does not leave a frozen sound up");
}

// The picture's decay by frequency against the reverb itself, in its own bands, from an impulse.
void testDecayMatchesTheReverb() {
    for (float damping : {0.0f, 0.5f}) {
        Verb verb;
        verb.initialize(kRate, 256);
        verb.activate();
        verb.setParameter(Verb::kMix, 1.0f);
        verb.setParameter(Verb::kPredelayMs, 0.0f);
        verb.setParameter(Verb::kDamping, damping);
        verb.setParameter(Verb::kModDepth, 0.0f);
        std::vector<float> in(256, 0.0f), l(256), r(256), ir;
        const float* ip[2] = {in.data(), in.data()};
        float* op[2] = {l.data(), r.data()};
        for (int k = 0; k < 200; ++k) verb.process(ip, op, 2, 2, 256);
        for (int k = 0; k < 700; ++k) {
            in[0] = k == 0 ? 1.0f : 0.0f;
            verb.process(ip, op, 2, 2, 256);
            ir.insert(ir.end(), l.begin(), l.end());
        }
        Spectrum spectrum;
        for (float hz : {500.0f, 2000.0f, 6000.0f}) {
            // Average power of the octave around hz in a window, then the slope between an early and a later one.
            const auto levelAt = [&](double seconds) {
                double power = 0.0;
                for (int w = 0; w < 4; ++w) {
                    Spectrum::Levels levels{};
                    spectrum.measure(ir.data() + static_cast<size_t>((seconds + w * 0.03) * kRate), kRate, levels);
                    for (int p = 0; p < Spectrum::kPoints; ++p)
                        if (std::abs(std::log2(Spectrum::frequencyAt(p) / hz)) < 0.5f)
                            power += std::pow(10.0, levels[static_cast<size_t>(p)] / 10.0);
                }
                return 10.0 * std::log10(power);
            };
            const double told = verb.decaySecondsAt(hz);
            const double from = 0.15, span = std::min(1.5, told * 0.5);
            const double measured = 60.0 * span / (levelAt(from) - levelAt(from + span));
            check(measured > told * 0.75 && measured < told * 1.33,
                  "damping " + std::to_string(damping) + ", " + std::to_string(static_cast<int>(hz)) + " Hz: drawn " +
                      std::to_string(told) + " s, the reverb takes " + std::to_string(measured) + " s");
        }
    }
}

void testItDrawsInEveryState() {
    Aestra::Testing::NullRenderer renderer;
    Rig rig;
    auto room = twoSeconds();
    for (int state = 0; state < 4; ++state) {
        room.frozen = state == 1;
        room.bypassed = state == 2;
        room.seconds = state == 3 ? 40.0f : 0.2f; // longer than the history, and shorter than a line
        rig.picture.setRoom(room);
        rig.run(0.2, 0.5f);
        rig.picture.draw(renderer, NUIRect(0.0f, 0.0f, 736.0f, 248.0f));
    }
    check(true, "held, bypassed, very long and very short rooms all draw");
}

std::vector<float> tones(std::initializer_list<std::pair<double, float>> parts) {
    std::vector<float> x(Spectrum::kFft, 0.0f);
    for (const auto& [hz, level] : parts)
        for (size_t i = 0; i < x.size(); ++i)
            x[i] += level * static_cast<float>(std::sin(6.283185307 * hz * static_cast<double>(i) / kRate));
    return x;
}

std::vector<EditorKit::PictureNote> notesOf(const std::vector<float>& x) {
    Spectrum spectrum;
    Spectrum::Levels levels{};
    spectrum.measure(x.data(), kRate, levels);
    return EditorKit::notesIn(spectrum.magnitudes(), kRate);
}

void testNotesAreFoundWhereTheySound() {
    const auto has = [](const std::vector<EditorKit::PictureNote>& notes, float note) {
        for (const auto& n : notes)
            if (std::abs(n.note - note) < 0.1f) return true;
        return false;
    };
    const auto chord = notesOf(tones({{220.0, 0.2f}, {277.18, 0.2f}, {329.63, 0.2f}}));
    check(chord.size() == 3 && has(chord, 57.0f) && has(chord, 61.0f) && has(chord, 64.0f), "an A major chord is A, C#, E");
    const auto rich = notesOf(tones({{220.0, 0.3f}, {440.0, 0.2f}, {660.0, 0.15f}, {880.0, 0.1f}}));
    check(rich.size() == 1 && has(rich, 57.0f), "one note with overtones is one note");
    check(notesOf(tones({{226.445, 0.3f}})).size() == 1 && has(notesOf(tones({{226.445, 0.3f}})), 57.5f),
          "a note 50 cents sharp is drawn between the keys");
    check(notesOf(tones({})).empty(), "silence has no notes");
    std::vector<float> noise(Spectrum::kFft);
    uint32_t seed = 1;
    size_t most = 0;
    for (int run = 0; run < 20; ++run) {
        for (float& v : noise) {
            seed = seed * 1664525u + 1013904223u;
            v = 0.3f * (static_cast<float>(seed >> 8) / 8388608.0f - 1.0f);
        }
        most = std::max(most, notesOf(noise).size());
    }
    check(most == 0, "noise has no notes (" + std::to_string(most) + ")");
}

template <class Plugin> std::shared_ptr<Plugin> ready() {
    auto plugin = std::make_shared<Plugin>();
    plugin->initialize(kRate, kBlock);
    plugin->activate();
    return plugin;
}

/// Runs a plugin on a 200 Hz tone, or on a hit every quarter second, calling @p each after every block.
template <class Each>
void play(const std::shared_ptr<Aestra::Audio::IPluginInstance>& plugin, double seconds, float level, bool hits, Each each) {
    EffectChain chain;
    chain.prepare(kRate, kBlock);
    chain.insertPlugin(0, plugin);
    std::vector<float> l(kBlock), r(kBlock);
    uint64_t frame = 0;
    for (int b = 0; b < static_cast<int>(seconds * 100.0); ++b) {
        for (uint32_t i = 0; i < kBlock; ++i, ++frame) {
            const double since = static_cast<double>(frame % 12000) / kRate;
            const float shape = hits ? static_cast<float>(std::exp(-since * 40.0)) : 1.0f;
            l[i] = r[i] = level * shape * static_cast<float>(std::sin(6.283185307 * 200.0 * static_cast<double>(frame) / kRate));
        }
        float* io[2] = {l.data(), r.data()};
        chain.process(io, 2, kBlock);
        each();
    }
}

void testAddedSoundIsOnlyWhatWasNotThere() {
    namespace P = Aestra::Audio::Plugins;
    const auto added = [](float drive) {
        auto sat = ready<P::AestraSat>();
        sat->setParameter(P::AestraSat::kDrive, drive);
        EditorKit::PictureSides sides(sat);
        sides.setLevelMatched(true);
        play(sat, 1.0, 0.5f, false, [&] { sides.update(0.01); });
        return sides.addedShare();
    };
    const float clean = added(0.0f), driven = added(1.0f);
    check(clean < 0.05f, "undriven, almost nothing is new (" + std::to_string(clean) + ")");
    check(driven > clean + 0.05f, "driven hard, the new harmonics are counted (" + std::to_string(driven) + ")");
}

void testHistoryHoldsPeaksAndEmpties() {
    auto limit = ready<Aestra::Audio::Plugins::AestraLimit>();
    EditorKit::PictureHistory history(limit, 200, 0.01);
    play(limit, 1.0, 0.5f, false, [&] { history.update(0.01); });
    check(std::abs(history.at(20).inPeak() - 0.5f) < 0.02f, "a column holds the true peak that went in");
    check(history.count() >= 95 && history.count() <= 101, "one second is a hundred 10 ms columns");
    check(history.gaps() == 0, "nothing was missed");
    check(history.running(), "a plugin that is playing is running");
    for (int i = 0; i < 300; ++i) history.update(0.01);
    check(!history.running(), "and is not once it has stopped, so no reading of it is kept");
    check(history.at(0).inPeak() == 0.0f, "a stopped plugin's history runs on into silence");
}

void testAStalledWindowSaysWhatItMissed() {
    for (double stall : {0.3, 1.5}) {
        auto limit = ready<Aestra::Audio::Plugins::AestraLimit>();
        EditorKit::PictureHistory history(limit, 200, 0.01);
        history.update(0.01);
        play(limit, stall, 0.5f, false, [] {});
        history.update(stall);
        if (stall < 0.5)
            check(history.gaps() == 0 && history.count() >= 25, "a third of a second's stall loses nothing");
        else
            check(history.gaps() == 1, "a longer stall is known to have lost sound");
    }
}

void testHitsAreCountedOnce() {
    EditorKit::HitFinder finder;
    int hits = 0;
    for (int c = 0; c < 200; ++c) hits += finder.isHit(0.8f * std::exp(-static_cast<float>(c % 50) * 0.15f), 0.01, 0.06);
    check(hits == 4, "four hits are four hits (" + std::to_string(hits) + ")");
    EditorKit::HitFinder steady;
    int extra = 0;
    for (int c = 0; c < 200; ++c) extra += steady.isHit(0.5f, 0.01, 0.06) && c > 0;
    check(extra == 0, "a held sound is not a row of hits");
}

void testATailEndsWhereTheNextSoundBegins() {
    std::vector<float> levels(300);
    for (size_t i = 0; i < levels.size(); ++i) levels[i] = 0.5f * std::exp(-static_cast<float>(i) * 0.02f);
    check(EditorKit::tailEnd(levels.data(), 80, 300) == 300, "a lone tail runs to the end");
    for (size_t i = 250; i < levels.size(); ++i) levels[i] += 0.03f; // a quiet hat over the end of a kick
    check(EditorKit::tailEnd(levels.data(), 80, 300) == 250, "a quiet hat over a kick's tail ends the tail");
}

template <class Editor, class Plugin> void opensAndDraws(const std::string& name, size_t controls) {
    auto plugin = ready<Plugin>();
    Aestra::Testing::NullRenderer renderer;
    Editor editor(plugin);
    const auto b = editor.getBounds();
    int blocks = 0;
    play(plugin, 1.0, 0.5f, true, [&] {
        editor.onUpdate(0.01);
        if (++blocks % 10 == 0) editor.onRender(renderer);
    });
    // The 1366x768 laptop screen, less the transport bar.
    check(b.width <= 1366.0f && b.height <= 700.0f,
          name + " opens, draws, and fits the screen (" + std::to_string(static_cast<int>(b.width)) + " x " +
              std::to_string(static_cast<int>(b.height)) + ")");

    // Resting on a control says what it does (owner, 27 Dec 2026): @p controls of its own, and the close button.
    std::set<std::string> hints;
    for (float y = b.y + 2.0f; y < b.bottom(); y += 5.0f)
        for (float x = b.x + 2.0f; x < b.right(); x += 5.0f) {
            NUIMouseEvent move;
            move.type = NUIMouseEventType::Move;
            move.position = {x, y};
            editor.onMouseEvent(move);
            const auto& tip = NUIComponent::getGlobalTooltipState();
            if (tip.active) hints.insert(tip.text);
        }
    check(hints.size() == controls + 1 && hints.count("Close"),
          name + " names its " + std::to_string(controls) + " controls (" + std::to_string(hints.size()) + " hints)");
    NUIComponent::hideRemoteTooltip();
}

void testEveryEditorDraws() {
    namespace P = Aestra::Audio::Plugins;
    opensAndDraws<AestraDeEsserEditor, P::AestraDeEsser>("De-Esser", 4);
    opensAndDraws<AestraDelayEditor, P::AestraDelay>("Delay", 11);
    opensAndDraws<AestraDriftEditor, P::AestraDrift>("Drift", 10);
    opensAndDraws<AestraFilterEditor, P::AestraFilter>("Filter", 8);
    opensAndDraws<AestraLFOEditor, P::AestraLFO>("LFO", 8);
    opensAndDraws<AestraLimitEditor, P::AestraLimit>("Limit", 3);
    opensAndDraws<AestraOTTEditor, P::AestraOTT>("OTT", 9);
    opensAndDraws<AestraSatEditor, P::AestraSat>("Sat", 5);
    opensAndDraws<AestraTransientEditor, P::AestraTransient>("Transient", 4);
}

} // namespace

int main() {
    testNotesAreFoundWhereTheySound();
    testAddedSoundIsOnlyWhatWasNotThere();
    testHistoryHoldsPeaksAndEmpties();
    testAStalledWindowSaysWhatItMissed();
    testHitsAreCountedOnce();
    testATailEndsWhereTheNextSoundBegins();
    testEveryEditorDraws();
    testSpectrumReadsTrueLevels();
    testTheRoomHoldsWhatArrived();
    testDampingAndCutsLowerTheirOwnFrequencies();
    testFreezeHoldsTheRoom();
    testAStoppedPluginGoesQuiet();
    testDecayMatchesTheReverb();
    testItDrawsInEveryState();
    if (g_failures) std::cout << g_failures << " check(s) failed\n";
    return g_failures ? 1 : 0;
}

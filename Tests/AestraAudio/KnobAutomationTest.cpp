// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// KnobAutomationTest — SPEC-033 KA-1: a knob of an effect is found by the effect itself, shown under the track that plays
// through it, moved by its own curve in the engine, and free again once that curve is gone.
#include "AestraEQ.h"
#include "Core/AudioEngine.h"
#include "Core/AudioGraphBuilder.h"
#include "Models/KnobAutomation.h"
#include "Models/TrackManager.h"
#include "Plugin/PluginManager.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace Aestra::Audio;
using EQ = Plugins::AestraEQ;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "  PASS " : "  FAIL ") << what << "\n";
    if (!ok) ++g_failures;
}
bool near(double a, double b) { return std::fabs(a - b) < 0.02; }

/// As the app makes one: the plugin manager gives it its name.
PluginInstancePtr newEq() {
    auto& manager = PluginManager::getInstance();
    static const bool ready = manager.initialize();
    auto eq = ready ? manager.createInstanceById("com.Aestrastudios.eq") : nullptr;
    if (!eq) {
        std::cerr << "no EQ from the plugin manager\n";
        std::exit(1);
    }
    return eq;
}

struct Song {
    std::shared_ptr<TrackManager> tm = std::make_shared<TrackManager>();
    PluginInstancePtr first = newEq(), second = newEq(), master = newEq();
    MixerChannel* channel = tm->addChannel("Vocal");
    PlaylistLaneID other, lane;

    Song() {
        auto& playlist = tm->getPlaylistModel();
        playlist.setBPM(120.0);
        other = playlist.createLane("Drums");
        lane = playlist.createLane("Vocal");
        tm->createTrack(other, "Drums");
        tm->createTrack(lane, "Vocal", channel->getChannelId());
        for (auto& eq : {first, second, master}) eq->initialize(48000.0, 256);
        channel->getEffectChain().insertPlugin(0, first);
        channel->getEffectChain().insertPlugin(1, second);
        if (auto* m = tm->getMasterChannel()) m->getEffectChain().insertPlugin(0, master);
    }
    /// What drawing on the lane does: a curve for the knob.
    AutomationCurve& draw(const AutomationRef& ref) {
        AutomationCurve curve = makeAutomationCurve(ref);
        auto& curves = tm->getPlaylistModel().getLane(lane)->automationCurves;
        curves.push_back(curve);
        return curves.back();
    }
    void play() {
        AudioEngine engine;
        engine.setTrackManager(tm);
        engine.setSampleRate(48000);
        engine.setBufferConfig(256, 2);
        tm->buildAndShareSlotMap();
        if (auto slots = tm->getChannelSlotMapShared()) engine.setChannelSlotMap(slots);
        engine.setGraph(AudioGraphBuilder::buildFromTrackManager(*tm));
        engine.setTransportPlaying(true);
        std::vector<float> block(512, 0.0f);
        for (int i = 0; i < 40; ++i) engine.processBlock(block.data(), nullptr, 256, i * 256 / 48000.0);
        engine.setTransportPlaying(false);
    }
};
} // namespace

int main() {
    std::cout << "finding a knob\n";
    {
        Song s;
        const auto place = findKnob(*s.tm, s.second.get(), EQ::kParamBell1Gain);
        check(place && place->lane == s.lane && !place->curveLane.isValid(), "it belongs under the track that plays through its effect");
        check(place && place->ref.device == s.channel->getEffectChain().getSlotInstanceId(1), "it is the second EQ's, not the first's");
        std::cout << "    \"" << (place ? place->ref.name : "") << "\"\n";
        check(place && place->ref.name.rfind("EQ: ", 0) == 0 && place->ref.name.size() > 5, "its name says the effect, then the knob");
        const auto onMaster = findKnob(*s.tm, s.master.get(), EQ::kParamOutputGain);
        check(onMaster && !(onMaster->lane == s.lane), "a knob on the master is not put under a track it has nothing to do with");
        EQ loose;
        check(!findKnob(*s.tm, &loose, EQ::kParamOutputGain) && !findKnob(*s.tm, s.first.get(), 99999), "an effect that is not in the song, or no such knob: nothing");
    }

    std::cout << "its values, as the knob writes them\n";
    {
        Song s;
        const auto gain = knobText(*s.tm, findKnob(*s.tm, s.first.get(), EQ::kParamBell1Gain)->ref);
        const auto freq = knobText(*s.tm, findKnob(*s.tm, s.first.get(), EQ::kParamBell1Freq)->ref);
        const auto type = knobText(*s.tm, findKnob(*s.tm, s.first.get(), EQ::kParamBell1Type)->ref);
        check(gain && knobValueLabel(*gain, 1.0) == "+18.0 dB" && knobValueLabel(*gain, 0.5) == "0.0 dB" &&
                  knobValueLabel(*gain, 0.25) == "-9.0 dB", "gain in dB");
        check(freq && knobValueLabel(*freq, 0.0) == "80 Hz" && knobValueLabel(*freq, 1.0) == "8.00 kHz", "frequency in Hz and kHz");
        check(type && knobValueLabel(*type, 0.0) == "Bell" && knobDeltaLabel(*type, 1.0, 0.0).empty(), "a choice by its name");
        check(gain && knobDeltaLabel(*gain, 0.75, 0.5) == "+9.0 dB" && knobDeltaLabel(*gain, 0.5, 0.5) == "0.0 dB", "and how far apart two are");
        check(!knobText(*s.tm, AutomationTarget::Volume), "volume keeps its own label");
        for (const uint32_t id : {EQ::kParamBell1Gain, EQ::kParamBell1Freq}) { // the label must say what the EQ's own does
            s.first->setParameter(id, 0.7f);
            std::cout << "    " << knobValueLabel(id == EQ::kParamBell1Gain ? *gain : *freq, 0.7) << " / "
                      << s.first->getParameterDisplay(id) << "\n";
        }
    }

    std::cout << "two knobs, two effects\n";
    {
        Song s;
        s.first->setParameter(EQ::kParamOutputGain, 0.5f);
        s.second->setParameter(EQ::kParamOutputGain, 0.5f);
        s.second->setParameter(EQ::kParamBell1Gain, 0.5f);
        s.draw(findKnob(*s.tm, s.second.get(), EQ::kParamOutputGain)->ref).addPoint(0.0, 0.2f, 24000.0);
        s.draw(findKnob(*s.tm, s.second.get(), EQ::kParamBell1Gain)->ref).addPoint(0.0, 0.9f, 24000.0);
        const auto place = findKnob(*s.tm, s.second.get(), EQ::kParamOutputGain);
        check(place && place->curveLane == s.lane, "an automated knob says so");
        check(!findKnob(*s.tm, s.first.get(), EQ::kParamOutputGain)->curveLane.isValid(), "the same knob on the other EQ is not");
        s.play();
        check(near(s.second->getParameter(EQ::kParamOutputGain), 0.2) && near(s.second->getParameter(EQ::kParamBell1Gain), 0.9) &&
                  near(s.first->getParameter(EQ::kParamOutputGain), 0.5),
              "each knob follows its own curve, and the other EQ stays put");

        std::cout << "clearing it\n";
        check(clearKnobAutomation(*s.tm, s.lane, place->ref), "clears");
        check(s.tm->getPlaylistModel().getLane(s.lane)->automationCurves.size() == 1 &&
                  !findKnob(*s.tm, s.second.get(), EQ::kParamOutputGain)->curveLane.isValid() &&
                  findKnob(*s.tm, s.second.get(), EQ::kParamBell1Gain)->curveLane.isValid(),
              "only that knob's curve is gone");
        s.tm->getCommandHistory().undo();
        check(findKnob(*s.tm, s.second.get(), EQ::kParamOutputGain)->curveLane == s.lane, "one undo brings it back");
        check(!clearKnobAutomation(*s.tm, s.other, place->ref), "nothing to clear on another track");
    }

    // A clip plays where its pattern (or its sounds) say, not where its track does: a song can have a mixer channel no
    // track is tied to, and its knobs still need somewhere to be drawn.
    std::cout << "a channel only a clip plays through\n";
    for (const bool arsenal : {false, true}) {
        Song s;
        MixerChannel* bus = s.tm->addChannel("Clip channel");
        auto eq = newEq();
        eq->initialize(48000.0, 256);
        bus->getEffectChain().insertPlugin(0, eq);
        const std::string kind = arsenal ? "Arsenal pattern: " : "audio clip: ";
        const auto before = findKnob(*s.tm, eq.get(), EQ::kParamOutputGain);
        check(before && !before->lane.isValid(), kind + "no track before the clip is there");

        auto& patterns = s.tm->getPatternManager();
        PatternID pattern;
        if (arsenal) {
            const UnitID unit = s.tm->getUnitManager().createUnit("Keys");
            s.tm->getUnitManager().setUnitMixerChannel(unit, bus->getChannelId());
            MidiPayload notes;
            notes.notes.emplace_back();
            notes.notes.back().unitId = unit;
            notes.notes.back().durationBeats = 1.0;
            pattern = patterns.createMidiPattern("Keys", 4.0, notes);
        } else {
            pattern = patterns.createAudioPattern("Take", 4.0, AudioSlicePayload{});
            patterns.getPattern(pattern)->setMixerChannelId(bus->getChannelId());
        }
        s.tm->getPlaylistModel().addClipFromPattern(s.other, pattern, 0.0, 4.0);
        const auto place = findKnob(*s.tm, eq.get(), EQ::kParamOutputGain);
        check(place && place->lane == s.other, kind + "drawn under the track its clip is on");

        eq->setParameter(EQ::kParamOutputGain, 0.5f);
        AutomationCurve curve = makeAutomationCurve(place->ref);
        curve.addPoint(0.0, 0.2f, 24000.0);
        s.tm->getPlaylistModel().getLane(s.other)->automationCurves.push_back(curve);
        s.play();
        check(near(eq->getParameter(EQ::kParamOutputGain), 0.2), kind + "and the curve moves it");
    }

    std::cout << "a curve with every point deleted\n";
    {
        Song s;
        s.first->setParameter(EQ::kParamOutputGain, 0.5f);
        s.draw(findKnob(*s.tm, s.first.get(), EQ::kParamOutputGain)->ref);
        s.first->setParameter(EQ::kParamOutputGain, 0.8f); // moved by hand
        s.play();
        check(near(s.first->getParameter(EQ::kParamOutputGain), 0.8), "does not hold the knob");
    }

    std::cout << (g_failures ? "[FAIL] KnobAutomationTest\n" : "[PASS] KnobAutomationTest\n");
    return g_failures ? 1 : 0;
}

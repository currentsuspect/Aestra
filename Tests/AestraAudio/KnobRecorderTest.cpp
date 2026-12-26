// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// KnobRecorderTest — SPEC-033 KA-2: a knob held while the song plays writes its curve when Automation is on, the engine
// leaves it to the hand meanwhile, and the whole hold is one undo step.
#include "AestraEQ.h"
#include "Core/AudioEngine.h"
#include "Core/AudioGraphBuilder.h"
#include "Models/KnobRecorder.h"
#include "Models/TrackManager.h"
#include "Plugin/PluginManager.h"

#include <cmath>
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
bool near(double a, double b) { return std::fabs(a - b) < 0.011; }
constexpr uint32_t kKnob = EQ::kParamOutputGain;
constexpr double kFrame = 1.0 / 60.0, kBeats = 2.0 / 60.0; // 120 BPM, 60 frames a second

struct Song {
    std::shared_ptr<TrackManager> tm = std::make_shared<TrackManager>();
    PluginInstancePtr eq = PluginManager::getInstance().createInstanceById("com.Aestrastudios.eq");
    PluginInstancePtr master = PluginManager::getInstance().createInstanceById("com.Aestrastudios.eq");
    PlaylistLaneID lane;
    KnobRecorder recorder;
    Song() {
        auto* channel = tm->addChannel("Vocal");
        tm->getPlaylistModel().setBPM(120.0);
        lane = tm->getPlaylistModel().createLane("Vocal");
        tm->createTrack(lane, "Vocal", channel->getChannelId());
        for (auto& p : {eq, master}) p->initialize(48000.0, 256);
        channel->getEffectChain().insertPlugin(0, eq);
        if (auto* m = tm->getMasterChannel()) m->getEffectChain().insertPlugin(0, master);
    }
    std::vector<AutomationCurve>& curves() { return tm->getPlaylistModel().getLane(lane)->automationCurves; }
    double at(double beat) { return curves().empty() ? -1.0 : curves().front().getValueAtBeat(beat); }
    /// Holds the knob from one beat to another, from one value to another, and lets go.
    void turn(double from, double to, float a, float b, bool playing = true, float before = 0.5f) {
        for (double beat = from; beat <= to + 1e-9; beat += kBeats) {
            eq->setParameter(kKnob, a + (b - a) * static_cast<float>((beat - from) / (to - from)));
            recorder.update(*tm, eq, {{kKnob, before}}, playing ? std::optional(beat) : std::nullopt, kFrame);
        }
        letGo();
    }
    void letGo() { recorder.update(*tm, eq, {}, std::nullopt, kFrame); }
    /// The engine plays the song's first bar's start for a moment, or renders it.
    void run(bool offline) {
        AudioEngine engine;
        engine.setTrackManager(tm);
        engine.setSampleRate(48000);
        engine.setBufferConfig(256, 2);
        engine.setOfflineRenderActive(offline);
        tm->buildAndShareSlotMap();
        if (auto slots = tm->getChannelSlotMapShared()) engine.setChannelSlotMap(slots);
        engine.setGraph(AudioGraphBuilder::buildFromTrackManager(*tm));
        engine.setTransportPlaying(true);
        std::vector<float> block(512, 0.0f);
        for (int i = 0; i < 40; ++i) engine.processBlock(block.data(), nullptr, 256, i * 256 / 48000.0);
    }
};
} // namespace

int main() {
    if (!PluginManager::getInstance().initialize()) return 1;
    {
        std::cout << "recording a knob with no curve\n";
        Song s;
        s.turn(4.0, 8.0, 0.5f, 0.9f);
        check(s.curves().empty(), "with Automation off nothing is written");
        s.recorder.setArmed(true);
        s.turn(4.0, 8.0, 0.5f, 0.9f, false);
        check(s.curves().empty(), "nor while the song is stopped");
        s.turn(4.0, 8.0, 0.5f, 0.5f);
        check(s.curves().empty(), "nor when the knob was only touched");
        s.turn(4.0, 8.0, 0.5f, 0.9f);
        check(s.curves().size() == 1 && near(s.at(6.0), 0.7) && near(s.at(7.9), 0.89), "a turn is written where it was made");
        check(near(s.at(0.0), 0.5) && near(s.at(20.0), 0.5), "before and after it the knob is where it stood");
        const auto written = s.recorder.takeWritten();
        check(written.size() == 1 && written[0].lane == s.lane && written[0].ref.param == kKnob, "and it says which lane to show");

        s.turn(5.0, 6.0, 0.1f, 0.1f, true, 0.7f);
        check(s.curves().size() == 1 && near(s.at(5.5), 0.1) && near(s.at(4.5), 0.55) && near(s.at(7.0), 0.8),
              "holding still over a curve overrides just that stretch");
        s.tm->getCommandHistory().undo();
        check(near(s.at(5.5), 0.65), "one undo takes the second hold back");
        s.tm->getCommandHistory().undo();
        check(s.curves().empty(), "and one more the first");
        s.tm->getCommandHistory().redo();
        check(near(s.at(6.0), 0.7), "redo brings it back");
    }
    {
        std::cout << "stopping and jumping with the knob in the hand\n";
        Song s;
        s.recorder.setArmed(true);
        for (int i = 0; i <= 60; ++i) {
            s.eq->setParameter(kKnob, 0.8f);
            s.recorder.update(*s.tm, s.eq, {{kKnob, 0.5f}}, i * kBeats + (i > 30 ? 16.0 : 0.0), kFrame);
        }
        s.recorder.update(*s.tm, s.eq, {{kKnob, 0.5f}}, std::nullopt, kFrame);
        check(near(s.at(0.5), 0.8) && near(s.at(17.5), 0.8) && near(s.at(9.0), 0.5), "stop writes it, and nothing where the playhead jumped over");
        s.letGo();
        check(s.curves().size() == 1, "letting go afterwards adds nothing");
    }
    {
        std::cout << "a dot on the graph is two knobs\n";
        Song s;
        s.recorder.setArmed(true);
        const uint32_t other = EQ::kParamPolarityInvert == 0 ? 1 : 0;
        for (double beat = 0.0; beat <= 2.0; beat += kBeats) {
            s.eq->setParameter(kKnob, static_cast<float>(0.5 + beat * 0.1));
            s.eq->setParameter(other, static_cast<float>(0.2 + beat * 0.2));
            s.recorder.update(*s.tm, s.eq, {{kKnob, 0.5f}, {other, 0.2f}}, beat, kFrame);
        }
        s.letGo();
        check(s.curves().size() == 2, "both are written");
        s.tm->getCommandHistory().undo();
        check(s.curves().empty(), "as one undo step");
    }
    {
        std::cout << "the hand and the curve\n";
        Song s;
        const auto hold = [&] { s.recorder.update(*s.tm, s.eq, {{kKnob, 0.9f}}, 0.0, kFrame); };
        s.recorder.setArmed(true);
        s.turn(0.0, 4.0, 0.6f, 0.7f); // the knob moved, so this writes a curve
        s.turn(0.0, 4.0, 0.7f, 0.7f); // and this holds it still over all of it
        s.recorder.setArmed(false);
        s.eq->setParameter(kKnob, 0.2f);
        hold();
        s.run(false);
        check(near(s.eq->getParameter(kKnob), 0.2), "playback leaves a held knob alone");
        s.run(true);
        check(near(s.eq->getParameter(kKnob), 0.7), "a render does not");
        s.eq->setParameter(kKnob, 0.2f);
        s.letGo();
        s.run(false);
        check(near(s.eq->getParameter(kKnob), 0.7), "let go, the curve has it again");
    }
    {
        std::cout << "an effect on the master\n";
        Song s;
        s.recorder.setArmed(true);
        const bool recording = s.recorder.update(*s.tm, s.master, {{kKnob, 0.5f}}, 1.0, kFrame);
        check(!recording && s.recorder.takeNowhere() && !s.recorder.takeNowhere(), "says once that there is no track to write to");
        s.recorder.update(*s.tm, s.master, {}, 1.0, kFrame);
        check(s.curves().empty(), "and writes nothing");
    }
    std::cout << (g_failures == 0 ? "KnobRecorderTest passed\n" : "KnobRecorderTest FAILED\n");
    return g_failures == 0 ? 0 : 1;
}

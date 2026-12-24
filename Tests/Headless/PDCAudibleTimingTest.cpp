// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// PDCAudibleTimingTest — delay compensation measured in the audio, not in the solver's numbers. A click goes in and the
// test asks when each copy of it comes out: at the master when a track is both heard directly and sent to an effect that
// adds delay, and at a compressor's key input, which must hear the key exactly when it hears the audio it controls.

#include "Core/AudioEngine.h"
#include "Core/AudioGraph.h"
#include "Core/AudioGraphBuilder.h"
#include "Core/LatencyTopology.h"
#include "Core/MixerChannel.h"
#include "Models/TrackManager.h"
#include "Plugin/EffectChain.h"

#include "PDCTestHelpers.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace Aestra::Audio;

namespace {
constexpr uint32_t kRate = 48000, kBlock = 256;
constexpr int64_t kClickAt = 1000;
int g_failures = 0;

void check(bool ok, const std::string& what) {
    std::cout << (ok ? "  PASS " : "  FAIL ") << what << "\n";
    if (!ok) ++g_failures;
}

// Really delays by what it reports.
class Delay final : public PDCTest::MockLatencyPlugin {
public:
    explicit Delay(uint32_t samples) : MockLatencyPlugin(samples, "Delay"), m_ring{std::vector<float>(samples), std::vector<float>(samples)}, m_n(samples) {}
    void process(const float* const* in, float** out, uint32_t, uint32_t outs, uint32_t frames, const MidiBuffer*, MidiBuffer*) override {
        for (uint32_t i = 0; i < frames; ++i, m_pos = (m_pos + 1) % m_n)
            for (uint32_t c = 0; c < std::min(outs, 2u); ++c) {
                const float now = in[c][i];
                out[c][i] = m_ring[c][m_pos];
                m_ring[c][m_pos] = now;
            }
    }
private:
    std::vector<float> m_ring[2];
    uint32_t m_n, m_pos = 0;
};

// Stands where a compressor would: notes when the click reaches its input and its key input.
class KeyProbe final : public PDCTest::MockLatencyPlugin {
public:
    KeyProbe() : MockLatencyPlugin(0, "KeyProbe") { m_probeInfo = MockLatencyPlugin::getInfo(); m_probeInfo.numAudioInputs = 4; }
    const PluginInfo& getInfo() const override { return m_probeInfo; }
    void process(const float* const* in, float** out, uint32_t ins, uint32_t outs, uint32_t frames, const MidiBuffer* a, MidiBuffer* b) override {
        for (uint32_t i = 0; i < frames; ++i) {
            if (mainAt < 0 && std::fabs(in[0][i]) > 0.1f) mainAt = m_at + i;
            if (ins > 2 && keyAt < 0 && std::fabs(in[2][i]) > 0.1f) keyAt = m_at + i;
        }
        m_at += frames;
        MockLatencyPlugin::process(in, out, std::min(ins, 2u), outs, frames, a, b);
    }
    int64_t mainAt = -1, keyAt = -1;
private:
    PluginInfo m_probeInfo;
    int64_t m_at = 0;
};

struct Song {
    std::shared_ptr<TrackManager> tm = std::make_shared<TrackManager>();
    AudioEngine engine;
    std::vector<uint32_t> clicking; // the tracks with the click on them
    Song() {
        engine.setTrackManager(tm);
        engine.setSampleRate(kRate);
        engine.setBufferConfig(kBlock, 2);
    }
    MixerChannel* track(const std::string& name, std::vector<std::shared_ptr<IPluginInstance>> effects, bool clicks = true) {
        auto* ch = tm->addChannel(name);
        if (clicks) clicking.push_back(ch->getChannelId());
        for (size_t i = 0; i < effects.size(); ++i) ch->getEffectChain().insertPlugin(i, effects[i]);
        return ch;
    }
    static void send(MixerChannel* from, MixerChannel* to, bool sidechain) {
        AudioRoute r;
        r.targetChannelId = to->getChannelId();
        r.gain = 1.0f;
        r.sidechainOnly = sidechain;
        from->addSend(r);
    }
    // The click is a clip, so it comes in where recorded sound does: ahead of the track's effects.
    static ClipRenderState click() {
        auto audio = std::make_shared<AudioBufferData>();
        audio->sampleRate = kRate;
        audio->numChannels = 2;
        audio->numFrames = 4096;
        audio->interleavedData.assign(audio->numFrames * 2, 0.0f);
        audio->interleavedData[kClickAt * 2] = audio->interleavedData[kClickAt * 2 + 1] = 1.0f;
        ClipRenderState clip;
        clip.bufferOwner = audio;
        clip.audioData = audio->interleavedData.data();
        clip.totalFrames = clip.endSample = audio->numFrames;
        clip.sourceSampleRate = kRate;
        return clip;
    }
    // Every frame at the output with a click in it.
    std::vector<int64_t> arrivals() {
        engine.setChannelSlotMap(tm->getChannelSlotMapShared());
        auto graph = AudioGraphBuilder::buildFromTrackManager(*tm);
        for (auto& t : graph.tracks)
            if (std::find(clicking.begin(), clicking.end(), t.trackId) != clicking.end()) t.clips.push_back(click());
        engine.setGraph(graph);
        engine.calculateLatencyCompensation();
        engine.setTransportPlaying(true);
        std::vector<int64_t> at;
        std::vector<float> out(kBlock * 2);
        for (int64_t b = 0; b < 32; ++b) {
            std::fill(out.begin(), out.end(), 0.0f);
            engine.processBlock(out.data(), nullptr, kBlock, 0.0);
            for (uint32_t i = 0; i < kBlock; ++i)
                if (std::fabs(out[i * 2]) > 0.05f) at.push_back(b * kBlock + i);
        }
        return at;
    }
};

std::string list(const std::vector<int64_t>& at) {
    std::string s = " (";
    for (auto a : at) s += std::to_string(a) + " ";
    return s + ")";
}
std::string times(const KeyProbe& p) { return " (audio " + std::to_string(p.mainAt) + ", key " + std::to_string(p.keyAt) + ")"; }
using Effects = std::vector<std::shared_ptr<IPluginInstance>>;
} // namespace

int main() {
    const auto delay = [](uint32_t n) { return std::make_shared<Delay>(n); };

    std::cout << "[1] a track heard directly and through a return that adds delay\n";
    {
        Song s;
        auto* source = s.track("Snare", {});
        auto* bus = s.track("Return", {delay(512)}, false);
        Song::send(source, bus, false);
        const auto at = s.arrivals();
        check(at.size() == 1 && at[0] == kClickAt + 512, "both arrive together" + list(at));
    }

    // The key, the controlled track's effects before and after the compressor, and one more dry track.
    const auto keyed = [&](const std::string& what, Effects keyEffects, Effects before, Effects after, int64_t mixAt) {
        Song s;
        auto probe = std::make_shared<KeyProbe>();
        Effects chain = before;
        chain.push_back(probe);
        chain.insert(chain.end(), after.begin(), after.end());
        auto* kick = s.track("Kick", keyEffects);
        auto* bass = s.track("Bass", chain);
        s.track("Dry", {});
        Song::send(kick, bass, true);
        const auto at = s.arrivals();
        check(probe->mainAt >= 0 && probe->mainAt == probe->keyAt, what + ": the key lands on the audio" + times(*probe));
        check(at.size() == 1 && at[0] == mixAt, "  and the whole mix stays together" + list(at));
    };
    std::cout << "[2] sidechain\n";
    keyed("no delay anywhere", {}, {}, {}, kClickAt);
    keyed("a delay on the key's track", {delay(300)}, {}, {}, kClickAt + 300);
    keyed("a delay after the compressor", {}, {}, {delay(400)}, kClickAt + 400);
    keyed("a delay before the compressor", {}, {delay(400)}, {}, kClickAt + 400);
    keyed("delays everywhere", {delay(300)}, {delay(150)}, {delay(200)}, kClickAt + 300 + 200);

    std::cout << "[3] the awkward ones\n";
    {
        // The engine refuses a graph like this, but the solver runs first and must not let it upset the mix.
        LatencyGraph g;
        g.nodes = {{1, 300}, {2, 100}, {3, 0}};
        g.edges = {{0, 2}, {1, 2}, {0, 1, true, true, 0}, {1, 0, true, true, 0}};
        const auto solved = solveLatency(g);
        check(solved.projectAlignmentLatency == 300 && solved.nodes[0].outputCompensationSamples == 0 &&
                  solved.nodes[1].outputCompensationSamples == 200 && solved.warnings.empty(),
              "two tracks keying each other: the audio is timed as if they did not");
    }
    {
        Song s;
        auto probe = std::make_shared<KeyProbe>();
        auto* ghost = s.track("Ghost kick", {delay(300)});
        auto* bass = s.track("Bass", {probe});
        AudioRoute key;
        key.targetChannelId = bass->getChannelId();
        key.sidechainOnly = true;
        key.postFader = false; // the usual way to duck from a kick nobody hears
        ghost->addSend(key);
        ghost->setMute(true);
        const auto at = s.arrivals();
        check(probe->keyAt >= 0 && probe->keyAt == probe->mainAt, "a muted kick keys the bass on time" + times(*probe));
        check(at.size() == 1, "  and only the bass is heard" + list(at));
    }

    std::cout << (g_failures ? "[FAIL] PDCAudibleTimingTest\n" : "[PASS] PDCAudibleTimingTest\n");
    return g_failures ? 1 : 0;
}

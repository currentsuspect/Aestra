// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// AutomationExportTest — an exported song moves when its automation says. The export read automation once per 4096 frames,
// 85 ms, where playback reads it every buffer; and the EQ took 80 ms to reach a value it was meant to reach in 5.
#include "GoldenAudio/GoldenAudioHarness.h"

#include "AestraEQ.h"
#include "IO/AudioExporter.h"

#include <algorithm>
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

enum class Move { Nothing, EqGain, Volume };
struct Exported {
    bool ok = false;
    double furthest = 0.0; ///< the most the exported level strays from the curve, in dB, past the first quarter second
    double rise = 0.0;     ///< how much louder the end is than the start, in dB
};

/// Exports a steady 580 Hz tone through an EQ, with a second, idle EQ beside it, while one thing is automated, and measures
/// the file against the curve, every 50 ms.
Exported exportWith(Move move, bool swapEffects = false) {
    GoldenAudio::SessionConfig cfg;
    auto tm = std::make_shared<TrackManager>();
    AudioEngine engine;
    tm->setOutputSampleRate(cfg.sampleRate);
    tm->getPlaylistModel().setBPM(120.0);
    std::vector<float> tone(static_cast<size_t>(cfg.sampleRate) * 4 * 2);
    for (size_t i = 0; i < tone.size() / 2; ++i)
        tone[i * 2] = tone[i * 2 + 1] = 0.05f * static_cast<float>(std::sin(6.283185307 * 580.0 * i / cfg.sampleRate));
    GoldenAudio::addAudioTrackAtBeat(*tm, "Tone", tone, cfg.sampleRate * 4, cfg, 0.0);
    auto* channel = tm->getChannel(tm->getChannelCount() - 1);
    auto eq = std::make_shared<EQ>(), idle = std::make_shared<EQ>();
    for (auto& e : {eq, idle}) e->initialize(cfg.sampleRate, 256);
    eq->setParameter(EQ::kParamBell1Enable, 1.0f);
    eq->setParameter(EQ::kParamBell1Freq, 0.43f); // about 580 Hz
    channel->getEffectChain().insertPlugin(0, eq);
    channel->getEffectChain().insertPlugin(1, idle);

    PlaylistLaneID laneId;
    for (const auto& id : tm->getPlaylistModel().getLaneIDs())
        if (tm->getPlaylistModel().getLane(id) && !tm->getPlaylistModel().getLane(id)->clips.empty()) laneId = id;
    auto* lane = tm->getPlaylistModel().getLane(laneId);
    if (!lane) return {};
    AutomationCurve curve(move == Move::Volume ? "Volume" : "Gain", move == Move::Volume ? AutomationTarget::Volume : AutomationTarget::Custom);
    curve.mixerChannelId = channel->getChannelId();
    curve.deviceInstanceId = channel->getEffectChain().getSlotInstanceId(0);
    curve.paramId = EQ::kParamBell1Gain;
    curve.addPoint(0.0, 0.25f, 24000.0);
    curve.addPoint(8.0, 0.75f, 24000.0);
    if (move != Move::Nothing) lane->automationCurves.push_back(curve);
    if (swapEffects) channel->getEffectChain().swapPlugins(0, 1);
    GoldenAudio::prepareEngine(engine, tm, cfg);

    AudioExporter exporter(engine, *tm);
    AudioExporter::Config c;
    c.scope = AudioExporter::RenderScope::FullSong;
    c.endBeat = 8.0;
    c.sampleRate = cfg.sampleRate;
    c.bitDepth = AudioExporter::BitDepth::Float_32;
    c.tailSeconds = 0.0;
    AudioExporter::RenderedAudio out;
    if (!exporter.renderToBuffer(c, out).ok() || out.frames < cfg.sampleRate * 3) return {};

    const auto levelDb = [&](double at) { // over 50 ms, 29 whole cycles of the tone
        double sum = 0.0;
        const auto first = static_cast<size_t>(at * out.sampleRate), count = static_cast<size_t>(out.sampleRate / 20);
        for (size_t f = first; f < first + count; ++f) sum += std::pow(out.interleaved[f * out.numChannels], 2.0);
        return 20.0 * std::log10(std::sqrt(sum / static_cast<double>(count)) / (0.05 / std::sqrt(2.0)));
    };
    const auto drawnDb = [&](double at) {
        const double v = curve.getValueAtBeat((at + 0.025) * 2.0);
        return move == Move::EqGain ? 36.0 * (v - 0.5) : move == Move::Volume ? 20.0 * std::log10(v) : 0.0;
    };
    Exported result{true, 0.0, levelDb(3.85) - levelDb(0.25)};
    for (double t = 0.25; t < 3.87; t += 0.05) result.furthest = std::max(result.furthest, std::fabs(levelDb(t) - drawnDb(t)));
    return result;
}
} // namespace

int main() {
    const Exported still = exportWith(Move::Nothing), knob = exportWith(Move::EqGain), swapped = exportWith(Move::EqGain, true),
                   volume = exportWith(Move::Volume);
    std::cout << "furthest from the curve: EQ gain " << knob.furthest << " dB, volume " << volume.furthest << " dB, nothing "
              << still.furthest << " dB\n";
    check(still.ok && still.furthest < 0.05, "with nothing automated the tone stays level");
    check(knob.ok && knob.rise > 10.0 && knob.furthest < 0.1, "an automated effect follows its curve in time");
    check(swapped.ok && std::fabs(swapped.rise - knob.rise) < 0.01, "and its curve stays with it when the effects are reordered");
    check(volume.ok && volume.rise > 5.0 && volume.furthest < 0.1, "volume follows its curve in time");
    std::cout << (g_failures ? "[FAIL] AutomationExportTest\n" : "[PASS] AutomationExportTest\n");
    return g_failures ? 1 : 0;
}

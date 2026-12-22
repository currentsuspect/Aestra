// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// AutomationPlaybackTest
// End-to-end regression for the automation playback pipe:
//
//   1. Drawn/loaded curves must actually reach the engine and shape output.
//      (PlaylistModel::buildRuntimeSnapshot never copied lane automation into
//      the snapshot, so automation persisted and displayed but NEVER played.)
//   2. Tempo changes must not shift automation in musical time (evaluation was
//      mixed-domain: stale add-time sample cache vs current-tempo target).
//   3. UI point drags edit point beats only; playback must follow the beat.
//   4. Pan automation pans; volume-only lanes keep the fader path intact.
//
// Drives the real RT path (AudioEngine::processBlock) with a deterministic
// generator plugin — no clips, no devices, no file I/O.

#include "Commands/ImportAudioClipCommand.h"
#include "Commands/ClipPlacement.h"
#include "Commands/CreateTrackWithLaneCommand.h"
#include "Core/AudioEngine.h"
#include "Core/AudioGraph.h"
#include "Core/AudioGraphBuilder.h"
#include "Core/AutomationCurve.h"
#include "Core/MixerChannel.h"
#include "Models/PlaylistModel.h"
#include "Models/TrackManager.h"
#include "Plugin/EffectChain.h"
#include "Plugin/PluginHost.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace Aestra::Audio;

namespace {

constexpr uint32_t kSampleRate = 48000;
constexpr uint32_t kBlockFrames = 256;
constexpr uint32_t kChannels = 2;

void require(bool cond, const std::string& msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        std::exit(1);
    }
}

// Constant-amplitude sine on both channels: gain changes read directly as
// RMS ratios, and pan gains read as L/R dominance.
class SineGeneratorPlugin : public IPluginInstance {
public:
    SineGeneratorPlugin() {
        m_info.id = "aestra.test.automation_generator";
        m_info.name = "AutomationGenerator";
        m_info.vendor = "Aestra Test";
        m_info.version = "1.0";
        m_info.category = "Test";
        m_info.format = PluginFormat::Internal;
        m_info.type = PluginType::Effect;
        m_info.numAudioInputs = 2;
        m_info.numAudioOutputs = 2;
    }

    bool initialize(double, uint32_t) override { return true; }
    void shutdown() override {}
    void activate() override { m_active = true; }
    void deactivate() override { m_active = false; }
    bool isActive() const override { return m_active; }

    void process(const float* const* /*inputs*/, float** outputs, uint32_t /*numInputChannels*/,
                 uint32_t numOutputChannels, uint32_t numFrames, const MidiBuffer* = nullptr,
                 MidiBuffer* = nullptr) override {
        if (!outputs || numOutputChannels < 2 || !outputs[0] || !outputs[1]) {
            return;
        }
        for (uint32_t k = 0; k < numFrames; ++k) {
            const double phase =
                2.0 * 3.14159265358979 * 220.0 * (static_cast<double>(m_sampleIndex + k) / kSampleRate);
            const float s = 0.25f * static_cast<float>(std::sin(phase));
            outputs[0][k] = s;
            outputs[1][k] = s;
        }
        m_sampleIndex += numFrames;
    }

    std::vector<PluginParameter> getParameters() const override { return {}; }
    uint32_t getParameterCount() const override { return 0; }
    float getParameter(uint32_t) const override { return 0.0f; }
    void setParameter(uint32_t, float) override {}
    std::string getParameterDisplay(uint32_t) const override { return {}; }
    std::vector<uint8_t> saveState() const override { return {}; }
    bool loadState(const std::vector<uint8_t>&) override { return true; }
    bool hasEditor() const override { return false; }
    bool openEditor(void*) override { return false; }
    void closeEditor() override {}
    bool isEditorOpen() const override { return false; }
    std::pair<int, int> getEditorSize() const override { return {0, 0}; }
    bool resizeEditor(int, int) override { return false; }
    const PluginInfo& getInfo() const override { return m_info; }
    uint32_t getLatencySamples() const override { return 0; }
    uint32_t getTailSamples() const override { return 0; }
    WatchdogStats getWatchdogStats() const override { return {}; }
    void resetWatchdog() override {}
    bool isBypassedByWatchdog() const override { return false; }
    bool isCrashed() const override { return false; }

private:
    PluginInfo m_info{};
    uint64_t m_sampleIndex{0};
    bool m_active{false};
};

// Gain effect whose single parameter (id 0) scales the signal. Parameter
// storage is atomic, mirroring the internal-plugin contract that makes
// per-block automation writes RT-safe. The reported format is configurable so
// the test can prove non-Internal formats are NOT driven by Custom curves.
class GainParamPlugin : public IPluginInstance {
public:
    // `realtimeAutomation` is what the plugin DECLARES through the V8-A5
    // contract. It is deliberately independent of `format`: the engine must
    // act on the declaration, never on the format name.
    GainParamPlugin(PluginFormat format, bool realtimeAutomation) : m_realtimeAutomation(realtimeAutomation) {
        m_info.id = "aestra.test.automation_gain";
        m_info.name = "AutomationGain";
        m_info.vendor = "Aestra Test";
        m_info.version = "1.0";
        m_info.category = "Test";
        m_info.format = format;
        m_info.type = PluginType::Effect;
        m_info.numAudioInputs = 2;
        m_info.numAudioOutputs = 2;
    }

    bool initialize(double, uint32_t) override { return true; }
    void shutdown() override {}
    void activate() override { m_active = true; }
    void deactivate() override { m_active = false; }
    bool isActive() const override { return m_active; }

    void process(const float* const* /*inputs*/, float** outputs, uint32_t /*numInputChannels*/,
                 uint32_t numOutputChannels, uint32_t numFrames, const MidiBuffer* = nullptr,
                 MidiBuffer* = nullptr) override {
        if (!outputs || numOutputChannels < 2 || !outputs[0] || !outputs[1]) {
            return;
        }
        const float g = m_gain.load(std::memory_order_relaxed);
        for (uint32_t k = 0; k < numFrames; ++k) {
            outputs[0][k] *= g;
            outputs[1][k] *= g;
        }
    }

    std::vector<PluginParameter> getParameters() const override { return {{0, "Gain", "Gn", "", 1.0f, 0.0f, 1.0f}}; }
    uint32_t getParameterCount() const override { return 1; }
    float getParameter(uint32_t id) const override { return id == 0 ? m_gain.load(std::memory_order_relaxed) : 0.0f; }
    void setParameter(uint32_t id, float value) override {
        if (id == 0) {
            m_gain.store(value, std::memory_order_relaxed);
        }
    }
    bool supportsRealtimeAutomation() const noexcept override { return m_realtimeAutomation; }
    void applyAutomation(uint32_t id, float normalizedValue) noexcept override { setParameter(id, normalizedValue); }
    std::string getParameterDisplay(uint32_t) const override { return {}; }
    std::vector<uint8_t> saveState() const override { return {}; }
    bool loadState(const std::vector<uint8_t>&) override { return true; }
    bool hasEditor() const override { return false; }
    bool openEditor(void*) override { return false; }
    void closeEditor() override {}
    bool isEditorOpen() const override { return false; }
    std::pair<int, int> getEditorSize() const override { return {0, 0}; }
    bool resizeEditor(int, int) override { return false; }
    const PluginInfo& getInfo() const override { return m_info; }
    uint32_t getLatencySamples() const override { return 0; }
    uint32_t getTailSamples() const override { return 0; }
    WatchdogStats getWatchdogStats() const override { return {}; }
    void resetWatchdog() override {}
    bool isBypassedByWatchdog() const override { return false; }
    bool isCrashed() const override { return false; }

private:
    PluginInfo m_info{};
    std::atomic<float> m_gain{1.0f};
    bool m_active{false};
    bool m_realtimeAutomation{false};
};

struct Rendered {
    std::vector<float> left;
    std::vector<float> right;
    bool hasInvalid = false;
    uint64_t unsupportedSkips = 0; // AudioEngine::automationUnsupportedSkips() after the render
};

// Builds a one-insert project whose Playlist-hosted `curves` explicitly target
// that insert, sets the playlist BPM to `renderBpm`, and renders `beats` beats.
// An optional extra effect is inserted at chain slot 1 (after the generator).
Rendered renderWithAutomation(const std::vector<AutomationCurve>& curves, double renderBpm, double beats,
                              std::shared_ptr<IPluginInstance> slot1Fx = nullptr,
                              std::function<void(AutomationCurve&, MixerChannel&)> fixup = nullptr,
                              size_t fxSlot = 1, float trimDb = 0.0f) {
    auto trackManager = std::make_shared<TrackManager>();
    trackManager->setOutputSampleRate(static_cast<double>(kSampleRate));

    MixerChannel* src = trackManager->addChannel("src");
    require(src != nullptr, "addChannel failed");
    require(src->getEffectChain().insertPlugin(0, std::make_shared<SineGeneratorPlugin>()), "generator insert failed");
    if (slot1Fx) {
        require(src->getEffectChain().insertPlugin(fxSlot, std::move(slot1Fx)), "effect insert failed");
    }

    auto& playlist = trackManager->getPlaylistModel();
    playlist.setProjectSampleRate(static_cast<double>(kSampleRate));
    playlist.setBPM(renderBpm);
    const auto laneId = playlist.createLane("lane0");
    auto* lane = playlist.getLane(laneId);
    require(lane != nullptr, "getLane failed");
    lane->automationCurves = curves;
    for (auto& curve : lane->automationCurves) {
        curve.mixerChannelId = src->getChannelId();
        if (fixup) {
            fixup(curve, *src);
        }
    }

    AudioEngine engine;
    engine.setTrackManager(trackManager);
    engine.setSampleRate(kSampleRate);
    engine.setBufferConfig(kBlockFrames, kChannels);
    trackManager->buildAndShareSlotMap();
    if (auto slotMap = trackManager->getChannelSlotMapShared()) {
        engine.setChannelSlotMap(slotMap);
        // Trim reaches the RT side through the continuous-param store (SetTrimCommand's path).
        if (auto continuous = trackManager->getContinuousParams()) {
            continuous->setTrimDb(slotMap->getSlotIndex(src->getChannelId()), trimDb);
            engine.setContinuousParams(continuous);
        }
    }
    engine.setGraph(AudioGraphBuilder::buildFromTrackManager(*trackManager));
    engine.setSafetyLimiterEnabled(false);
    engine.setTransportPlaying(true); // automation position tracks the transport

    const double samplesPerBeat = (static_cast<double>(kSampleRate) * 60.0) / renderBpm;
    const uint64_t totalFrames = static_cast<uint64_t>(beats * samplesPerBeat);

    Rendered out;
    out.left.reserve(totalFrames);
    out.right.reserve(totalFrames);
    std::vector<float> block(static_cast<size_t>(kBlockFrames) * kChannels, 0.0f);
    uint64_t rendered = 0;
    while (rendered < totalFrames) {
        std::fill(block.begin(), block.end(), 0.0f);
        engine.processBlock(block.data(), nullptr, kBlockFrames, static_cast<double>(rendered) / kSampleRate);
        for (uint32_t k = 0; k < kBlockFrames && rendered + k < totalFrames; ++k) {
            const float l = block[static_cast<size_t>(k) * 2];
            const float r = block[static_cast<size_t>(k) * 2 + 1];
            if (!std::isfinite(l) || !std::isfinite(r)) {
                out.hasInvalid = true;
            }
            out.left.push_back(l);
            out.right.push_back(r);
        }
        rendered += kBlockFrames;
    }
    out.unsupportedSkips = engine.automationUnsupportedSkips();
    return out;
}

double rmsWindow(const std::vector<float>& x, double fromBeat, double toBeat, double bpm) {
    const double samplesPerBeat = (static_cast<double>(kSampleRate) * 60.0) / bpm;
    const size_t from = static_cast<size_t>(fromBeat * samplesPerBeat);
    const size_t to = std::min(static_cast<size_t>(toBeat * samplesPerBeat), x.size());
    if (to <= from) {
        return 0.0;
    }
    double acc = 0.0;
    for (size_t i = from; i < to; ++i) {
        acc += static_cast<double>(x[i]) * x[i];
    }
    return std::sqrt(acc / static_cast<double>(to - from));
}

AutomationCurve volumeCurve(std::initializer_list<std::pair<double, float>> pts, double addTimeSamplesPerBeat) {
    AutomationCurve curve("Volume", AutomationTarget::Volume);
    curve.setDefaultValue(1.0f);
    for (const auto& [beat, value] : pts) {
        curve.addPoint(beat, value, addTimeSamplesPerBeat, 0.0f);
    }
    return curve;
}

// An audio file brought onto a track, then a volume curve drawn on that track: what a producer does. Everything above
// puts its sound inside the mixer channel by hand, so it could not see that imported audio never went through one.
std::vector<float> renderImportedClip(bool withCurve, bool ontoNewTrack) {
    auto tm = std::make_shared<TrackManager>();
    tm->setOutputSampleRate(static_cast<double>(kSampleRate));
    auto& playlist = tm->getPlaylistModel();
    playlist.setProjectSampleRate(static_cast<double>(kSampleRate));
    playlist.setBPM(120.0);
    CreateTrackWithLaneCommand track(*tm, "Track 1");
    track.execute();
    PlaylistLaneID laneId = track.getLaneId();
    require(tm->resolveLaneChannelId(laneId) != 0, "the new track has no mixer channel");

    constexpr double kSeconds = 3.0;
    auto buffer = std::make_shared<AudioBufferData>();
    buffer->sampleRate = kSampleRate;
    buffer->numChannels = 2;
    buffer->numFrames = static_cast<uint64_t>(kSeconds * kSampleRate);
    buffer->interleavedData.resize(buffer->numFrames * 2);
    for (uint64_t i = 0; i < buffer->numFrames; ++i) {
        const float v = 0.25f * static_cast<float>(std::sin(2.0 * 3.14159265358979 * 220.0 * i / kSampleRate));
        buffer->interleavedData[i * 2] = buffer->interleavedData[i * 2 + 1] = v;
    }
    ImportAudioClipCommand import(*tm, laneId, "imported.wav", "imported", buffer, 0.0, kSeconds, kSeconds * 2.0);
    import.execute();
    const PatternID patternId = tm->getPatternManager().getAllPatterns().front()->id;
    if (ontoNewTrack) { // the browser's way in: the clip makes its own track
        ClipInstance clip = *playlist.getClip(playlist.getLane(laneId)->clips.front().id);
        playlist.removeClip(clip.id);
        clip.id = ClipInstanceID::generate();
        tm->getPatternManager().setPatternMixerChannel(patternId, 0);
        require(placeClipAsOneUndoStep(*tm, PlaylistLaneID{}, clip, "New", "Add"), "the clip was not placed");
        laneId = playlist.findClipLane(clip.id);
    }

    if (withCurve) {
        AutomationCurve curve = volumeCurve({{0.0, 1.0f}, {2.0, 1.0f}, {4.0, 0.0f}}, 24000.0);
        curve.mixerChannelId = tm->resolveLaneChannelId(laneId); // as the timeline binds a drawn curve
        playlist.getLane(laneId)->automationCurves.push_back(curve);
    }

    AudioEngine engine;
    engine.setTrackManager(tm);
    engine.setSampleRate(kSampleRate);
    engine.setBufferConfig(kBlockFrames, kChannels);
    tm->buildAndShareSlotMap();
    if (auto slotMap = tm->getChannelSlotMapShared()) engine.setChannelSlotMap(slotMap);
    engine.setGraph(AudioGraphBuilder::buildFromTrackManager(*tm));
    engine.setSafetyLimiterEnabled(false);
    engine.setTransportPlaying(true);
    std::vector<float> left, block(static_cast<size_t>(kBlockFrames) * kChannels);
    while (left.size() < static_cast<size_t>(kSeconds * kSampleRate)) {
        std::fill(block.begin(), block.end(), 0.0f);
        engine.processBlock(block.data(), nullptr, kBlockFrames, static_cast<double>(left.size()) / kSampleRate);
        for (uint32_t k = 0; k < kBlockFrames; ++k) left.push_back(block[static_cast<size_t>(k) * 2]);
    }
    return left;
}

constexpr double kSpbAt120 = (static_cast<double>(kSampleRate) * 60.0) / 120.0; // 24000

} // namespace

int main() {
    // ---------------- 0. Imported audio follows the volume curve of the track it was dropped on, and without a curve
    // it plays at its own level (going through the track must not change it).
    for (const bool ontoNewTrack : {false, true}) {
        const std::string where = ontoNewTrack ? "imported onto a new track: " : "imported onto a track: ";
        const auto plain = renderImportedClip(false, ontoNewTrack);
        const auto shaped = renderImportedClip(true, ontoNewTrack);
        const double level = rmsWindow(plain, 0.5, 1.5, 120.0);
        const double loud = rmsWindow(shaped, 0.5, 1.5, 120.0);
        const double silent = rmsWindow(shaped, 4.5, 5.5, 120.0);
        const double plainTail = rmsWindow(plain, 4.5, 5.5, 120.0); // the clip still plays here, so silence is the curve
        std::cout << where << "plain=" << level << "/" << plainTail << " loud=" << loud << " tail=" << silent << "\n";
        require(std::abs(plainTail - level) < 0.002, where + "the clip has ended before the curve is measured");
        require(std::abs(level - 0.25 / std::sqrt(2.0)) < 0.002, where + "the clip does not play at its own level");
        require(std::abs(loud - level) < 0.002, where + "a curve at full changes the level");
        require(silent < 0.02 * loud, where + "the volume curve does nothing to the sound");
    }

    // ---------------- 1. Primary regression: a drawn volume curve is audible
    // end-to-end. Full gain until beat 2, linear fade to silence at beat 4.
    {
        const auto r =
            renderWithAutomation({volumeCurve({{0.0, 1.0f}, {2.0, 1.0f}, {4.0, 0.0f}}, kSpbAt120)}, 120.0, 6.0);
        require(!r.hasInvalid, "volume: output contains NaN/Inf");
        const double loud = rmsWindow(r.left, 0.5, 1.5, 120.0);
        const double mid = rmsWindow(r.left, 2.9, 3.1, 120.0);
        const double silent = rmsWindow(r.left, 4.5, 5.5, 120.0);
        std::cout << "volume automation: loud=" << loud << " mid=" << mid << " tail=" << silent << "\n";
        require(loud > 1.0e-3, "volume automation region is silent (curve never reached the engine)");
        require(mid > 0.35 * loud && mid < 0.65 * loud, "volume automation midpoint is not ~half gain");
        require(silent < 0.02 * loud, "volume automation did not fade to silence (curve ignored)");
    }

    // ---------------- 2. Tempo-change correctness: the same curve added while
    // the project was at 120 BPM must stay beat-aligned when rendered at 240.
    // (Pre-fix, the stale sample cache stretched the fade to twice as long.)
    {
        const auto r =
            renderWithAutomation({volumeCurve({{0.0, 1.0f}, {2.0, 1.0f}, {4.0, 0.0f}}, kSpbAt120)}, 240.0, 8.0);
        require(!r.hasInvalid, "tempo: output contains NaN/Inf");
        const double loud = rmsWindow(r.left, 0.5, 1.5, 240.0);
        const double silent = rmsWindow(r.left, 5.0, 7.0, 240.0);
        require(loud > 1.0e-3, "tempo: automation region is silent");
        require(silent < 0.02 * loud,
                "tempo: automation shifted in musical time after BPM change (sample-domain evaluation)");
    }

    // ---------------- 3. UI drag contract: drags edit point beats in place and
    // re-sort; playback must follow the new beat, not a stale sample cache.
    {
        auto curve = volumeCurve({{0.0, 1.0f}, {4.0, 1.0f}}, kSpbAt120);
        auto& pts = curve.getPoints();
        pts[1].beat = 1.0;   // drag the beat-4 point to beat 1...
        pts[1].value = 0.0f; // ...and to zero gain (exactly what TrackUIComponent does)
        curve.sortPoints();
        const auto r = renderWithAutomation({curve}, 120.0, 4.0);
        require(!r.hasInvalid, "drag: output contains NaN/Inf");
        const double loud = rmsWindow(r.left, 0.0, 0.7, 120.0);
        const double silent = rmsWindow(r.left, 1.5, 3.5, 120.0);
        require(loud > 1.0e-3, "drag: pre-fade region is silent");
        require(silent < 0.02 * loud, "drag: playback ignored the dragged point (stale sample cache)");
    }

    // ---------------- 4. Pan automation pans; the volume path stays fader-driven
    // when no volume curve exists.
    {
        AutomationCurve pan("Pan", AutomationTarget::Pan);
        pan.setDefaultValue(0.0f);
        pan.addPoint(0.0, -1.0f, kSpbAt120, 0.0f);
        pan.addPoint(2.0, -1.0f, kSpbAt120, 0.0f);
        pan.addPoint(2.5, 1.0f, kSpbAt120, 0.0f);
        const auto r = renderWithAutomation({pan}, 120.0, 5.0);
        require(!r.hasInvalid, "pan: output contains NaN/Inf");
        const double leftEarly = rmsWindow(r.left, 0.5, 1.5, 120.0);
        const double rightEarly = rmsWindow(r.right, 0.5, 1.5, 120.0);
        const double leftLate = rmsWindow(r.left, 3.5, 4.5, 120.0);
        const double rightLate = rmsWindow(r.right, 3.5, 4.5, 120.0);
        std::cout << "pan automation: earlyL=" << leftEarly << " earlyR=" << rightEarly << " lateL=" << leftLate
                  << " lateR=" << rightLate << "\n";
        require(leftEarly > 1.0e-3, "pan: hard-left region has no left signal");
        require(rightEarly < 0.05 * leftEarly, "pan: hard-left region leaks right signal");
        require(rightLate > 1.0e-3, "pan: hard-right region has no right signal");
        require(leftLate < 0.05 * rightLate, "pan: hard-right region leaks left signal");
    }

    // ---------------- 5. Plugin-parameter automation (Custom target): a curve
    // addressed at {effect slot 1, param 0} drives a gain plugin that declares
    // render-thread automation — output fades even though volume/pan
    // automation is absent. Nothing is skipped.
    {
        AutomationCurve param("Gain", AutomationTarget::Custom);
        param.setDefaultValue(1.0f);
        param.paramId = 0;
        param.addPoint(0.0, 1.0f, kSpbAt120, 0.0f);
        param.addPoint(2.0, 1.0f, kSpbAt120, 0.0f);
        param.addPoint(4.0, 0.0f, kSpbAt120, 0.0f);
        const auto r = renderWithAutomation(
            {param}, 120.0, 6.0, std::make_shared<GainParamPlugin>(PluginFormat::Internal, true),
            [](AutomationCurve& curve, MixerChannel& channel) {
                curve.deviceInstanceId = channel.getEffectChain().getSlotInstanceId(1);
            });
        require(!r.hasInvalid, "param: output contains NaN/Inf");
        require(r.unsupportedSkips == 0, "param: a plugin that declares support was counted as unsupported");
        const double loud = rmsWindow(r.left, 0.5, 1.5, 120.0);
        const double mid = rmsWindow(r.left, 2.9, 3.1, 120.0);
        const double silent = rmsWindow(r.left, 4.5, 5.5, 120.0);
        std::cout << "param automation: loud=" << loud << " mid=" << mid << " tail=" << silent << "\n";
        require(loud > 1.0e-3, "param automation region is silent");
        require(mid > 0.35 * loud && mid < 0.65 * loud, "param automation midpoint is not ~half gain");
        require(silent < 0.02 * loud, "param automation did not drive the plugin parameter");
    }

    // ---------------- 6. The render-thread automation contract (V8-A5). The
    // engine drives a plugin because it DECLARES supportsRealtimeAutomation(),
    // never because of its format name. Four plugins, same curve:
    //   6a Internal + declares  -> driven (section 5)
    //   6b VST3     + no declare -> skipped and counted (no host queue yet)
    //   6c VST3     + declares  -> DRIVEN: a third-party adapter that satisfies
    //                              the contract needs no engine change
    //   6d Internal + no declare -> skipped: the engine no longer trusts the
    //                              format, the plugin has to say so
    auto fadeCurve = [] {
        AutomationCurve param("Gain", AutomationTarget::Custom);
        param.setDefaultValue(1.0f);
        param.paramId = 0;
        param.addPoint(0.0, 1.0f, kSpbAt120, 0.0f);
        param.addPoint(4.0, 0.0f, kSpbAt120, 0.0f);
        return param;
    };
    auto aimAtSlot1 = [](AutomationCurve& curve, MixerChannel& channel) {
        curve.deviceInstanceId = channel.getEffectChain().getSlotInstanceId(1);
    };
    {
        const auto r = renderWithAutomation({fadeCurve()}, 120.0, 6.0,
                                            std::make_shared<GainParamPlugin>(PluginFormat::VST3, false), aimAtSlot1);
        require(!r.hasInvalid, "6b: output contains NaN/Inf");
        const double early = rmsWindow(r.left, 0.5, 1.5, 120.0);
        const double late = rmsWindow(r.left, 4.5, 5.5, 120.0);
        require(early > 1.0e-3, "6b: output is silent");
        require(late > 0.8 * early, "6b: a curve drove a plugin that does not declare render-thread automation");
        require(r.unsupportedSkips > 0, "6b: the skip was silent: the unsupported-automation counter did not move");
    }
    {
        const auto r = renderWithAutomation({fadeCurve()}, 120.0, 6.0,
                                            std::make_shared<GainParamPlugin>(PluginFormat::VST3, true), aimAtSlot1);
        require(!r.hasInvalid, "6c: output contains NaN/Inf");
        const double early = rmsWindow(r.left, 0.5, 1.5, 120.0);
        const double late = rmsWindow(r.left, 4.5, 5.5, 120.0);
        std::cout << "contract (VST3 format, declares support): early=" << early << " late=" << late << "\n";
        require(early > 1.0e-3, "6c: output is silent");
        require(late < 0.02 * early, "6c: a non-Internal plugin that declares support was not driven (format is still gating)");
        require(r.unsupportedSkips == 0, "6c: a plugin that declares support was counted as unsupported");
    }
    {
        const auto r = renderWithAutomation({fadeCurve()}, 120.0, 6.0,
                                            std::make_shared<GainParamPlugin>(PluginFormat::Internal, false), aimAtSlot1);
        require(!r.hasInvalid, "6d: output contains NaN/Inf");
        const double early = rmsWindow(r.left, 0.5, 1.5, 120.0);
        const double late = rmsWindow(r.left, 4.5, 5.5, 120.0);
        require(early > 1.0e-3, "6d: output is silent");
        require(late > 0.8 * early, "6d: an Internal-format plugin that does not declare support was driven by its format name");
        require(r.unsupportedSkips > 0, "6d: the skip was silent");
    }

    // ---------------- 6e. Insert slots are no longer a fixed ten (V8-S3). The
    // effect sits at slot 12, past the old array; the audio thread renders it
    // through the grown snapshot and a curve addressed to its identity drives it.
    {
        const auto r = renderWithAutomation(
            {fadeCurve()}, 120.0, 6.0, std::make_shared<GainParamPlugin>(PluginFormat::Internal, true),
            [](AutomationCurve& curve, MixerChannel& channel) {
                curve.deviceInstanceId = channel.getEffectChain().getSlotInstanceId(12);
            },
            12);
        require(!r.hasInvalid, "6e: output contains NaN/Inf");
        const double early = rmsWindow(r.left, 0.5, 1.5, 120.0);
        const double late = rmsWindow(r.left, 4.5, 5.5, 120.0);
        std::cout << "automation at slot 12: early=" << early << " late=" << late << "\n";
        require(early > 1.0e-3, "6e: a plugin at slot 12 does not pass audio (the chain stopped at ten)");
        require(late < 0.02 * early, "6e: automation did not drive a plugin past the tenth slot");
        require(r.unsupportedSkips == 0, "6e: the plugin was counted as unsupported");
    }

    // ---------------- 7. UI-created empty curve contract: the first point on
    // an empty lane creates a Volume curve with defaultValue 1.0 (neutral).
    // An empty curve must NOT silence the channel — the pre-fix UI creation
    // path left defaultValue at 0.0, which muted the channel until a point
    // was added.
    {
        AutomationCurve empty("Volume", AutomationTarget::Volume);
        empty.setDefaultValue(1.0f); // exactly what TrackUIComponent now sets
        const auto r = renderWithAutomation({empty}, 120.0, 3.0);
        const auto baseline = renderWithAutomation({}, 120.0, 3.0);
        require(!r.hasInvalid, "empty-curve: output contains NaN/Inf");
        const double level = rmsWindow(r.left, 0.5, 2.5, 120.0);
        const double baseLevel = rmsWindow(baseline.left, 0.5, 2.5, 120.0);
        std::cout << "empty volume curve (default 1.0): rms=" << level << " baseline=" << baseLevel << "\n";
        require(level > 1.0e-3, "empty-curve: default-1.0 volume curve silenced the channel");
        require(level > 0.95 * baseLevel, "empty-curve: default-1.0 volume curve attenuated the channel");
    }

    // ---------------- 8. Automation COMPOSES with the fader (FD-64 item 4, #466):
    // the curve sets the level, the fader and trim trim on top of it. Flat
    // curves, steady-state windows (not peaks), compared to an unautomated
    // unity render of the same signal.
    {
        auto flat = [](double v) { return volumeCurve({{0.0, static_cast<float>(v)}, {8.0, static_cast<float>(v)}}, kSpbAt120); };
        const auto unity = renderWithAutomation({}, 120.0, 6.0);
        const double ref = rmsWindow(unity.left, 2.0, 5.0, 120.0);
        require(ref > 1.0e-3, "compose: reference render is silent");
        auto level = [&](double curveValue, float fader, float trimDb) {
            const auto r = renderWithAutomation({flat(curveValue)}, 120.0, 6.0, nullptr,
                                                [&](AutomationCurve&, MixerChannel& ch) { ch.setVolume(fader); },
                                                1, trimDb);
            require(!r.hasInvalid, "compose: output contains NaN/Inf");
            return rmsWindow(r.left, 2.0, 5.0, 120.0) / ref;
        };
        // 8a: curve 0.5 with the fader at -6 dB (0.5) -> 0.25, not 0.5.
        const double a = level(0.5, 0.5f, 0.0f);
        std::cout << "compose curve*fader: " << a << " (want 0.25)\n";
        require(std::abs(a - 0.25) < 0.02, "8a: volume curve discarded the fader (override, not compose)");
        // 8b: fader at unity -> the curve alone (regression pin of the old behaviour).
        const double b = level(0.5, 1.0f, 0.0f);
        require(std::abs(b - 0.5) < 0.02, "8b: curve at unity fader is not the curve level");
        // 8c: curve * fader * trim (-6.0206 dB trim = x0.5).
        const double c = level(0.5, 1.0f, -6.0206f);
        std::cout << "compose curve*trim: " << c << " (want 0.25)\n";
        require(std::abs(c - 0.25) < 0.02, "8c: volume curve discarded the trim");
    }

    // ---------------- 8d. Pan: automation pan + fader pan are summed, then
    // clamped to [-1, 1].
    {
        auto flatPan = [](float v) {
            AutomationCurve pan("Pan", AutomationTarget::Pan);
            pan.setDefaultValue(0.0f);
            pan.addPoint(0.0, v, kSpbAt120, 0.0f);
            pan.addPoint(8.0, v, kSpbAt120, 0.0f);
            return pan;
        };
        auto pans = [&](float curveValue, float faderPan) {
            return renderWithAutomation({flatPan(curveValue)}, 120.0, 6.0, nullptr,
                                        [&](AutomationCurve&, MixerChannel& ch) { ch.setPan(faderPan); });
        };
        // +0.5 curve and -0.5 fader cancel to centre: L == R.
        const auto centre = pans(0.5f, -0.5f);
        const double cl = rmsWindow(centre.left, 2.0, 5.0, 120.0);
        const double cr = rmsWindow(centre.right, 2.0, 5.0, 120.0);
        std::cout << "pan sum cancel: L=" << cl << " R=" << cr << "\n";
        require(cl > 1.0e-3 && std::abs(cl - cr) < 0.02 * cl, "8d: pan curve and fader pan did not sum to centre");
        // 0.8 + 0.6 clamps to hard right: left is silent.
        const auto hard = pans(0.8f, 0.6f);
        const double hl = rmsWindow(hard.left, 2.0, 5.0, 120.0);
        const double hr = rmsWindow(hard.right, 2.0, 5.0, 120.0);
        std::cout << "pan sum clamp: L=" << hl << " R=" << hr << "\n";
        require(hr > 1.0e-3 && hl < 0.02 * hr, "8d: summed pan was not clamped to hard right");
    }

    std::cout << "[PASS] AutomationPlaybackTest\n";
    return 0;
}

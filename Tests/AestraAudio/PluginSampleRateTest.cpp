// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Every plugin is told the sample rate it really plays at (26 Dec 2026). Vital added to the Arsenal in a 48 kHz engine had
// been told 44.1 kHz: the A above middle C came out at 479 Hz. ExportPitchAcrossRatesTest covers the built-in sampler, which
// follows the engine by itself; this one drives a synth and an effect that only know what initialize() tells them.

#include "GoldenAudio/GoldenAudioHarness.h"

#include "IO/AudioExporter.h"
#include "Plugin/EffectChain.h"
#include "Plugin/PluginHost.h"
#include "Plugin/PluginManager.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

using namespace Aestra::Audio;

namespace {
constexpr double kTau = 6.28318530717958647692;
int g_failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) { std::printf("[FAIL] %s\n", what.c_str()); ++g_failures; }
}

/// As an instrument: a steady 440 Hz tone, by the rate it was told. As an effect: passes the sound through.
class RatePlugin final : public IPluginInstance {
public:
    explicit RatePlugin(PluginType type) {
        m_info.id = "aestra.test.rate";
        m_info.name = "RatePlugin";
        m_info.format = PluginFormat::Internal;
        m_info.type = type;
        m_info.numAudioInputs = type == PluginType::Effect ? 2 : 0;
        m_info.numAudioOutputs = 2;
    }
    bool initialize(double rate, uint32_t block) override {
        toldRate = rate;
        toldBlock = block;
        return true;
    }
    void shutdown() override {}
    void activate() override { m_active = true; }
    void deactivate() override { m_active = false; }
    bool isActive() const override { return m_active; }
    void process(const float* const* inputs, float** outputs, uint32_t, uint32_t numOut, uint32_t frames,
                 const MidiBuffer* = nullptr, MidiBuffer* = nullptr) override {
        if (frames > toldBlock) blockTooLong = true;
        if (m_info.type == PluginType::Effect) renderedAtRate = toldRate;
        for (uint32_t i = 0; i < frames; ++i) {
            const float tone = static_cast<float>(0.5 * std::sin(m_phase));
            m_phase = std::fmod(m_phase + kTau * 440.0 / toldRate, kTau);
            for (uint32_t c = 0; c < numOut; ++c) {
                if (!outputs[c]) continue;
                if (m_info.type == PluginType::Instrument) outputs[c][i] = tone;
                else outputs[c][i] = inputs && inputs[c] ? inputs[c][i] : 0.0f;
            }
        }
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

    double toldRate{44100.0};
    uint32_t toldBlock{0};
    double renderedAtRate{0.0};
    bool blockTooLong{false};

private:
    PluginInfo m_info{};
    double m_phase{0.0};
    bool m_active{false};
};

// Pitch from rising zero crossings over the middle of the file.
double measureHz(const std::vector<float>& interleaved, uint32_t channels, uint32_t rate) {
    const size_t frames = interleaved.size() / channels;
    int crossings = 0;
    double first = -1.0, last = -1.0;
    for (size_t i = frames / 4 + 1; i < frames / 2; ++i) {
        const float a = interleaved[(i - 1) * channels], b = interleaved[i * channels];
        if (a >= 0.0f || b < 0.0f) continue;
        last = static_cast<double>(i - 1) + static_cast<double>(-a) / (b - a);
        if (first < 0.0) first = last;
        ++crossings;
    }
    return crossings > 1 ? (crossings - 1) * static_cast<double>(rate) / (last - first) : 0.0;
}

struct Session {
    GoldenAudio::SessionConfig cfg;
    std::shared_ptr<TrackManager> tm = std::make_shared<TrackManager>();
    std::unique_ptr<AudioEngine> engine = std::make_unique<AudioEngine>();
    std::shared_ptr<RatePlugin> synth = std::make_shared<RatePlugin>(PluginType::Instrument);
    std::shared_ptr<RatePlugin> effect = std::make_shared<RatePlugin>(PluginType::Effect);

    Session() {
        PluginManager::getInstance().initialize();
        tm->setOutputSampleRate(cfg.sampleRate);
        tm->getPlaylistModel().setBPM(cfg.bpm);
        auto* channel = tm->addChannel("Keys");
        auto& units = tm->getUnitManager();
        const UnitID unit = units.createUnit("Synth", UnitGroup::Synth);
        units.setUnitEnabled(unit, true);
        units.setUnitGain(unit, 1.0f);
        units.setUnitMixerChannel(unit, channel->getChannelId());
        synth->initialize(44100.0, 512); // as the app set it up, whatever the engine ran at
        units.attachPlugin(unit, "aestra.test.rate", synth);
        channel->getEffectChain().insertPlugin(0, effect);

        auto& patterns = tm->getPatternManager();
        const PatternID pid = patterns.createPattern();
        auto* pattern = patterns.getPattern(pid);
        pattern->type = PatternSource::Type::Midi;
        pattern->lengthBeats = 8.0;
        pattern->payload = MidiPayload{};
        std::get<MidiPayload>(pattern->payload).notes.push_back(MidiNote{69, 0.0, 8.0, 1.0f, 0.0f, unit});
        auto& playlist = tm->getPlaylistModel();
        ClipInstance clip;
        clip.patternId = pid;
        clip.sourceId = pid.value;
        clip.durationBeats = 8.0;
        playlist.addClip(playlist.createLane("Keys"), clip);
        GoldenAudio::prepareEngine(*engine, tm, cfg);
        engine->setUnitManager(&units);
        engine->setPatternPlaybackEngine(&tm->getPatternPlaybackEngine());
    }

    double exportAt(uint32_t rate) {
        AudioExporter exporter(*engine, *tm);
        AudioExporter::Config c;
        c.scope = AudioExporter::RenderScope::FullSong;
        c.endBeat = 8.0;
        c.sampleRate = rate;
        c.bitDepth = AudioExporter::BitDepth::Float_32;
        c.tailSeconds = 0.0;
        c.scheduleTimelinePatterns = true;
        AudioExporter::RenderedAudio out;
        if (!exporter.renderToBuffer(c, out).ok() || out.interleaved.empty()) { check(false, "export rendered"); return 0.0; }
        return measureHz(out.interleaved, out.numChannels, out.sampleRate);
    }
};
} // namespace

int main() {
    Session s;
    check(s.synth->toldRate == s.cfg.sampleRate, "an instrument is told the engine's rate when the engine is set up");
    check(s.tm->getUnitManager().sampleRate() == s.cfg.sampleRate, "and so are the ones added later");
    for (uint32_t rate : {48000u, 44100u, 96000u}) {
        const std::string at = " at " + std::to_string(rate) + " Hz";
        const double hz = s.exportAt(rate);
        std::printf("export%s: %.2f Hz (440 expected)\n", at.c_str(), hz);
        check(std::fabs(hz - 440.0) < 1.0, "an instrument plugin keeps its pitch in an export" + at);
        check(s.effect->renderedAtRate == rate, "an effect plugin is told the rate of an export" + at);
        check(s.synth->toldRate == s.cfg.sampleRate && s.effect->toldRate == s.cfg.sampleRate,
              "both are back at the engine's rate after an export" + at);
        check(s.synth->isActive() && s.effect->isActive(), "both are still on after an export" + at);
    }
    check(!s.synth->blockTooLong && !s.effect->blockTooLong, "no block is longer than a plugin was told to expect");

    // The audio device changes to another rate.
    s.engine->setSampleRate(96000);
    s.engine->setBufferConfig(1024, 2);
    check(s.synth->toldRate == 96000.0 && s.effect->toldRate == 96000.0, "a new device rate reaches every plugin");

    // The app itself: it feeds the engine graphs and never hands it the project, so nothing above reached its plugins. An
    // export and a device change have to say which project they mean.
    Session app;
    app.engine->setTrackManager(nullptr);
    const double hz = app.exportAt(44100);
    std::printf("export in the app at 44100 Hz: %.2f Hz (440 expected)\n", hz);
    check(std::fabs(hz - 440.0) < 1.0, "an instrument keeps its pitch in the app's own export");
    check(app.effect->renderedAtRate == 44100.0 && app.effect->toldRate == app.cfg.sampleRate, "so does an effect, and it is put back");
    app.engine->setSampleRate(96000);
    app.engine->preparePluginsOf(*app.tm);
    check(app.synth->toldRate == 96000.0 && app.effect->toldRate == 96000.0, "a new device rate reaches the app's plugins");
    check(app.effect->toldBlock == app.engine->getMaxBufferFrames(), "with the longest block the engine can send");

    if (g_failures) { std::printf("%d check(s) failed\n", g_failures); return 1; }
    std::printf("PluginSampleRateTest: all checks passed\n");
    return 0;
}

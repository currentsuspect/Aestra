// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// TrackBounceInstrumentTest
// One track bounced to a file, with an instrument that is not the built-in sampler. What it was already playing stays
// out of the file, and each block runs it once with that block's notes: it used to run twice, the first time on the
// notes of the block before.

#include "Core/AudioEngine.h"
#include "Core/AudioGraphBuilder.h"
#include "IO/MiniAudioDecoder.h"
#include "Models/PatternManager.h"
#include "Models/TrackManager.h"
#include "Models/UnitManager.h"
#include "Playback/PatternPlaybackEngine.h"
#include "Plugin/PluginHost.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <random>
#include <vector>

using namespace Aestra::Audio;

namespace {
int failures = 0;
void require(bool cond, const char* msg) {
    std::printf("[%s] %s\n", cond ? "PASS" : "FAIL", msg);
    if (!cond) ++failures; // go on: each line says something of its own
}

/// Holds a steady level while a key is down, and stops at once on All Sound Off. Counts what it is asked to do.
class SteadyInstrument : public IPluginInstance {
public:
    static constexpr float kLevel = 0.25f;
    uint64_t frames = 0;
    int notes = 0;
    bool down = false;

    void process(const float* const*, float** out, uint32_t, uint32_t outs, uint32_t n, const MidiBuffer* midi, MidiBuffer*) override {
        size_t next = 0;
        for (uint32_t i = 0; i < n; ++i) {
            for (; midi && next < midi->getEventCount() && midi->getEvent(next).sampleOffset <= i; ++next) {
                const uint8_t* d = midi->getEvent(next).data;
                const uint8_t kind = d[0] & 0xF0u;
                if (kind == 0x90 && d[2] > 0) { down = true; ++notes; }
                else if (kind == 0x80 || kind == 0x90) down = false;
                else if (kind == 0xB0 && (d[1] == 120 || d[1] == 123)) down = false;
            }
            for (uint32_t c = 0; c < outs; ++c) out[c][i] = down ? kLevel : 0.0f;
        }
        frames += n;
    }

    bool initialize(double, uint32_t) override { return true; }
    void shutdown() override {}
    void activate() override { m_active = true; }
    void deactivate() override { m_active = false; }
    bool isActive() const override { return m_active; }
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
    bool m_active = false;
};
} // namespace

int main() {
    constexpr uint32_t kRate = 48000;
    constexpr double kBeats = 2.0; // one second at 120 BPM: twelve blocks of the bounce

    auto tracks = std::make_shared<TrackManager>();
    tracks->setOutputSampleRate(kRate);
    tracks->getPlaylistModel().setBPM(120.0);
    tracks->getPlaylistModel().createLane("Keys");
    auto* channel = tracks->addChannelWithId("Keys", 42);
    auto& units = tracks->getUnitManager();
    const UnitID unit = units.createUnit("Steady", UnitGroup::Synth);
    auto keys = std::make_shared<SteadyInstrument>();
    keys->activate();
    units.attachPlugin(unit, "aestra.test.steady", keys);
    units.setUnitEnabled(unit, true);
    units.setUnitMixerChannel(unit, channel->getChannelId());

    MidiNote held; // from the start of beat 0.5 to beat 1.5: it lasts over several blocks
    held.pitch = 60;
    held.startBeat = 0.5;
    held.durationBeats = 1.0;
    held.velocity = 0.8f;
    held.unitId = unit;
    MidiPayload payload;
    payload.notes = {held};
    const PatternID pattern = tracks->getPatternManager().createMidiPattern("Held", kBeats, payload);

    AudioEngine engine;
    require(engine.initialize(), "the engine starts");
    engine.setSampleRate(kRate);
    engine.setBufferConfig(256, 2);
    engine.setTrackManager(tracks);
    engine.setBPM(120.0f);
    engine.setGraph(AudioGraphBuilder::buildFromTrackManager(*tracks));
    engine.setChannelSlotMap(tracks->getChannelSlotMapShared()); // as the app does: without it no track is rendered
    engine.setUnitManager(&units);
    engine.setPatternPlaybackEngine(&tracks->getPatternPlaybackEngine());

    const auto file = std::filesystem::temp_directory_path() / ("aestra_track_bounce_" + std::to_string(std::random_device{}()) + ".wav");
    const auto bounce = [&] {
        std::vector<float> audio;
        uint32_t rate = 0, width = 0;
        keys->frames = 0;
        keys->notes = 0;
        require(engine.bounceRangeToWav(0.0, kBeats, file.string(), 0), "the track bounces");
        require(decodeAudioFile(file.string(), audio, rate, width) && width == 2, "and the file opens");
        std::filesystem::remove(file);
        return audio;
    };
    // The loudest sample between two beats of the file, left side.
    const auto peak = [](const std::vector<float>& audio, double from, double to) {
        float most = 0.0f;
        for (size_t i = static_cast<size_t>(from * kRate / 2); i < static_cast<size_t>(to * kRate / 2) && i * 2 < audio.size(); ++i)
            most = std::max(most, std::fabs(audio[i * 2]));
        return most;
    };

    // On the timeline nothing is planned for this instrument, so all that could be heard is the key it was holding.
    engine.setPatternPlaybackMode(false, kBeats);
    keys->down = true;
    require(peak(bounce(), 0.0, kBeats) == 0.0f, "on the timeline, a key held before the bounce is not in the file");

    engine.setPatternPlaybackMode(true, kBeats);
    keys->down = true;
    tracks->getPatternPlaybackEngine().rewindScheduledInstances();
    tracks->getPatternPlaybackEngine().schedulePatternInstance(pattern, 0.0, 1);
    const auto audio = bounce();
    std::printf("before %f, held %f, after %f, notes %d, frames %llu of %zu\n", peak(audio, 0.0, 0.49), peak(audio, 0.6, 1.4),
                peak(audio, 1.6, kBeats), keys->notes, static_cast<unsigned long long>(keys->frames), audio.size() / 2);
    require(peak(audio, 0.0, 0.49) == 0.0f, "in the Arsenal, a key held before the bounce is not in the file");
    require(keys->notes == 1, "the pattern's note is struck once");
    require(keys->frames == audio.size() / 2, "the instrument runs once for each block");
    require(std::fabs(peak(audio, 0.6, 1.4) - SteadyInstrument::kLevel) < 0.001f, "the note is as loud as the instrument plays it");
    require(peak(audio, 1.6, kBeats) == 0.0f, "and it ends where it is drawn");

    // The track's own fader is in the file, as it is when the track is heard.
    channel->setVolume(0.5f);
    engine.setGraph(AudioGraphBuilder::buildFromTrackManager(*tracks));
    tracks->getPatternPlaybackEngine().rewindScheduledInstances();
    tracks->getPatternPlaybackEngine().schedulePatternInstance(pattern, 0.0, 1);
    const float half = peak(bounce(), 0.6, 1.4);
    std::printf("fader at a half: %f\n", half);
    require(std::fabs(half - SteadyInstrument::kLevel * 0.5f) < 0.001f, "the track's fader is in the file");
    return failures == 0 ? 0 : 1;
}

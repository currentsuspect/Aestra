// © 2027 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// TrackStateFollowsTrackTest: a track's mute, solo and trim stay with that track when another
// track is deleted or put back (AUD-04). The engine and the live parameter store are indexed by
// position, and a delete shifts every later track one place up.

#include "Commands/DeleteChannelCommand.h"
#include "Commands/DuplicateTrackCommand.h"
#include "Commands/SetMuteCommand.h"
#include "Commands/SetSoloCommand.h"
#include "Commands/SetTrimCommand.h"
#include "Commands/SetVolumeCommand.h"
#include "Core/AudioEngine.h"
#include "Core/PlaybackGraphController.h"
#include "Models/TrackManager.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace Aestra::Audio;

namespace {

constexpr uint32_t kSampleRate = 48000;
constexpr uint32_t kBlockSize = 256;
constexpr uint32_t kFrames = kSampleRate * 30;
constexpr float kLevelA = 0.05f;
constexpr float kLevelB = 0.10f;
constexpr float kLevelC = 0.20f;

int failures = 0;

void check(bool ok, const std::string& what) {
    std::cout << (ok ? "[PASS] " : "[FAIL] ") << what << "\n";
    if (!ok)
        ++failures;
}

// Three tracks, each holding its own constant level, played through the live engine with the
// app's wiring: commands go through the history, the command sink and the graph controller.
struct Session {
    std::shared_ptr<TrackManager> tm = std::make_shared<TrackManager>();
    AudioEngine engine;
    PlaybackGraphController graph;
    uint32_t a{0}, b{0}, c{0};
    float unity{0.0f}; // output level per unit of track level

    Session() {
        tm->setOutputSampleRate(kSampleRate);
        tm->getPlaylistModel().setBPM(120.0);
        a = addTrack("A", kLevelA);
        b = addTrack("B", kLevelB);
        c = addTrack("C", kLevelC);

        engine.setSampleRate(kSampleRate);
        engine.setBufferConfig(kBlockSize, 2);
        engine.setTrackManager(tm);
        engine.setSafetyLimiterEnabled(false);
        engine.setMetronomeEnabled(false);
        engine.initialize();
        tm->setCommandSink([this](const AudioQueueCommand& cmd) { return engine.commandQueue().push(cmd); });
        graph.setTrackManager(tm.get());
        graph.setAudioEngine(&engine);
        graph.drainIfDirty(kSampleRate);
        engine.setTransportPlaying(true);
        unity = outputLevel() / (kLevelA + kLevelB + kLevelC);
    }

    ~Session() {
        engine.setTransportPlaying(false);
        tm->setCommandSink(nullptr);
    }

    uint32_t addTrack(const std::string& name, float level) {
        auto* channel = tm->addChannel(name);
        auto buffer = std::make_shared<AudioBufferData>();
        buffer->sampleRate = kSampleRate;
        buffer->numChannels = 2;
        buffer->numFrames = kFrames;
        buffer->interleavedData.assign(static_cast<size_t>(kFrames) * 2, level);
        const auto path = std::filesystem::temp_directory_path() / ("aestra_track_state_" + name + ".wav");
        const auto source = tm->getSourceManager().createRecordedSource(path.string(), name, buffer);
        const double seconds = static_cast<double>(kFrames) / kSampleRate;
        AudioSlicePayload payload;
        payload.audioSourceId = source;
        payload.durationSeconds = seconds;
        payload.slices.push_back({0.0, seconds, 0.0, static_cast<double>(kFrames)});
        const auto lane = tm->getPlaylistModel().createLane(name);
        const auto pattern = tm->getPatternManager().createAudioPattern(name, seconds * 2.0, payload);
        tm->getPatternManager().setPatternMixerChannel(pattern, channel->getChannelId());
        tm->getPlaylistModel().addClipFromPattern(lane, pattern, 0.0, seconds * 2.0);
        return channel->getChannelId();
    }

    template <typename Command, typename... Args> void run(Args&&... args) {
        tm->getCommandHistory().pushAndExecute(std::make_shared<Command>(*tm, std::forward<Args>(args)...));
    }
    MixerChannel& channel(uint32_t id) { return *tm->getChannelById(id); }
    void undo() { tm->getCommandHistory().undo(); }

    // Peak of the last block once every gain ramp has settled.
    float outputLevel() {
        graph.drainIfDirty(kSampleRate); // the app does this once per frame
        std::vector<float> block(static_cast<size_t>(kBlockSize) * 2);
        for (int i = 0; i < 64; ++i) {
            std::fill(block.begin(), block.end(), 0.0f);
            engine.processBlock(block.data(), nullptr, kBlockSize, 0.0);
        }
        float peak = 0.0f;
        for (const float sample : block)
            peak = std::max(peak, std::abs(sample));
        return peak;
    }

    void expectHeard(float trackLevels, const std::string& what) {
        const float heard = outputLevel() / unity;
        check(std::abs(heard - trackLevels) < 0.002f,
              what + " (expected " + std::to_string(trackLevels) + ", heard " + std::to_string(heard) + ")");
    }
};

void muteStaysWithItsTrack() {
    Session s;
    check(s.unity > 0.1f, "the three tracks play");
    s.run<SetMuteCommand>(s.channel(s.b), true);
    s.expectHeard(kLevelA + kLevelC, "mute B: A and C play");
    s.run<DeleteChannelCommand>(s.a);
    s.outputLevel();
    check(!s.channel(s.c).isMuted(), "delete A: C is not muted in the mixer");
    // A's clip falls to nothing (its channel is gone), B is muted, so C alone is left, plus
    // whatever an orphaned clip plays straight to the master: measured below by muting C too.
    const float withC = s.outputLevel() / s.unity;
    s.run<SetMuteCommand>(s.channel(s.c), true);
    const float withoutC = s.outputLevel() / s.unity;
    check(std::abs((withC - withoutC) - kLevelC) < 0.002f,
          "delete A while B is muted: C is still heard (" + std::to_string(withC - withoutC) + ")");
    s.undo(); // unmute C
    s.undo(); // A is back
    s.expectHeard(kLevelA + kLevelC, "undo the delete: A and C play, B is still muted");
}

void unmuteAfterADeleteIsNotForgottenByUndo() {
    Session s;
    s.run<SetMuteCommand>(s.channel(s.b), true);
    s.outputLevel();
    auto deleteA = std::make_shared<DeleteChannelCommand>(*s.tm, s.a);
    deleteA->execute();
    s.outputLevel();
    s.channel(s.b).setMute(false);
    s.tm->requestAudioGraphRebuild(GraphDirtyReason::MixerStateChanged);
    s.outputLevel();
    deleteA->undo();
    s.expectHeard(kLevelA + kLevelB + kLevelC, "B unmuted while A was gone: all three play once A is back");
}

void soloStaysWithItsTrack() {
    Session s;
    s.run<SetSoloCommand>(s.channel(s.b), true);
    s.expectHeard(kLevelB, "solo B: only B plays");
    s.run<DeleteChannelCommand>(s.b);
    const float heard = s.outputLevel() / s.unity;
    check(heard > kLevelA + kLevelC - 0.002f,
          "delete the soloed track: the others play again (heard " + std::to_string(heard) + ")");
    s.undo();
    s.expectHeard(kLevelB, "undo the delete: B is back and soloed");
}

void trimStaysWithItsTrack() {
    Session s;
    const float cut = std::pow(10.0f, -12.0f / 20.0f);
    s.run<SetTrimCommand>(s.channel(s.b), -12.0f);
    s.run<SetVolumeCommand>(s.channel(s.b), 0.5f);
    s.expectHeard(kLevelA + kLevelB * 0.5f * cut + kLevelC, "trim B by -12 dB and halve its fader");

    s.run<DeleteChannelCommand>(s.a);
    const float withB = s.outputLevel() / s.unity;
    s.run<SetMuteCommand>(s.channel(s.b), true);
    const float withoutB = s.outputLevel() / s.unity;
    check(std::abs((withB - withoutB) - kLevelB * 0.5f * cut) < 0.002f,
          "delete A: B keeps its trim (" + std::to_string(withB - withoutB) + ")");
    s.undo();

    // What the mixer shows is read from the same store.
    float faderDb = 0.0f, pan = 0.0f, trimDb = 0.0f;
    const auto params = s.tm->getContinuousParams();
    params->read(s.tm->getChannelSlotMapRaw()->getSlotIndex(s.b), faderDb, pan, trimDb);
    check(std::abs(trimDb + 12.0f) < 0.01f && std::abs(faderDb + 6.02f) < 0.01f, "the mixer shows B's own trim and fader");
    params->read(s.tm->getChannelSlotMapRaw()->getSlotIndex(s.c), faderDb, pan, trimDb);
    check(std::abs(trimDb) < 0.01f && std::abs(faderDb) < 0.01f, "the mixer shows C's own trim and fader");

    s.undo(); // A is back
    s.undo(); // fader
    s.undo(); // trim
    s.expectHeard(kLevelA + kLevelB + kLevelC, "undo everything: all three play as they started");
}

void duplicateIsHeardWithItsTrim() {
    Session s;
    const float cut = std::pow(10.0f, -12.0f / 20.0f);
    s.run<SetTrimCommand>(s.channel(s.b), -12.0f);
    const auto laneB = s.tm->getPlaylistModel().getLaneId(1);
    s.tm->createTrack(laneB, "B", s.b);
    s.run<DuplicateTrackCommand>(laneB);
    s.expectHeard(kLevelA + 2.0f * kLevelB * cut + kLevelC, "duplicate B: the copy is trimmed like B");
}

} // namespace

int main() {
    muteStaysWithItsTrack();
    unmuteAfterADeleteIsNotForgottenByUndo();
    soloStaysWithItsTrack();
    trimStaysWithItsTrack();
    duplicateIsHeardWithItsTrim();
    std::cout << (failures == 0 ? "All passed\n" : std::to_string(failures) + " failed\n");
    return failures == 0 ? 0 : 1;
}

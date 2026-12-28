// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// StereoRecordingTest — a track that listens to a pair of inputs records both sides (FD-114, essentials item 3).
// Before, a track recorded one input, or every input summed to one: a stereo synth or a pair of mics lost its width.

#include "../Support/TestTempDirectory.h"
#include "Core/InputSelection.h"
#include "Core/MixerChannel.h"
#include "Models/ClipSource.h"
#include "Models/PatternSource.h"
#include "Models/TrackManager.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace Aestra::Audio;

namespace {

constexpr uint32_t kRate = 48000;
int g_failures = 0;

void check(bool ok, const std::string& label) {
    std::cout << (ok ? "  PASS " : "  FAIL ") << label << "\n";
    if (!ok) ++g_failures;
}

// Every input carries its own level, so a sample says which input it came from.
float level(int input) { return 0.1f * static_cast<float>(input + 1); }

std::shared_ptr<TrackManager> recorder(const std::filesystem::path& dir, int inputs, double ringSeconds = 5.0) {
    auto tm = std::make_shared<TrackManager>();
    tm->setOutputSampleRate(kRate);
    tm->getPlaylistModel().setBPM(120.0);
    tm->setInputChannelCount(inputs);
    tm->setMaxRecordingSeconds(ringSeconds);
    tm->setRecordingProjectPath((dir / "stereo.aes").string());
    return tm;
}

uint64_t arm(TrackManager& tm, int selection) {
    const auto lane = tm.getPlaylistModel().createLane("Keys");
    auto* ch = tm.addChannel("Keys");
    ch->setInputChannelIndex(selection);
    const uint64_t id = tm.createTrack(lane, "Keys", ch->getChannelId());
    tm.setTrackArmed(id, true);
    return id;
}

// Frame f of input i is level(i) with a ramp that says when it was played.
float played(int input, size_t f) { return level(input) + 0.05f * static_cast<float>(f % 1000) / 1000.0f; }

void feed(TrackManager& tm, size_t from, size_t frames, int inputs, bool slowly = false) {
    constexpr size_t kBlock = 512;
    std::vector<float> block(kBlock * static_cast<size_t>(inputs));
    for (size_t at = 0; at < frames; at += kBlock) {
        const size_t n = std::min(kBlock, frames - at);
        for (size_t f = 0; f < n; ++f)
            for (int i = 0; i < inputs; ++i) block[f * static_cast<size_t>(inputs) + static_cast<size_t>(i)] = played(i, from + at + f);
        tm.processInput(block.data(), static_cast<uint32_t>(n));
        if (slowly) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

std::vector<const AudioBufferData*> takes(TrackManager& tm, uint64_t trackId) {
    std::vector<const AudioBufferData*> out;
    for (const auto& laneId : tm.getTrack(trackId)->laneIds)
        for (const auto& clip : tm.getPlaylistModel().getLane(laneId)->clips) {
            const auto* p = tm.getPatternManager().getPattern(clip.patternId);
            const auto* audio = p ? std::get_if<AudioSlicePayload>(&p->payload) : nullptr;
            const auto* source = audio ? tm.getSourceManager().getSource(audio->audioSourceId) : nullptr;
            if (source && source->getRawBuffer()) out.push_back(source->getRawBuffer());
        }
    return out;
}

// Every frame, both sides: left is @p left's signal and right is @p right's, in order from the first frame.
bool holds(const AudioBufferData& b, size_t frames, int left, int right) {
    if (b.numChannels != 2 || b.numFrames != frames || b.interleavedData.size() != frames * 2) return false;
    for (size_t f = 0; f < frames; ++f)
        if (b.interleavedData[f * 2] != played(left, f) || b.interleavedData[f * 2 + 1] != played(right, f)) return false;
    return true;
}

const AudioBufferData* record(TrackManager& tm, uint64_t id, size_t frames, int inputs, bool slowly = false) {
    tm.record();
    tm.onTransportStateApplied(true, 0, kRate);
    feed(tm, 0, frames, inputs, slowly);
    tm.onTransportStateApplied(false, frames, kRate);
    const auto all = takes(tm, id);
    return all.size() == 1 ? all.front() : nullptr;
}

} // namespace

int main() {
    Aestra::Tests::ScopedTempDirectory dir{"StereoRecording"};
    constexpr size_t kFrames = 30011; // not a whole number of blocks

    std::cout << "[1] a pair keeps its left and right\n";
    {
        auto tm = recorder(dir.path(), 4);
        const auto* take = record(*tm, arm(*tm, InputSelection::stereoPair(0)), kFrames, 4);
        check(take && holds(*take, kFrames, 0, 1), "inputs 1+2: every frame, each side its own");
    }
    {
        auto tm = recorder(dir.path(), 4);
        const auto* take = record(*tm, arm(*tm, InputSelection::stereoPair(2)), kFrames, 4);
        check(take && holds(*take, kFrames, 2, 3), "inputs 3+4 of a four-input interface");
    }

    std::cout << "[2] the length on the timeline is the time played, not twice it\n";
    {
        auto tm = recorder(dir.path(), 2);
        const uint64_t id = arm(*tm, InputSelection::stereoPair(0));
        record(*tm, id, kRate, 2);
        const auto& clip = tm->getPlaylistModel().getLane(tm->getTrack(id)->laneIds.front())->clips.front();
        check(std::abs(clip.durationBeats - 2.0) < 1e-6, "one second at 120 is two beats");
    }

    std::cout << "[3] a take longer than the ring keeps both sides in step\n";
    {
        auto tm = recorder(dir.path(), 2, 1.0);
        const auto* take = record(*tm, arm(*tm, InputSelection::stereoPair(0)), kRate * 2, 2, true);
        check(take && holds(*take, kRate * 2, 0, 1), "two seconds through a one-second ring");
    }

    std::cout << "[4] one input still plays from both sides\n";
    {
        auto tm = recorder(dir.path(), 2);
        const auto* take = record(*tm, arm(*tm, 1), kFrames, 2);
        check(take && holds(*take, kFrames, 1, 1), "input 2, in the middle");
    }

    std::cout << "[5] a pair on an interface with one input records what is there\n";
    {
        auto tm = recorder(dir.path(), 1);
        const auto* take = record(*tm, arm(*tm, InputSelection::stereoPair(0)), kFrames, 1);
        check(take && holds(*take, kFrames, 0, 0), "the left input, on both sides");
    }

    std::cout << "[6] listening while playing: left to the left, right to the right\n";
    {
        auto tm = recorder(dir.path(), 2);
        auto* ch = tm->addChannel("Keys");
        ch->setInputChannelIndex(InputSelection::stereoPair(0));
        ch->setVolume(1.0f);
        ch->setMonitoringEnabled(true);
        tm->setInputChannelCount(2); // publishes the routes
        const float in[4] = {0.5f, -0.25f, 0.1f, 0.2f};
        float out[4] = {};
        tm->mixInputMonitoring(in, out, 2, 2);
        check(out[0] == 0.5f && out[1] == -0.25f && out[2] == 0.1f && out[3] == 0.2f, "each side is heard on its own side");
        const float broken[4] = {std::numeric_limits<float>::quiet_NaN(), 0.25f, 0.5f, std::numeric_limits<float>::infinity()};
        float clean[4] = {};
        tm->mixInputMonitoring(broken, clean, 2, 2);
        check(clean[0] == 0.0f && clean[1] == 0.25f && clean[2] == 0.5f && clean[3] == 0.0f, "a broken sample is silence, on its own side only");
        const float huge[2] = {std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
        check(InputSelection::read(huge, InputSelection::kAuto, 2).left == 0.0f, "nor do all inputs together ever make one");
        tm->setInputChannelCountOfStream(4); // the device came back with four inputs
        const float four[8] = {0.5f, -0.25f, 0.9f, 0.9f, 0.125f, -0.5f, 0.9f, 0.9f};
        float back[4] = {};
        tm->mixInputMonitoring(four, back, 2, 2);
        check(tm->getInputChannelCount() == 4 && back[0] == 0.5f && back[1] == -0.25f && back[2] == 0.125f && back[3] == -0.5f,
              "a device that comes back is still monitored, on the same inputs");
        tm->setInputChannelCount(18);
        std::vector<float> wide(18, 0.0f);
        wide[8] = 0.5f;
        tm->updateInputDiagnostics(wide.data(), 1);
        check(tm->getInputPeak(8) == 0.5f && tm->getInputPeak(9) == 0.0f, "inputs 9+10 have a meter too");
    }

    std::cout << "[7] a crash mid-take: the unfinished file is stereo and comes back stereo\n";
    {
        auto tm = recorder(dir.path(), 2);
        // The same file a crash leaves, written by the class that writes it.
        auto probe = recorder(dir.path(), 2);
        arm(*probe, InputSelection::stereoPair(0));
        probe->record();
        probe->onTransportStateApplied(true, 0, kRate);
        feed(*probe, 0, kFrames, 2);
        std::vector<TrackManager::UnfinishedRecording> found;
        for (int i = 0; i < 200; ++i) { // the disk writer runs on its own thread
            found = probe->listUnfinishedRecordings();
            if (!found.empty() && found.front().frames == static_cast<int64_t>(kFrames)) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        check(found.size() == 1 && found.front().frames == static_cast<int64_t>(kFrames) && found.front().channels == 2,
              "the unfinished file holds every frame, two channels");
        if (found.size() == 1) {
            const auto copy = found.front().partialPath + ".keep";
            std::filesystem::copy_file(found.front().partialPath, copy);
            probe->onTransportStateApplied(false, kFrames, kRate); // this session ends normally and cleans up its own
            std::filesystem::rename(copy, found.front().partialPath);
            check(tm->recoverUnfinishedRecording(found.front().partialPath), "it recovers");
            bool stereo = false;
            for (auto* t : tm->getTracks())
                for (const auto* take : takes(*tm, t->trackId)) stereo = stereo || holds(*take, kFrames, 0, 1);
            check(stereo, "with its left and right");
        }
    }

    std::cout << "[8] the saved number\n";
    check(InputSelection::fromSaved(InputSelection::stereoPair(6), -1) == InputSelection::stereoPair(6), "a pair loads as itself");
    check(InputSelection::stereoPair(0) < InputSelection::kAuto, "older versions, which clamp to Auto, open it on Auto");
    check(InputSelection::fromSaved(-1e100, -1) == InputSelection::kAuto, "a damaged number falls back to Auto");

    std::cout << (g_failures ? "FAILED\n" : "All stereo recording tests passed.\n");
    return g_failures ? 1 : 0;
}

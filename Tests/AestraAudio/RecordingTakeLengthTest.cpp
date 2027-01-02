// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// RecordingTakeLengthTest — "never lose a session": a take keeps every second
// the performer played, with the app's default settings.
//
// Regression: the capture buffer was a 15-second ring that overwrote its
// oldest audio, so a 40-second take came out as its last 15 seconds, placed
// 25 seconds late. Nothing warned the user.

#include "../Support/TestTempDirectory.h"
#include "AestraJSON.h"
#include "Core/MixerChannel.h"
#include "IO/MiniAudioDecoder.h"
#include "Models/RecordingTakeStream.h"
#include "Models/TrackManager.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#ifndef _WIN32
#include <sys/wait.h>
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

using namespace Aestra::Audio;

namespace {

constexpr uint32_t kSampleRate = 48000;
constexpr double kBpm = 120.0;

int g_failures = 0;

// This test binary's own path, for re-execing the crash stand-in child. /proc/self/exe does not exist
// on macOS (the nightly lane failed every run on it); dyld has the real API there.
#ifndef _WIN32  // only the crash stand-in sub-tests (themselves non-Windows) call this
std::string selfExePath() {
    char buf[4096];
#ifdef __APPLE__
    uint32_t size = sizeof(buf);
    return _NSGetExecutablePath(buf, &size) == 0 ? std::string(buf) : std::string();
#else
    const ssize_t n = ::readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n <= 0) return {};
    buf[n] = '\0';
    return std::string(buf);
#endif
}
#endif  // _WIN32

void check(bool condition, const std::string& label) {
    if (!condition) {
        std::cerr << "FAIL: " << label << "\n";
        ++g_failures;
    } else {
        std::cout << "  PASS: " << label << "\n";
    }
}

// Every recorder in this file writes takes under one temp project folder.
std::filesystem::path g_projectDir;

std::shared_ptr<TrackManager> makeRecorder() {
    auto tm = std::make_shared<TrackManager>();
    tm->setOutputSampleRate(static_cast<double>(kSampleRate));
    tm->getPlaylistModel().setBPM(kBpm);
    tm->setInputChannelCount(2);
    tm->setRecordingProjectPath(g_projectDir.string());
    // Deliberately no setMaxRecordingSeconds(): this test is about the app's
    // defaults, and nothing in Source/ sets a limit.
    return tm;
}

/** Feed @p seconds of a sine at audio-block size. Every half second of audio
 *  the take stream is drained, standing in for the app's 50 ms drain thread
 *  (the test runs far faster than real time, so the thread alone could not
 *  keep up with it). */
void feedInput(TrackManager& tm, double seconds) {
    const uint32_t frames = static_cast<uint32_t>(seconds * kSampleRate);
    const uint32_t channels = std::max(1u, static_cast<uint32_t>(tm.getInputChannelCount()));
    std::vector<float> input(static_cast<size_t>(frames) * channels);
    for (size_t i = 0; i < input.size(); ++i) {
        input[i] = 0.25f * std::sin(2.0 * 3.14159265 * 440.0 * static_cast<double>(i / channels) / kSampleRate);
    }
    constexpr uint32_t kBlock = 512;
    constexpr size_t kDrainEvery = kSampleRate / 2;
    size_t sinceDrain = 0;
    for (size_t off = 0; off < frames; off += kBlock) {
        const size_t n = std::min<size_t>(kBlock, frames - off);
        tm.processInput(input.data() + off * channels, static_cast<uint32_t>(n));
        sinceDrain += n;
        if (sinceDrain >= kDrainEvery) {
            tm.drainRecordingCaptures();
            sinceDrain = 0;
        }
    }
}

/** Create a lane, a channel, a Track owning the lane and routing to the
 *  channel, and arm the Track (FD-14: the Track's arm is authoritative).
 *  Mirrors the app: a track is born with one lane. */
uint64_t armTrack(TrackManager& tm, const std::string& channelName, int inputIndex) {
    const PlaylistLaneID laneId = tm.getPlaylistModel().createLane(channelName);
    MixerChannel* ch = tm.addChannel(channelName);
    if (!ch) {
        return 0;
    }
    ch->setInputChannelIndex(inputIndex);
    const uint64_t trackId = tm.createTrack(laneId, channelName, ch->getChannelId());
    if (trackId != 0) {
        tm.setTrackArmed(trackId, true);
    }
    return trackId;
}

/** The lane holding a recorded take clip, or an invalid id. */
PlaylistLaneID takeLaneOf(TrackManager& tm, uint64_t trackId) {
    auto* track = tm.getTrack(trackId);
    if (!track) {
        return {};
    }
    for (const auto& laneId : track->laneIds) {
        auto* lane = tm.getPlaylistModel().getLane(laneId);
        if (lane && !lane->clips.empty()) {
            return laneId;
        }
    }
    return {};
}

void startTake(TrackManager& tm) {
    tm.onTransportStateApplied(true, 0, static_cast<double>(kSampleRate));
}

void stopTake(TrackManager& tm, double seconds) {
    tm.onTransportStateApplied(false, static_cast<uint64_t>(seconds * kSampleRate), static_cast<double>(kSampleRate));
}

void recordTake(TrackManager& tm, double seconds) {
    startTake(tm);
    feedInput(tm, seconds);
    stopTake(tm, seconds);
}

std::vector<std::filesystem::path> filesWithExtension(const std::filesystem::path& dir, const std::string& ext) {
    std::vector<std::filesystem::path> out;
    std::error_code ec;
    for (const auto& e : std::filesystem::recursive_directory_iterator(dir, ec)) {
        if (e.is_regular_file() && e.path().extension() == ext) {
            out.push_back(e.path());
        }
    }
    return out;
}

size_t laneCount(TrackManager& tm) {
    return tm.getPlaylistModel().getLaneIDs().size();
}

void testLongTakeKeepsEverySecond() {
    std::cout << "[1] a 40 s take keeps all 40 s at its true start\n";
    auto tm = makeRecorder();
    const uint64_t trackId = armTrack(*tm, "Vocal", 0);
    check(trackId != 0, "track created and armed");
    if (trackId == 0) {
        return;
    }
    constexpr double kTakeSeconds = 40.0;
    tm->record();
    recordTake(*tm, kTakeSeconds);

    auto* lane = tm->getPlaylistModel().getLane(takeLaneOf(*tm, trackId));
    check(lane != nullptr && !lane->clips.empty(), "the take landed on a lane");
    if (!lane || lane->clips.empty()) {
        return;
    }
    const auto& clip = lane->clips.front();
    check(clip.name == "Take 1", "a recording is called Take 1, not by its file name (got " + clip.name + ")");
    const double clipSeconds = clip.durationBeats * 60.0 / kBpm;
    check(std::abs(clipSeconds - kTakeSeconds) < 0.05, "clip is 40 s long (got " + std::to_string(clipSeconds) + " s)");
    check(clip.startBeat < 0.05,
          "clip starts where the take started (got beat " + std::to_string(clip.startBeat) + ")");

    auto* pattern = tm->getPatternManager().getPattern(clip.patternId);
    const auto& payload = std::get<AudioSlicePayload>(pattern->payload);
    const auto* source = tm->getSourceManager().getSource(payload.audioSourceId);
    check(source != nullptr, "take has a source file");
    if (source) {
        const uint64_t expectedFrames = static_cast<uint64_t>(kTakeSeconds * kSampleRate);
        check(source->getNumFrames() == expectedFrames, "take file holds every frame (" +
                                                            std::to_string(source->getNumFrames()) + " of " +
                                                            std::to_string(expectedFrames) + ")");
    }
}

void testFinishedTakeLeavesNoPartialFile(const std::filesystem::path& home) {
    std::cout << "[2] a finished take leaves a .wav and no .partial behind\n";
    auto tm = makeRecorder();
    armTrack(*tm, "Vocal", 0);
    const size_t partialsBefore = filesWithExtension(home, RecordingTakeStream::kPartialExtension).size();
    tm->record();
    recordTake(*tm, 3.0);
    check(filesWithExtension(home, RecordingTakeStream::kPartialExtension).size() == partialsBefore,
          "no .partial file remains after stop");
}

void testCrashMidTakeKeepsAudioOnDisk(const std::filesystem::path& home) {
    std::cout << "[3] a take that never stops (crash) is on disk up to the last drain\n";
    for (const auto& p : filesWithExtension(home, RecordingTakeStream::kPartialExtension)) {
        std::filesystem::remove(p);
    }
    constexpr double kSeconds = 20.0;
    {
        auto tm = makeRecorder();
        armTrack(*tm, "Vocal", 0);
        tm->record();
        startTake(*tm);
        feedInput(*tm, kSeconds);
        tm->drainRecordingCaptures();
        // No stop: the TrackManager simply goes away, as in a crash.
    }
    { auto relaunched = makeRecorder(); } // the next session starts before anyone recovers the take
    const auto partials = filesWithExtension(home, RecordingTakeStream::kPartialExtension);
    check(partials.size() == 1, "exactly one .partial take is on disk (got " + std::to_string(partials.size()) + ")");
    if (partials.size() != 1) {
        return;
    }
    const int64_t frames = RecordingTakeStream::readPartialFrameCount(partials.front().string());
    const auto expected = static_cast<int64_t>(kSeconds * kSampleRate);
    check(frames == expected,
          "its header says all 20 s (" + std::to_string(frames) + " of " + std::to_string(expected) + " frames)");
    const auto bytes = std::filesystem::file_size(partials.front());
    check(bytes == 44u + static_cast<uintmax_t>(expected) * sizeof(float), "the file holds every frame's bytes");
}

/** What the performer played is what lands on disk and what plays back. A take
 *  with a DC offset and a hot peak (over the old 0.85 conditioning ceiling) must
 *  come out sample-for-sample identical, at unity clip gain: no DC removal, no
 *  peak scaling baked into the file, no auto playback gain. */
void testTakeIsTransparent() {
    std::cout << "[4] a take is stored untouched and plays back at unity\n";
    auto tm = makeRecorder();
    const uint64_t trackId = armTrack(*tm, "Vocal", 0);
    if (trackId == 0) {
        check(false, "track created and armed");
        return;
    }
    constexpr double kSeconds = 2.0;
    const uint32_t frames = static_cast<uint32_t>(kSeconds * kSampleRate);
    const uint32_t channels = std::max(1u, static_cast<uint32_t>(tm->getInputChannelCount()));
    std::vector<float> input(static_cast<size_t>(frames) * channels);
    std::vector<float> played(frames);
    for (uint32_t f = 0; f < frames; ++f) {
        // DC +0.05, sine 0.9: still 0.9 after DC removal, above the old 0.85 ceiling.
        const float v = 0.05f + 0.9f * std::sin(2.0 * 3.14159265 * 440.0 * static_cast<double>(f) / kSampleRate);
        played[f] = v;
        for (uint32_t c = 0; c < channels; ++c) {
            input[static_cast<size_t>(f) * channels + c] = v;
        }
    }
    tm->record();
    startTake(*tm);
    constexpr uint32_t kBlock = 512;
    size_t sinceDrain = 0;
    for (uint32_t off = 0; off < frames; off += kBlock) {
        const uint32_t n = std::min<uint32_t>(kBlock, frames - off);
        tm->processInput(input.data() + static_cast<size_t>(off) * channels, n);
        sinceDrain += n;
        if (sinceDrain >= kSampleRate / 2) {
            tm->drainRecordingCaptures();
            sinceDrain = 0;
        }
    }
    stopTake(*tm, kSeconds);

    auto* lane = tm->getPlaylistModel().getLane(takeLaneOf(*tm, trackId));
    check(lane != nullptr && !lane->clips.empty(), "the take landed on a lane");
    if (!lane || lane->clips.empty()) {
        return;
    }
    const auto& clip = lane->clips.front();
    check(clip.edits.gainLinear == 1.0f,
          "clip plays at unity gain (got " + std::to_string(clip.edits.gainLinear) + ")");

    auto* pattern = tm->getPatternManager().getPattern(clip.patternId);
    const auto& payload = std::get<AudioSlicePayload>(pattern->payload);
    const auto* source = tm->getSourceManager().getSource(payload.audioSourceId);
    check(source != nullptr && source->getBuffer() != nullptr, "take has a source buffer");
    if (!source || !source->getBuffer()) {
        return;
    }
    const auto buffer = source->getBuffer();
    float maxDiff = 0.0f;
    const size_t n = std::min<size_t>(buffer->numFrames, played.size());
    for (size_t i = 0; i < n; ++i) {
        maxDiff = std::max(maxDiff, std::abs(buffer->sampleAt(i * 2) - played[i]));
    }
    check(buffer->numFrames == frames, "take holds every frame");
    check(maxDiff == 0.0f, "stored samples equal the input exactly (max diff " + std::to_string(maxDiff) + ")");
}

void clearPartials(const std::filesystem::path& home) {
    for (const auto& p : filesWithExtension(home, RecordingTakeStream::kPartialExtension)) {
        std::filesystem::remove(p);
    }
}

/** Start a take, feed it, drain it, and leave without stopping — the on-disk
 *  state a crash leaves behind. */
void abandonTake(TrackManager& tm, double seconds) {
    tm.record();
    startTake(tm);
    feedInput(tm, seconds);
    tm.drainRecordingCaptures();
}

#ifndef _WIN32
/** Child-process crash driver (--crash-after-record): records DC, drains, then
 *  _Exit()s so no destructors run — the kill -9 case. Never returns. */
[[noreturn]] void crashAfterRecord(const std::filesystem::path& projectDir, double seconds) {
    g_projectDir = projectDir;
    auto tm = makeRecorder();
    if (armTrack(*tm, "Vocal", 0) == 0) {
        std::_Exit(3);
    }
    tm->record();
    startTake(*tm);
    const uint32_t frames = static_cast<uint32_t>(seconds * kSampleRate);
    const uint32_t channels = std::max(1u, static_cast<uint32_t>(tm->getInputChannelCount()));
    std::vector<float> input(static_cast<size_t>(frames) * channels, 0.5f);
    constexpr uint32_t kBlock = 512;
    size_t sinceDrain = 0;
    for (uint32_t off = 0; off < frames; off += kBlock) {
        const uint32_t n = std::min<uint32_t>(kBlock, frames - off);
        tm->processInput(input.data() + static_cast<size_t>(off) * channels, n);
        sinceDrain += n;
        if (sinceDrain >= kSampleRate / 2) {
            tm->drainRecordingCaptures();
            sinceDrain = 0;
        }
    }
    tm->drainRecordingCaptures();
    std::_Exit(7);
}
#endif

void testUnfinishedTakeIsListedAndRecovered(const std::filesystem::path& home) {
    std::cout << "[5] an unfinished take is listed and recovers onto its track\n";
    clearPartials(home);
    uint32_t channelId = 0;
    {
        auto tm = makeRecorder();
        const uint64_t trackId = armTrack(*tm, "Vocal", 0);
        check(trackId != 0, "track created and armed");
        if (trackId == 0) {
            return;
        }
        channelId = tm->getTrack(trackId)->channelId;
        abandonTake(*tm, 3.0);
    }

    auto tm = makeRecorder();
    const uint64_t trackId = armTrack(*tm, "Vocal", 0);
    check(trackId != 0, "relaunch track created and armed");
    if (trackId == 0) {
        return;
    }
    tm->setPosition(6.0);

    const auto listed = tm->listUnfinishedRecordings();
    check(listed.size() == 1, "exactly one unfinished recording is listed (got " + std::to_string(listed.size()) + ")");
    if (listed.size() != 1) {
        return;
    }
    const auto& rec = listed.front();
    check(rec.frames == static_cast<int64_t>(3.0 * kSampleRate), "listed length is the drained 3 s");
    check(rec.hasChannelId && rec.channelId == channelId, "listed take carries its recording channel");
    check(std::abs(rec.sampleRate - static_cast<double>(kSampleRate)) < 0.5, "listed take carries its sample rate");

    check(tm->recoverUnfinishedRecording(rec.partialPath), "recovery succeeds");
    check(!std::filesystem::exists(rec.partialPath), "the .partial is consumed by recovery");
    check(std::filesystem::exists(rec.finalPath), "the recovered .wav exists");
    check(tm->listUnfinishedRecordings().empty(), "nothing unfinished remains listed");

    auto* lane = tm->getPlaylistModel().getLane(takeLaneOf(*tm, trackId));
    check(lane != nullptr && !lane->clips.empty(), "the recovered take landed on the track lane");
    if (!lane || lane->clips.empty()) {
        return;
    }
    const auto& clip = lane->clips.front();
    check(std::abs(clip.startBeat - 12.0) < 0.01, "recovered clip starts at the playhead (12 beats at 6 s/120 bpm)");
    check(std::abs(clip.durationBeats - 6.0) < 0.01, "recovered clip is 3 s long");
    auto* pattern = tm->getPatternManager().getPattern(clip.patternId);
    check(pattern != nullptr, "recovered clip has a pattern");
    if (!pattern) {
        return;
    }
    const auto& payload = std::get<AudioSlicePayload>(pattern->payload);
    const auto* source = tm->getSourceManager().getSource(payload.audioSourceId);
    check(source != nullptr && source->getNumFrames() == static_cast<uint64_t>(3.0 * kSampleRate),
          "recovered source holds every drained frame");
}

void testZeroFramePartialIsNotListedAndDiscardIsGuarded(const std::filesystem::path& home) {
    std::cout << "[6] a zero-frame partial is not offered, and discard only deletes listed takes\n";
    clearPartials(home);
    auto tm = makeRecorder();
    const std::filesystem::path root = home / "Recordings";
    std::filesystem::create_directories(root);
    const std::string emptyPartial = (root / "track_1_take_20000101_000000_000_0.wav.partial").string();
    { RecordingTakeStream stream(emptyPartial, kSampleRate); }
    check(std::filesystem::exists(emptyPartial), "zero-frame partial was written");
    check(tm->listUnfinishedRecordings().empty(), "zero-frame partial is not listed");
    check(!tm->discardUnfinishedRecording(emptyPartial), "an unlisted partial cannot be discarded through the guard");
    check(std::filesystem::exists(emptyPartial), "the guarded discard left the file alone");

    {
        auto abandoning = makeRecorder();
        const uint64_t trackId = armTrack(*abandoning, "Vocal", 0);
        check(trackId != 0, "track created and armed");
        if (trackId == 0) {
            return;
        }
        abandonTake(*abandoning, 1.0);
    }
    const auto listed = tm->listUnfinishedRecordings();
    check(listed.size() == 1, "the real unfinished take is listed");
    if (listed.size() != 1) {
        return;
    }
    check(tm->discardUnfinishedRecording(listed.front().partialPath), "discard removes the listed take");
    check(!std::filesystem::exists(listed.front().partialPath), "discarded partial is gone");
    check(std::filesystem::exists(emptyPartial), "discard leaves other files alone");
}

void testRecoveryWithoutMatchingTrackCreatesOne(const std::filesystem::path& home) {
    std::cout << "[7] a take from another session recovers onto a new track\n";
    clearPartials(home);
    {
        auto tm = makeRecorder();
        const uint64_t trackId = armTrack(*tm, "Vocal", 0);
        check(trackId != 0, "track created and armed");
        if (trackId == 0) {
            return;
        }
        abandonTake(*tm, 2.0);
    }

    auto tm = makeRecorder();
    const auto listed = tm->listUnfinishedRecordings();
    check(listed.size() == 1, "the foreign take is still listed");
    if (listed.size() != 1) {
        return;
    }
    check(tm->recoverUnfinishedRecording(listed.front().partialPath), "recovery succeeds without a matching track");
    check(tm->getTracks().size() == 1, "a recovery track was created");
    if (tm->getTracks().empty()) {
        return;
    }
    check(takeLaneOf(*tm, tm->getTracks().front()->trackId).isValid(), "the recovered take landed on the new track");
    check(tm->listUnfinishedRecordings().empty(), "nothing unfinished remains listed");
}

void testTwoUnfinishedTakesRecoverIndependently(const std::filesystem::path& home) {
    std::cout << "[8] two unfinished takes recover independently\n";
    clearPartials(home);
    for (double seconds : {2.0, 1.0}) {
        auto tm = makeRecorder();
        const uint64_t trackId = armTrack(*tm, "Vocal", 0);
        check(trackId != 0, "track created and armed");
        if (trackId == 0) {
            return;
        }
        abandonTake(*tm, seconds);
    }

    auto tm = makeRecorder();
    const auto listed = tm->listUnfinishedRecordings();
    check(listed.size() == 2, "both unfinished takes are listed (got " + std::to_string(listed.size()) + ")");
    if (listed.size() != 2) {
        return;
    }
    check(tm->recoverUnfinishedRecording(listed.front().partialPath), "first recovery succeeds");
    const auto remaining = tm->listUnfinishedRecordings();
    check(remaining.size() == 1 && remaining.front().partialPath == listed.back().partialPath,
          "the other take is untouched");
    check(std::filesystem::exists(listed.back().partialPath), "the other partial is still on disk");
}

#ifndef _WIN32
void testKillNineTakeIsRecoverable(const std::filesystem::path& home) {
    std::cout << "[9] a kill -9 mid-take is listed and recovered sample-exact\n";
    clearPartials(home);
    const std::string exe = selfExePath();
    check(!exe.empty(), "self executable resolved");
    if (exe.empty()) {
        return;
    }
    const std::string cmd = "\"" + exe + "\" --crash-after-record \"" + home.string() + "\" 2";
    const int rc = std::system(cmd.c_str());
    check(WIFEXITED(rc) && WEXITSTATUS(rc) == 7, "child died without destructors (kill -9 stand-in)");

    auto tm = makeRecorder();
    const auto listed = tm->listUnfinishedRecordings();
    check(listed.size() == 1, "the killed take is listed (got " + std::to_string(listed.size()) + ")");
    if (listed.size() != 1) {
        return;
    }
    check(listed.front().frames == static_cast<int64_t>(2.0 * kSampleRate),
          "the killed take holds every drained frame");

    const uint64_t trackId = armTrack(*tm, "Vocal", 0);
    check(trackId != 0, "relaunch track created and armed");
    if (trackId == 0) {
        return;
    }
    check(tm->recoverUnfinishedRecording(listed.front().partialPath), "kill -9 recovery succeeds");

    auto* lane = tm->getPlaylistModel().getLane(takeLaneOf(*tm, trackId));
    check(lane != nullptr && !lane->clips.empty(), "the killed take landed on the track lane");
    if (!lane || lane->clips.empty()) {
        return;
    }
    auto* pattern = tm->getPatternManager().getPattern(lane->clips.front().patternId);
    check(pattern != nullptr, "killed take has a pattern");
    if (!pattern) {
        return;
    }
    const auto& payload = std::get<AudioSlicePayload>(pattern->payload);
    const auto* source = tm->getSourceManager().getSource(payload.audioSourceId);
    check(source != nullptr && source->getBuffer() != nullptr, "killed take has a source buffer");
    if (!source || !source->getBuffer()) {
        return;
    }
    const auto buffer = source->getBuffer();
    check(buffer->numFrames == static_cast<uint64_t>(2.0 * kSampleRate), "recovered take holds every frame");
    const size_t probes[] = {0, buffer->numFrames / 2, buffer->numFrames - 1};
    bool dcExact = true;
    for (const size_t at : probes) {
        dcExact = dcExact && std::abs(buffer->sampleAt(static_cast<uint32_t>(at * 2)) - 0.5f) < 1e-6f;
    }
    check(dcExact, "recovered samples are the played DC exactly");
}
#endif

/** AUD-17: a take longer than Aestra can open was saved, and then the song could never load it. The real length is 2 GB,
 *  so a short one stands in for it. */
void testTakeEndsAtTheLongestAestraOpens() {
    std::cout << "[longest] a take ends at the longest length Aestra can open again\n";
    constexpr uint64_t kLongest = 2 * kSampleRate;
    auto tm = makeRecorder();
    tm->setLongestTakeFrames(kLongest);
    const uint64_t mono = armTrack(*tm, "Vocal", 0);
    const uint64_t pair = armTrack(*tm, "Keys", InputSelection::stereoPair(0));
    check(tm->recordingFrames() == 0, "nothing is recording yet");
    tm->record();
    startTake(*tm);
    feedInput(*tm, 1.0);
    check(tm->recordingFrames() == kSampleRate, "the take's length can be followed while it records");
    feedInput(*tm, 2.0); // the app is late to stop it: nothing past the end may be kept
    tm->record();        // what the app does at the end
    check(tm->recordingFrames() == 0 && !tm->isRecording(), "the take is over");
    for (const uint64_t trackId : {mono, pair}) {
        const auto* lane = tm->getPlaylistModel().getLane(takeLaneOf(*tm, trackId));
        check(lane != nullptr && lane->clips.size() == 1, "the take is on its track");
        if (!lane || lane->clips.empty()) continue;
        const auto* pattern = tm->getPatternManager().getPattern(lane->clips.front().patternId);
        const auto* source = pattern ? tm->getSourceManager().getSource(std::get<AudioSlicePayload>(pattern->payload).audioSourceId) : nullptr;
        check(source && source->getNumFrames() == kLongest, "it holds everything up to the end and nothing past it");
        std::vector<float> opened;
        uint32_t rate = 0, channels = 0;
        check(source && decodeAudioFile(source->getFilePath(), opened, rate, channels) &&
                  opened.size() == kLongest * channels && channels * kLongestTakeFrames == kMaxWavSamples,
              "the file opens again, and a full-length one holds as many samples as the reader takes");
    }
}

void testWarningsBeforeTheEnd() {
    std::cout << "[longest] what is said as a take nears its end\n";
    using Say = TakeLengthWatch::Say;
    TakeLengthWatch watch;
    const double rate = kSampleRate;
    const auto at = [&](double secondsLeft) {
        return watch.update(kLongestTakeFrames - static_cast<uint64_t>(secondsLeft * rate), kLongestTakeFrames, rate);
    };
    check(watch.update(1, kLongestTakeFrames, rate) == Say::Nothing && at(301) == Say::Nothing, "nothing for 81 minutes");
    check(at(299) == Say::FiveMinutesLeft && at(298) == Say::Nothing, "a warning five minutes before, once");
    check(at(59) == Say::OneMinuteLeft && at(58) == Say::Nothing, "another one minute before, once");
    check(at(0) == Say::Stop && at(0) == Say::Nothing, "then it stops, once");
    check(watch.update(0, kLongestTakeFrames, rate) == Say::Nothing && at(299) == Say::FiveMinutesLeft,
          "the next take is warned about again");
    check(at(-5) == Say::Stop, "a late look still stops it");
}

} // namespace

/** The recovery card's waveform (13 Dec 2026): a partial take's shape is read in chunks, the loud part lands in its bin,
 *  and a header that claims more than was written (a crash mid-block) gives the shape of what is there. */
void testPartialTakeShapeForTheRecoveryCard(const std::filesystem::path& home) {
    std::cout << "[shape] a partial take's waveform for the recovery card\n";
    const auto path = (home / "shape-test.wav.partial").string();
    constexpr uint32_t rate = 48000;
    constexpr uint32_t frames = 48000;  // one second: quiet, then a loud last quarter
    std::vector<float> samples(frames, 0.01f);
    for (uint32_t i = frames * 3 / 4; i < frames; ++i) samples[i] = (i % 2) ? 0.8f : -0.8f;
    {
        std::ofstream out(path, std::ios::binary);
        const uint32_t dataBytes = frames * sizeof(float);
        const auto u32 = [&out](uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
        const auto u16 = [&out](uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
        out.write("RIFF", 4); u32(36 + dataBytes); out.write("WAVEfmt ", 8); u32(16); u16(3); u16(1); u32(rate);
        u32(rate * 4); u16(4); u16(32); out.write("data", 4); u32(dataBytes);
        out.write(reinterpret_cast<const char*>(samples.data()), static_cast<std::streamsize>(dataBytes));
    }
    const auto peaks = RecordingTakeStream::readPartialPeaks(path, 8);
    check(peaks.size() == 8, "eight peaks for eight bins");
    if (peaks.size() == 8) {
        check(peaks[0] < 0.05f && peaks[5] < 0.05f, "the quiet part is quiet in the shape");
        check(peaks[6] > 0.7f && peaks[7] > 0.7f, "the loud last quarter is loud in the shape");
    }
    // A crash mid-block: the header claims a second, only half was written. The shape is what is there, no garbage.
    std::filesystem::resize_file(path, 44 + frames / 2 * sizeof(float));
    const auto cut = RecordingTakeStream::readPartialPeaks(path, 8);
    check(cut.size() == 8 && cut[7] == 0.0f && cut[0] < 0.05f, "a short file gives the shape of what was written");
    // Bin 3's samples all come from the final short read (the first read stops at frame 16384), so this
    // fails if the tail of a cut file is dropped while the first full read still fills bin 0.
    check(cut.size() == 8 && std::abs(cut[3] - 0.01f) < 1e-6f, "the final short read keeps its samples");
    // A mono PCM16 WAV can carry the same chunk tags by name, but it is not a take this recorder wrote:
    // reading it four bytes at a time as float would draw noise and call it a waveform.
    const auto pcmPath = (home / "pcm.wav.partial").string();
    {
        std::ofstream out(pcmPath, std::ios::binary);
        const uint32_t dataBytes = frames * 2;
        const auto u32 = [&out](uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
        const auto u16 = [&out](uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
        const std::vector<int16_t> samples(frames, 12000);
        out.write("RIFF", 4); u32(36 + dataBytes); out.write("WAVEfmt ", 8); u32(16); u16(1); u16(1); u32(rate);
        u32(rate * 2); u16(2); u16(16); out.write("data", 4); u32(dataBytes);
        out.write(reinterpret_cast<const char*>(samples.data()), static_cast<std::streamsize>(dataBytes));
    }
    check(RecordingTakeStream::readPartialFrameCount(pcmPath) == -1, "a PCM16 file is not a partial take");
    check(RecordingTakeStream::readPartialSampleRate(pcmPath) == 0, "a PCM16 file has no take sample rate");
    check(RecordingTakeStream::readPartialPeaks(pcmPath, 8).empty(), "a PCM16 file gets no waveform");
    std::filesystem::remove(pcmPath);
    check(RecordingTakeStream::readPartialPeaks((home / "not-a-take.txt").string(), 8).empty(), "not a take: no shape");
    std::filesystem::remove(path);
}

int main(int argc, char** argv) {
#ifndef _WIN32
    if (argc == 4 && std::strcmp(argv[1], "--crash-after-record") == 0) {
        crashAfterRecord(argv[2], std::atof(argv[3]));
    }
#else
    (void)argc;
    (void)argv;
#endif
    // Takes go to <project>/Recordings; keep the project in a temp dir.
    Aestra::Tests::ScopedTempDirectory home("recording-take-length");
    g_projectDir = home.path();

    testLongTakeKeepsEverySecond();
    testFinishedTakeLeavesNoPartialFile(home.path());
    testCrashMidTakeKeepsAudioOnDisk(home.path());
    testTakeIsTransparent();
    testUnfinishedTakeIsListedAndRecovered(home.path());
    testZeroFramePartialIsNotListedAndDiscardIsGuarded(home.path());
    testRecoveryWithoutMatchingTrackCreatesOne(home.path());
    testTwoUnfinishedTakesRecoverIndependently(home.path());
    testPartialTakeShapeForTheRecoveryCard(home.path());
    testTakeEndsAtTheLongestAestraOpens();
    testWarningsBeforeTheEnd();
#ifndef _WIN32
    testKillNineTakeIsRecoverable(home.path());
#endif

    if (g_failures > 0) {
        std::cerr << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "All recording take-length checks passed\n";
    return 0;
}

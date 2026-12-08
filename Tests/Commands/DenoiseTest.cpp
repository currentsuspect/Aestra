// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// SPEC-030 Denoise (FD-105): the undoable command, and the processor that runs the helper.
//
// The processor is driven two ways: a fake helper script (copies its input to the output, shortened by 1440 samples
// the way deep-filter -D shortens it) so every path is reachable anywhere, and the real deep-filter when
// $AESTRA_DEEPFILTER_PATH names one (CI fetches the pinned asset; otherwise those checks print SKIP).

#include "AestraJSON.h"
#include "Commands/CommandRegistry.h"
#include "Commands/MuseService.h"
#include "Commands/RenderAudioClipCommand.h"
#include "Denoise/DenoiseProcessor.h"
#include "Models/ClipRenderService.h"
#include "Models/TrackManager.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <random>
#include <string>
#include <vector>

#ifndef _WIN32
#include <sys/resource.h>
#include <sys/stat.h>
#endif

using namespace Aestra::Audio;
namespace fs = std::filesystem;

namespace {

int g_failures = 0;
void require(bool condition, const std::string& what) {
    if (!condition) {
        std::printf("  FAIL: %s\n", what.c_str());
        ++g_failures;
    } else {
        std::printf("  ok: %s\n", what.c_str());
    }
}

std::string readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

std::shared_ptr<AudioBufferData> makeBuffer(uint64_t frames, uint32_t channels, uint32_t rate, float value) {
    auto b = std::make_shared<AudioBufferData>();
    b->sampleRate = rate;
    b->numChannels = channels;
    b->numFrames = frames;
    b->interleavedData.assign(static_cast<size_t>(frames) * channels, value);
    return b;
}

struct Fixture {
    std::shared_ptr<TrackManager> tm;
    ClipInstanceID clipId;
    std::string sourcePath;
};

Fixture makeClipFixture(const std::string& dir, std::shared_ptr<AudioBufferData> buffer) {
    Fixture fx;
    fx.tm = std::make_shared<TrackManager>();
    fx.tm->setRecordingProjectPath(dir);
    fx.sourcePath = dir + "/source.wav";
    ClipRenderService::writeFloatWav(fx.sourcePath, *buffer); // a real file, so "never touched" is checkable
    const double durationSeconds = buffer->durationSeconds();
    const ClipSourceID sourceId = fx.tm->getSourceManager().createRecordedSource(fx.sourcePath, "source", buffer);
    AudioSlicePayload payload;
    payload.audioSourceId = sourceId;
    payload.durationSeconds = durationSeconds;
    AudioSlice slice;
    slice.startSamples = 0.0;
    slice.lengthSamples = static_cast<double>(buffer->numFrames);
    payload.slices.push_back(slice);
    const double beats = durationSeconds * fx.tm->getPlaylistModel().getBPM() / 60.0;
    const PatternID patternId = fx.tm->getPatternManager().createAudioPattern("source", beats, payload);
    const PlaylistLaneID lane = fx.tm->getPlaylistModel().createLane("Lane");
    ClipInstance clip;
    clip.id = ClipInstanceID::generate();
    clip.name = "source";
    clip.startBeat = 0.0;
    clip.durationBeats = beats;
    clip.durationSeconds = durationSeconds;
    clip.patternId = patternId;
    clip.edits = ClipEdits::forNewAudioClip();
    fx.tm->getPlaylistModel().addClip(lane, clip);
    fx.clipId = clip.id;
    return fx;
}

std::shared_ptr<const AudioBufferData> currentAudio(TrackManager& tm, ClipInstanceID id) {
    const ClipInstance* clip = tm.getPlaylistModel().getClip(id);
    if (!clip)
        return nullptr;
    ClipRenderService service(tm.getSourceManager(), tm.getPatternManager());
    return service.resolveClipRegion(*clip, tm.getPlaylistModel().getProjectSampleRate()).buffer;
}

void testCommand(const std::string& dir) {
    std::printf("command: execute / undo / redo with a supplied buffer\n");
    Fixture fx = makeClipFixture(dir, makeBuffer(4800, 2, 48000, 0.5f));
    const std::string sourceBefore = readFile(fx.sourcePath);
    const PatternID before = fx.tm->getPlaylistModel().getClip(fx.clipId)->patternId;

    auto denoised = makeBuffer(4800, 2, 48000, 0.125f);
    auto command = std::make_shared<DenoiseAudioClipCommand>(*fx.tm, fx.clipId, denoised);
    fx.tm->getCommandHistory().pushAndExecute(command);
    require(command->isUndoable(), "execute reports it changed something");
    require(command->getName() == "Denoise Audio Clip", "named for the history list");
    auto after = currentAudio(*fx.tm, fx.clipId);
    require(after && std::fabs(after->sampleAt(10) - 0.125f) < 1e-6f, "the clip now plays the supplied audio");
    const PatternID rendered = fx.tm->getPlaylistModel().getClip(fx.clipId)->patternId;
    require(!(rendered == before), "the clip points at a new pattern");
    require(readFile(fx.sourcePath) == sourceBefore, "the original file is byte-for-byte untouched");

    require(fx.tm->getCommandHistory().undo(), "undo works");
    require(fx.tm->getPlaylistModel().getClip(fx.clipId)->patternId == before, "undo puts the original pattern back");
    auto undone = currentAudio(*fx.tm, fx.clipId);
    require(undone && std::fabs(undone->sampleAt(10) - 0.5f) < 1e-6f, "undo plays the original audio");

    // Redo with the supplied buffer swapped out of the command: it must reinsert, not render again.
    denoised->interleavedData.assign(denoised->interleavedData.size(), 9.0f);
    require(fx.tm->getCommandHistory().redo(), "redo works");
    require(fx.tm->getPlaylistModel().getClip(fx.clipId)->patternId == rendered,
            "redo returns the same rendered pattern");
    auto redone = currentAudio(*fx.tm, fx.clipId);
    require(redone && std::fabs(redone->sampleAt(10) - 0.125f) < 1e-6f,
            "redo does not re-render (the file written the first time plays)");
    require(readFile(fx.sourcePath) == sourceBefore, "the original file is still untouched after redo");
}

void testCommandRefusesMissingBuffer(const std::string& dir) {
    std::printf("command: no audio supplied changes nothing\n");
    Fixture fx = makeClipFixture(dir, makeBuffer(480, 1, 48000, 0.5f));
    const PatternID before = fx.tm->getPlaylistModel().getClip(fx.clipId)->patternId;
    DenoiseAudioClipCommand command(*fx.tm, fx.clipId, nullptr);
    command.execute();
    require(!command.isUndoable(), "not undoable (nothing happened)");
    require(fx.tm->getPlaylistModel().getClip(fx.clipId)->patternId == before, "the clip is unchanged");
}

#ifndef _WIN32
// A stand-in for deep-filter: same command line, copies the input to <outdir>/in.wav, as a 16-bit-free float WAV, with
// the tail shortened by 1440 samples (what -D does). $FAKE_MODE: fail | hang.
std::string fakeHelperScript() {
    // args: -D -a <db> -o <outdir> <chunk>...   FAKE_MODE: fail | hang   FAKE_PAUSE: seconds per chunk
    // FAKE_NICE_FILE / FAKE_OUT_NOTE: where to write its niceness and its output folder, for the test to read.
    return "#!/bin/sh\n"
           "case \"$FAKE_MODE\" in fail) echo broken >&2; exit 7;; hang) sleep 30;; esac\n"
           "out=\"$5\"; shift 5\n"
           "mkdir -p \"$out\"\n"
           "[ -n \"$FAKE_NICE_FILE\" ] && cat /proc/self/stat | cut -d' ' -f19 > \"$FAKE_NICE_FILE\"\n"
           "[ -n \"$FAKE_OUT_NOTE\" ] && echo \"$out\" > \"$FAKE_OUT_NOTE\"\n"
           "for f in \"$@\"; do\n"
           "  [ -n \"$FAKE_SIZE_NOTE\" ] && stat -c %s \"$f\" >> \"$FAKE_SIZE_NOTE\"\n"
           "  [ -n \"$FAKE_PAUSE\" ] && sleep $FAKE_PAUSE\n"
           "  size=$(stat -c %s \"$f\")\n"
           "  head -c $((size - 1440 * ${FAKE_BYTES:-4})) \"$f\" > \"$out/$(basename \"$f\")\"\n"
           "done\n";
}

std::string writeFakeHelper(const std::string& dir) {
    const std::string path = dir + "/fake-deep-filter";
    std::ofstream(path) << fakeHelperScript();
    chmod(path.c_str(), 0755);
    return path;
}

// Frame position of the largest |sample| in channel 0.
uint64_t peakFrame(const AudioBufferData& b) {
    uint64_t best = 0;
    float bestV = -1.0f;
    for (uint64_t f = 0; f < b.numFrames; ++f) {
        const float v = std::fabs(b.interleavedData[f * b.numChannels]);
        if (v > bestV) {
            bestV = v;
            best = f;
        }
    }
    return best;
}

std::shared_ptr<AudioBufferData> clickBuffer(uint64_t frames, uint32_t channels, uint32_t rate, uint64_t clickAt,
                                             float noise) {
    auto b = makeBuffer(frames, channels, rate, 0.0f);
    std::mt19937 rng(42);
    std::normal_distribution<float> dist(0.0f, noise);
    for (auto& v : b->interleavedData)
        v = dist(rng);
    for (uint32_t c = 0; c < channels; ++c)
        b->interleavedData[clickAt * channels + c] += 0.9f;
    return b;
}

void testResampleKeepsAlignment() {
    std::printf("resampler: 44.1k -> 48k -> 44.1k keeps a click on its sample\n");
    auto b = clickBuffer(44100, 2, 44100, 20000, 0.0f);
    const auto up = resampleInterleaved(b->interleavedData, 2, 44100, 48000);
    require(up.size() / 2 == 48000, "44100 frames become exactly 48000");
    const auto back = resampleInterleaved(up, 2, 48000, 44100);
    require(back.size() / 2 == 44100, "and come back to exactly 44100");
    AudioBufferData r;
    r.sampleRate = 44100;
    r.numChannels = 2;
    r.numFrames = 44100;
    r.interleavedData = back;
    const int64_t at = static_cast<int64_t>(peakFrame(r));
    require(std::llabs(at - 20000) <= 1,
            "the click is within 1 sample of where it was (got " + std::to_string(at) + ")");
}

void testProcessorWithFake(const std::string& dir) {
    std::printf("processor: fake helper\n");
    const std::string helper = writeFakeHelper(dir);
    DenoiseOptions options;
    options.helperPath = helper;
    options.timeout = std::chrono::seconds(20);

    for (const auto& [channels, rate] : {std::pair<uint32_t, uint32_t>{2, 48000}, {1, 44100}}) {
        // the fake needs the bytes-per-frame of the 48 kHz float WAV it receives
        setenv("FAKE_BYTES", std::to_string(channels * 4).c_str(), 1);
        const uint64_t frames = rate; // one second
        auto in = clickBuffer(frames, channels, rate, rate / 2, 0.0f);
        const auto out = denoiseBuffer(*in, options);
        require(out.ok, "ok for " + std::to_string(channels) + " ch at " + std::to_string(rate) + " Hz: " + out.error);
        if (!out.ok)
            continue;
        require(out.buffer->numFrames == frames && out.buffer->sampleRate == rate &&
                    out.buffer->numChannels == channels,
                "same length, rate and channels as the clip");
        require(std::llabs(static_cast<int64_t>(peakFrame(*out.buffer)) - static_cast<int64_t>(rate / 2)) <= 1,
                "the click stays within 1 sample");
    }

    // an unwritten helper path / failing helper / hung helper / stop flag
    DenoiseOptions missing = options;
    missing.helperPath = dir + "/nope";
    require(!denoiseBuffer(*makeBuffer(480, 1, 48000, 0.1f), missing).ok, "a missing helper is refused, plainly");
    setenv("FAKE_MODE", "fail", 1);
    const auto failed = denoiseBuffer(*makeBuffer(4800, 1, 48000, 0.1f), options);
    require(!failed.ok && !failed.error.empty(), "a helper that exits non-zero is an error with a sentence");
    setenv("FAKE_MODE", "hang", 1);
    DenoiseOptions quick = options;
    quick.timeout = std::chrono::milliseconds(300);
    const auto t0 = std::chrono::steady_clock::now();
    const auto hung = denoiseBuffer(*makeBuffer(4800, 1, 48000, 0.1f), quick);
    require(!hung.ok && std::chrono::steady_clock::now() - t0 < std::chrono::seconds(10),
            "a hung helper is stopped at the timeout");
    std::atomic<bool> stop{true};
    DenoiseOptions stopped = options;
    stopped.stop = &stop;
    require(!denoiseBuffer(*makeBuffer(4800, 1, 48000, 0.1f), stopped).ok, "the stop flag ends the job");
    unsetenv("FAKE_MODE");
    require(!denoiseBuffer(AudioBufferData{}, options).ok, "an empty clip is refused");
}

// Largest |sample| of channel 0 in [from, to).
int64_t peakIn(const AudioBufferData& b, int64_t from, int64_t to) {
    int64_t best = from;
    float bestV = -1.0f;
    for (int64_t f = std::max<int64_t>(0, from); f < std::min<int64_t>(to, static_cast<int64_t>(b.numFrames)); ++f) {
        const float v = std::fabs(b.interleavedData[static_cast<size_t>(f) * b.numChannels]);
        if (v > bestV) {
            bestV = v;
            best = f;
        }
    }
    return best;
}

// Chunking (FD-105 follow-up): ~10 s chunks, 0.5 s overlap, ONE helper run, real progress, joined without a trace.
void testChunked(const std::string& dir) {
    std::printf("processor: chunks, overlaps, progress, low priority, disk folder\n");
    const std::string helper = writeFakeHelper(dir);
    const uint32_t rate = 48000;

    // 25 s with clicks inside the overlaps (seams at 12.5 s for 2 chunks; 5, 10, 15, 20 s for 5 chunks) and at the
    // ends.
    const std::vector<double> clickTimes = {0.2, 4.7, 5.1, 9.8, 10.2, 12.3, 12.5, 12.7, 14.9, 19.95, 24.9};
    auto in = makeBuffer(rate * 25ull, 1, rate, 0.0f);
    std::mt19937 rng(7);
    std::normal_distribution<float> dist(0.0f, 0.01f);
    for (auto& v : in->interleavedData)
        v = dist(rng);
    for (const double t : clickTimes)
        in->interleavedData[static_cast<size_t>(t * rate)] += 0.9f;

    setenv("FAKE_BYTES", "4", 1);
    for (const double chunkSeconds : {10.0, 5.0, 0.0}) {
        DenoiseOptions options;
        options.helperPath = helper;
        options.chunkSeconds = chunkSeconds;
        options.timeout = std::chrono::seconds(60);
        std::vector<float> reports;
        options.progress = [&](float f, bool) { reports.push_back(f); };
        setenv("FAKE_PAUSE", "0.5", 1);
        const auto out = denoiseBuffer(*in, options);
        unsetenv("FAKE_PAUSE");
        const std::string label = "chunk " + std::to_string(static_cast<int>(chunkSeconds)) + " s: ";
        require(out.ok && out.buffer && out.buffer->numFrames == in->numFrames,
                label + "ok, same length: " + out.error);
        if (!out.ok)
            continue;
        bool aligned = true;
        for (const double t : clickTimes) {
            const int64_t at = static_cast<int64_t>(t * rate);
            const int64_t got = peakIn(*out.buffer, at - 2000, at + 2000);
            aligned = aligned && std::llabs(got - at) <= 1;
            if (std::llabs(got - at) > 1)
                std::printf("    click at %.2f s landed %lld samples off\n", t, static_cast<long long>(got - at));
        }
        require(aligned, label + "every click, including those inside an overlap, stays within 1 sample");
        // The fake passes audio through, so a perfect join reproduces the input (to the very end, where -D's shortening
        // is padded with silence).
        double worst = 0.0;
        const size_t usable = in->interleavedData.size() - 1440;
        for (size_t i = 0; i < usable; ++i)
            worst = std::max(worst,
                             static_cast<double>(std::fabs(out.buffer->interleavedData[i] - in->interleavedData[i])));
        require(worst < 1e-6,
                label + "joined audio equals the input through every seam (worst " + std::to_string(worst) + ")");
        require(!reports.empty() && reports.back() == 1.0f, label + "progress ends at 100%");
        bool monotone = true, middle = false;
        for (size_t i = 1; i < reports.size(); ++i)
            monotone = monotone && reports[i] >= reports[i - 1];
        for (const float f : reports)
            middle = middle || (f > 0.0f && f < 1.0f);
        require(monotone, label + "progress never goes backwards");
        require(chunkSeconds == 0.0 || middle, label + "progress advances between 0 and 100% with the finished chunks");
    }

    // Two workers (FD-105 QA pass 2): interleaved halves, same result, about half the wall time.
    {
        DenoiseOptions options;
        options.helperPath = helper;
        options.chunkSeconds = 5.0;
        options.timeout = std::chrono::seconds(60);
        setenv("FAKE_PAUSE", "0.6", 1);
        double seconds[3] = {0, 0, 0};
        for (const int workers : {1, 2}) {
            options.workers = workers;
            const auto t0 = std::chrono::steady_clock::now();
            const auto out = denoiseBuffer(*in, options);
            seconds[workers] = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            double worst = 0.0;
            if (out.ok)
                for (size_t i = 0; i < in->interleavedData.size() - 1440; ++i)
                    worst = std::max(
                        worst, static_cast<double>(std::fabs(out.buffer->interleavedData[i] - in->interleavedData[i])));
            require(out.ok && worst < 1e-6,
                    std::to_string(workers) + " worker(s): joined audio equals the input through every seam");
        }
        unsetenv("FAKE_PAUSE");
        std::printf("    5 chunks at 0.6 s each: 1 worker %.2f s, 2 workers %.2f s\n", seconds[1], seconds[2]);
        require(seconds[2] < seconds[1] * 0.75, "two workers finish the same chunks in clearly less wall time");

        // One worker failing stops the other and the answer is a plain error.
        options.workers = 2;
        setenv("FAKE_MODE", "fail", 1);
        const auto bad = denoiseBuffer(*in, options);
        unsetenv("FAKE_MODE");
        require(!bad.ok && bad.error.find("could not clean") != std::string::npos,
                "a failing helper in a two-worker run is one plain error");
    }

    // No dead 0% at the start: before the first chunk is done the fraction creeps (never past one chunk's share).
    {
        DenoiseOptions options;
        options.helperPath = helper;
        options.chunkSeconds = 5.0;
        options.workers = 1;
        options.timeout = std::chrono::seconds(60);
        std::vector<std::pair<float, bool>> seen;
        options.progress = [&](float f, bool real) { seen.emplace_back(f, real); };
        setenv("FAKE_PAUSE", "1.5", 1);
        const auto out = denoiseBuffer(*in, options);
        unsetenv("FAKE_PAUSE");
        float creepMax = 0.0f;
        bool creepSeen = false, creepOk = true, realOk = true;
        for (const auto& [f, real] : seen) {
            if (!real) {
                creepSeen = creepSeen || f > 0.0f;
                creepMax = std::max(creepMax, f);
                creepOk = creepOk && f <= 1.0f / 5.0f + 1e-6f;
            } else {
                realOk = realOk && f >= 1.0f / 5.0f - 1e-6f;
            }
        }
        require(out.ok && creepSeen,
                "before the first chunk finishes the fill creeps (max " + std::to_string(creepMax) + ")");
        require(creepOk, "the creep never passes one chunk's share");
        require(realOk && seen.back().second && seen.back().first == 1.0f, "then real counts, ending at 100%");
    }

    // Mono stays mono: identical channels are processed once and copied back; different channels stay stereo.
    {
        const std::string note = dir + "/sizes.txt";
        setenv("FAKE_SIZE_NOTE", note.c_str(), 1);
        DenoiseOptions options;
        options.helperPath = helper;
        auto stereo = makeBuffer(rate * 1ull, 2, rate, 0.0f);
        for (uint64_t f = 0; f < stereo->numFrames; ++f)
            stereo->interleavedData[f * 2] = stereo->interleavedData[f * 2 + 1] = 0.001f * static_cast<float>(f % 100);
        setenv("FAKE_BYTES", "4", 1); // the helper receives MONO: 4 bytes a frame
        std::remove(note.c_str());
        const auto same = denoiseBuffer(*stereo, options);
        const long monoBytes = std::atol(readFile(note).c_str());
        require(same.ok && monoBytes == 56 + static_cast<long>(rate) * 4,
                "identical channels: the helper got ONE channel (" + std::to_string(monoBytes) + " bytes)");
        require(same.ok && same.buffer->numChannels == 2 && same.buffer->numFrames == stereo->numFrames,
                "...and the result is stereo again, same length");
        bool copies = same.ok;
        for (uint64_t f = 0; same.ok && f < same.buffer->numFrames; ++f)
            copies = copies && same.buffer->interleavedData[f * 2] == same.buffer->interleavedData[f * 2 + 1];
        require(copies, "...with both channels identical");
        stereo->interleavedData[1] += 0.01f; // now genuinely different
        setenv("FAKE_BYTES", "8", 1);
        std::remove(note.c_str());
        const auto diff = denoiseBuffer(*stereo, options);
        const long stereoBytes = std::atol(readFile(note).c_str());
        require(diff.ok && stereoBytes == 56 + static_cast<long>(rate) * 8,
                "different channels: the helper got both (" + std::to_string(stereoBytes) + " bytes)");
        unsetenv("FAKE_SIZE_NOTE");
        setenv("FAKE_BYTES", "4", 1);
    }

    // The helper runs at low priority, with its files on disk (not the system temp folder), and the folder is gone
    // after.
    {
        const std::string niceFile = dir + "/nice.txt", noteFile = dir + "/outdir.txt", cache = dir + "/cache";
        setenv("FAKE_NICE_FILE", niceFile.c_str(), 1);
        setenv("FAKE_OUT_NOTE", noteFile.c_str(), 1);
        setenv("XDG_CACHE_HOME", cache.c_str(), 1);
        setenv("TMPDIR", "/nonexistent-tmpfs", 1);
        DenoiseOptions options;
        options.helperPath = helper;
        const auto out = denoiseBuffer(*makeBuffer(rate * 2ull, 1, rate, 0.1f), options);
        require(out.ok, "scratch on disk, TMPDIR unusable: " + out.error);
        const int mine = ::getpriority(PRIO_PROCESS, 0);
        require(std::atoi(readFile(niceFile).c_str()) == std::min(19, mine + 10), "the helper ran at niceness +10");
        require(readFile(noteFile).find(cache + "/Aestra/jobs/") == 0,
                "its files lived under the disk cache folder: " + readFile(noteFile));
        std::error_code ec;
        size_t left = 0;
        for (const auto& e : fs::directory_iterator(cache + "/Aestra/jobs", ec)) {
            (void)e;
            ++left;
        }
        require(left == 0, "the job folder is deleted afterwards");
        unsetenv("FAKE_NICE_FILE");
        unsetenv("FAKE_OUT_NOTE");
        unsetenv("XDG_CACHE_HOME");
        unsetenv("TMPDIR");
    }

    require(denoiseTimeoutFor(227.0) == std::chrono::milliseconds(60000 + 6 * 227000),
            "timeout is 60 s + 6 x the clip's length");
    require(denoiseTimeoutFor(0.0) == std::chrono::milliseconds(60000), "...and never less than a minute");
}

// Real helper: chunked output matches whole-file output away from the seams, and the join leaves no step.
void testRealSeams(const std::string& dir) {
    const char* env = std::getenv("AESTRA_DEEPFILTER_PATH");
    if (!env || !*env || !fs::exists(env)) {
        std::printf("SKIP: real seams (AESTRA_DEEPFILTER_PATH not set)\n");
        return;
    }
    (void)dir;
    std::printf("processor: real deep-filter, chunked vs whole file\n");
    const uint32_t rate = 48000;
    const uint64_t frames = rate * 25ull;
    auto in = makeBuffer(frames, 1, rate, 0.0f);
    std::mt19937 rng(11);
    std::normal_distribution<float> dist(0.0f, 0.02f);
    for (uint64_t i = 0; i < frames; ++i) {
        const double t = static_cast<double>(i) / rate;
        const double env2 = std::max(0.0, std::sin(2.0 * M_PI * 0.7 * t));
        const double voice =
            env2 * (0.25 * std::sin(2.0 * M_PI * 180.0 * t) + 0.12 * std::sin(2.0 * M_PI * 540.0 * t + 1.0) +
                    0.06 * std::sin(2.0 * M_PI * 1230.0 * t));
        in->interleavedData[i] =
            static_cast<float>(voice) + dist(rng) + 0.01f * static_cast<float>(std::sin(2.0 * M_PI * 2156.0 * t));
    }
    DenoiseOptions whole;
    whole.helperPath = env;
    whole.chunkSeconds = 0.0;
    DenoiseOptions chunked = whole;
    chunked.chunkSeconds = 10.0;
    std::vector<float> reports;
    chunked.progress = [&](float f, bool) { reports.push_back(f); };
    const auto a = denoiseBuffer(*in, whole);
    const auto b = denoiseBuffer(*in, chunked);
    require(a.ok && b.ok, "both runs ok: " + a.error + b.error);
    if (!a.ok || !b.ok)
        return;
    require(!reports.empty() && reports.back() == 1.0f,
            "real helper: progress reaches 100% (" + std::to_string(reports.size()) + " reports)");

    // 25 s in 2 chunks: one seam at 12.5 s. Compare away from +-0.5 s of it, and not in the first or last 0.6 s (the
    // whole-file run has its own edge effects).
    const uint64_t seam = frames / 2;
    double diffEnergy = 0.0, refEnergy = 0.0;
    uint64_t n = 0;
    for (uint64_t i = rate * 6 / 10; i < frames - rate * 6 / 10; ++i) {
        if (i + rate / 2 > seam && i < seam + rate / 2)
            continue;
        const double d = static_cast<double>(a.buffer->interleavedData[i]) - b.buffer->interleavedData[i];
        diffEnergy += d * d;
        refEnergy += static_cast<double>(a.buffer->interleavedData[i]) * a.buffer->interleavedData[i];
        ++n;
    }
    const double db = 10.0 * std::log10(std::max(diffEnergy / std::max(refEnergy, 1e-12), 1e-15));
    std::printf("  chunked vs whole-file, outside +-0.5 s of the seam: %.1f dB RMS over %llu samples\n", db,
                static_cast<unsigned long long>(n));
    require(db < -40.0, "chunked differs from whole-file by less than -40 dB RMS away from the seam (" +
                            std::to_string(db) + " dB)");

    // No step at the seam: the largest sample-to-sample jump across the join is no bigger than the whole-file output's
    // own largest jump in the same neighbourhood.
    double jumpChunked = 0.0, jumpWhole = 0.0;
    for (uint64_t i = seam - rate / 10; i < seam + rate / 10; ++i) {
        jumpChunked =
            std::max(jumpChunked,
                     static_cast<double>(std::fabs(b.buffer->interleavedData[i + 1] - b.buffer->interleavedData[i])));
        jumpWhole = std::max(
            jumpWhole, static_cast<double>(std::fabs(a.buffer->interleavedData[i + 1] - a.buffer->interleavedData[i])));
    }
    std::printf("  largest sample step within +-0.1 s of the seam: chunked %.5f, whole-file %.5f\n", jumpChunked,
                jumpWhole);
    require(jumpChunked <= jumpWhole * 1.5 + 1e-4, "no step discontinuity at the seam");

    // Level through the seam: the join must not dip or bump (measured as RMS in 50 ms windows).
    const auto rms = [&](const AudioBufferData& x, uint64_t from, uint64_t len) {
        double e = 0.0;
        for (uint64_t i = from; i < from + len; ++i)
            e += static_cast<double>(x.interleavedData[i]) * x.interleavedData[i];
        return std::sqrt(e / static_cast<double>(len));
    };
    const double level = 20.0 * std::log10(std::max(rms(*b.buffer, seam - rate / 40, rate / 20), 1e-9) /
                                           std::max(rms(*a.buffer, seam - rate / 40, rate / 20), 1e-9));
    require(std::fabs(level) < 1.0,
            "the level through the seam matches the whole-file output (" + std::to_string(level) + " dB)");

    // A click that sits inside the overlap, through the real model.
    auto clicked = std::make_shared<AudioBufferData>(*in);
    clicked->interleavedData[seam + 3000] += 0.9f;
    const auto c = denoiseBuffer(*clicked, chunked);
    require(c.ok && std::llabs(peakIn(*c.buffer, static_cast<int64_t>(seam) + 1000, static_cast<int64_t>(seam) + 5000) -
                               static_cast<int64_t>(seam + 3000)) <= 1,
            "real helper: a click inside the overlap lands within 1 sample");
}

void testRealHelper(const std::string& dir) {
    const char* env = std::getenv("AESTRA_DEEPFILTER_PATH");
    if (!env || !*env || !fs::exists(env)) {
        std::printf("SKIP: real deep-filter (AESTRA_DEEPFILTER_PATH not set)\n");
        return;
    }
    std::printf("processor: real deep-filter\n");
    DenoiseOptions options;
    options.helperPath = env;
    require(denoiseInstalledHelperPath() == std::string(env), "the env override is the installed helper");

    for (const uint32_t rate : {48000u, 44100u}) {
        const uint64_t frames = rate * 3;
        const uint64_t clickAt = rate + 12345;
        auto in = clickBuffer(frames, 1, rate, clickAt, 0.02f);
        const auto a = denoiseBuffer(*in, options);
        require(a.ok, "denoise ok at " + std::to_string(rate) + " Hz: " + a.error);
        if (!a.ok)
            continue;
        require(a.buffer->numFrames == frames, "output length equals input length (the -D shortening is padded)");
        const int64_t at = static_cast<int64_t>(peakFrame(*a.buffer));
        require(std::llabs(at - static_cast<int64_t>(clickAt)) <= 1,
                "alignment: the click lands within 1 sample (got " + std::to_string(at) + " want " +
                    std::to_string(clickAt) + ")");
        const auto b = denoiseBuffer(*in, options);
        require(b.ok && a.buffer->interleavedData == b.buffer->interleavedData,
                "determinism: two runs give identical samples");
    }
    {
        auto in = clickBuffer(48000, 2, 48000, 20000, 0.02f);
        const auto stereo = denoiseBuffer(*in, options);
        require(stereo.ok && stereo.buffer->numChannels == 2 && stereo.buffer->numFrames == 48000,
                "stereo keeps its shape: " + stereo.error);
    }
    (void)dir;
}
#endif

#ifndef _WIN32
std::string call(MuseService& service, const std::string& verb, const std::string& argsJson) {
    return service.handleRequest("{\"id\":1,\"verb\":\"" + verb + "\",\"args\":" + argsJson + "}");
}
std::string statusOf(const std::string& response) {
    try {
        const Aestra::JSON j = Aestra::JSON::parse(response);
        return j.has("status") ? j["status"].asString() : std::string();
    } catch (...) {
        return {};
    }
}
std::string messageOf(const std::string& response) {
    try {
        const Aestra::JSON j = Aestra::JSON::parse(response);
        return j.has("message") ? j["message"].asString() : std::string();
    } catch (...) {
        return {};
    }
}

void testMuseVerb(const std::string& dir) {
    std::printf("muse: denoise_clip\n");
    CommandRegistry::initialize();
    Fixture fx = makeClipFixture(dir, makeBuffer(48000, 1, 48000, 0.25f));
    MuseService service(fx.tm.get(), nullptr);
    const std::string id = fx.clipId.toString();
    require(service.handleRequest("{\"id\":1,\"verb\":\"get_schema\"}").find("denoise_clip") != std::string::npos,
            "the verb is in the schema agents read");

    unsetenv("AESTRA_DEEPFILTER_PATH");
    // (a machine that has the helper stored would run it: only assert the refusal when there is none)
    if (denoiseInstalledHelperPath().empty()) {
        const auto r = call(service, "denoise_clip", "{\"clip\":\"" + id + "\"}");
        require(statusOf(r) != "ok" && messageOf(r).find("helper") != std::string::npos,
                "no helper installed: a plain reason that names it");
    }
    const std::string fake = dir + "/fake-df";
    {
        std::ofstream(fake) << fakeHelperScript();
        chmod(fake.c_str(), 0755);
    }
    setenv("AESTRA_DEEPFILTER_PATH", fake.c_str(), 1);
    require(statusOf(call(service, "denoise_clip", "{\"clip\":\"" + id + "\",\"attenuation\":150}")) != "ok",
            "attenuation above 100 is refused");
    require(statusOf(call(service, "denoise_clip", "{\"clip\":\"not-a-clip\"}")) != "ok", "a bad clip id is refused");
    const PatternID before = fx.tm->getPlaylistModel().getClip(fx.clipId)->patternId;
    const auto ok = call(service, "denoise_clip", "{\"clip\":\"" + id + "\",\"attenuation\":18}");
    require(statusOf(ok) == "ok", "denoise_clip runs (synchronously in a headless host): " + ok);
    require(!(fx.tm->getPlaylistModel().getClip(fx.clipId)->patternId == before),
            "the clip points at the denoised audio");
    {
        // list_clips names the clip as the timeline does: by the audio it now plays.
        const std::string listed = service.handleRequest("{\"id\":5,\"verb\":\"list_clips\"}");
        require(listed.find("Denoised") != std::string::npos, "list_clips shows the denoised clip's current name");
    }
    require(statusOf(service.handleRequest("{\"id\":2,\"verb\":\"undo\"}")) == "ok" &&
                fx.tm->getPlaylistModel().getClip(fx.clipId)->patternId == before,
            "one undo step restores the original");
    require(service.handleRequest("{\"id\":6,\"verb\":\"list_clips\"}").find("Denoised") == std::string::npos,
            "...and after undo it names the original again");

    // A host with its own handler answers later; one that declines falls through to the in-process run.
    int handled = 0;
    service.setDeferredVerbHandler("denoise_clip", [&](const std::string&, MuseService::Reply reply) {
        ++handled;
        reply("{\"id\":9,\"status\":\"ok\",\"verb\":\"denoise_clip\",\"result\":{}}");
        return true;
    });
    std::string got;
    service.handleRequestDeferred("{\"id\":9,\"verb\":\"denoise_clip\",\"args\":{\"clip\":\"" + id + "\"}}",
                                  [&](std::string r) { got = r; });
    require(handled == 1 && statusOf(got) == "ok", "a deferred handler takes the request and answers through reply");
    service.setDeferredVerbHandler("denoise_clip", [&](const std::string&, MuseService::Reply) { return false; });
    got.clear();
    service.handleRequestDeferred("{\"id\":10,\"verb\":\"denoise_clip\",\"args\":{\"clip\":\"" + id + "\"}}",
                                  [&](std::string r) { got = r; });
    require(statusOf(got) == "ok", "a handler that declines leaves the in-process run to answer");
    unsetenv("AESTRA_DEEPFILTER_PATH");
}
#endif

} // namespace

int main() {
    const fs::path root = fs::temp_directory_path() / ("aestra-denoise-test-" + std::to_string(std::rand()));
    fs::remove_all(root);
    fs::create_directories(root / "a");
    fs::create_directories(root / "b");
    fs::create_directories(root / "c");
    testCommand((root / "a").string());
    testCommandRefusesMissingBuffer((root / "b").string());
#ifndef _WIN32
    testResampleKeepsAlignment();
    testProcessorWithFake((root / "c").string());
    testRealHelper((root / "c").string());
    fs::create_directories(root / "e");
    testChunked((root / "e").string());
    testRealSeams((root / "e").string());
    fs::create_directories(root / "d");
    testMuseVerb((root / "d").string());
#endif
    fs::remove_all(root);
    std::printf(g_failures == 0 ? "ALL PASSED\n" : "%d FAILED\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}

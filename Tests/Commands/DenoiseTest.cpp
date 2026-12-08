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
std::string writeFakeHelper(const std::string& dir) {
    const std::string path = dir + "/fake-deep-filter";
    std::ofstream out(path);
    out << "#!/bin/sh\n"
           "# args: -D -a <db> -o <outdir> <in.wav>\n"
           "case \"$FAKE_MODE\" in fail) echo broken >&2; exit 7;; hang) sleep 30;; esac\n"
           "mkdir -p \"$5\"\n"
           "size=$(stat -c %s \"$6\")\n"
           "head -c $((size - 1440 * FAKE_BYTES)) \"$6\" > \"$5/in.wav\"\n";
    out.close();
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
        std::ofstream(fake) << "#!/bin/sh\nmkdir -p \"$5\"\nsize=$(stat -c %s \"$6\")\nhead -c $((size - 1440 * 4)) "
                               "\"$6\" > \"$5/in.wav\"\n";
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
    require(statusOf(service.handleRequest("{\"id\":2,\"verb\":\"undo\"}")) == "ok" &&
                fx.tm->getPlaylistModel().getClip(fx.clipId)->patternId == before,
            "one undo step restores the original");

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
    fs::create_directories(root / "d");
    testMuseVerb((root / "d").string());
#endif
    fs::remove_all(root);
    std::printf(g_failures == 0 ? "ALL PASSED\n" : "%d FAILED\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}

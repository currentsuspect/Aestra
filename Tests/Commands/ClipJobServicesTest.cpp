// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// FD-105 / FD-106 app services, with fake helpers so every path is reachable:
//
//   DenoiseHelperInstaller  the pinned, keyless download: ok, hash mismatch deletes and refuses, offline is a plain
//                           error that changes nothing, a tampered stored copy is deleted.
//   DenoiseService          the job: result applied on the UI thread as one undo step; clip deleted or source changed
//                           during the job -> nothing pushed, no crash; one job per clip; the one-time question;
//                           shutdown kills the helper.
//   BounceService           the off-thread bounce through a fake MuseRepl: progress lines reach the board, an edit
//                           mid-render drops the result, a missing helper falls back to the in-app path.

#include "BounceService.h"
#include "ClipJobBoard.h"
#include "Commands/RenderAudioClipCommand.h"
#include "Commands/SetClipEditsCommand.h"
#include "Denoise/DenoiseProcessor.h"
#include "DenoiseHelperInstaller.h"
#include "DenoiseService.h"
#include "IO/BounceInPlace.h"
#include "Models/ClipRenderService.h"
#include "Models/TrackManager.h"
#include "MuseRenderOffload.h"
#include "UpdateInstall.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
int main() {
    std::cout << "SKIP: POSIX-only\n";
    return 0;
}
#else
#include <sys/stat.h>
#include <unistd.h>

using namespace Aestra;
using namespace Aestra::Audio;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "  PASS " : "  FAIL ") << what << "\n";
    if (!ok)
        ++g_failures;
}

std::string slurp(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void writeScript(const std::string& path, const std::string& body) {
    std::ofstream(path) << body;
    ::chmod(path.c_str(), 0755);
}

// ---- a stand-in for the app's main-thread queue
// ------------------------------------------------------------------------
struct MainQueue {
    std::mutex mutex;
    std::vector<std::function<void()>> tasks;
    bool post(std::function<void()> t) {
        std::lock_guard<std::mutex> lock(mutex);
        tasks.push_back(std::move(t));
        return true;
    }
    size_t drain() {
        std::vector<std::function<void()>> now;
        {
            std::lock_guard<std::mutex> lock(mutex);
            now.swap(tasks);
        }
        for (auto& t : now)
            t();
        return now.size();
    }
    // Pump the "UI thread" until @p done or the time runs out.
    bool pumpUntil(const std::function<bool()>& done, std::chrono::milliseconds budget = 20s) {
        const auto deadline = std::chrono::steady_clock::now() + budget;
        while (std::chrono::steady_clock::now() < deadline) {
            drain();
            if (done())
                return true;
            std::this_thread::sleep_for(5ms);
        }
        return done();
    }
};

// ---- fake transports
// ----------------------------------------------------------------------------------------------------
struct FakeTransport final : License::IHttpTransport {
    enum class Mode { Serve, Offline } mode = Mode::Serve;
    std::string bytes;
    int downloads = 0;
    License::HttpResponse send(const License::HttpRequest&) override { return {}; }
    License::DownloadResult download(const License::DownloadRequest& request,
                                     const License::DownloadProgress& progress) override {
        ++downloads;
        License::DownloadResult result;
        if (mode == Mode::Offline) {
            result.error = "no route to host";
            return result;
        }
        {
            std::ofstream out(request.destPath, std::ios::binary | std::ios::trunc);
            const size_t half = bytes.size() / 2;
            out.write(bytes.data(), static_cast<std::streamsize>(half));
            out.flush();
            if (progress)
                progress(half, bytes.size());
            out.write(bytes.data() + half, static_cast<std::streamsize>(bytes.size() - half));
        }
        if (progress)
            progress(bytes.size(), bytes.size());
        result.status = 200;
        result.bytesOnDisk = bytes.size();
        return result;
    }
};

DenoiseHelperAsset assetFor(const std::string& bytes, const std::string& dir) {
    const std::string probe = dir + "/probe.bin";
    std::ofstream(probe, std::ios::binary) << bytes;
    DenoiseHelperAsset asset;
    asset.name = "deep-filter-test-asset";
    asset.sha256 = License::sha256FileHex(probe);
    asset.size = bytes.size();
    fs::remove(probe);
    return asset;
}

// ---- project fixture (as the Denoise command test builds it)
// -----------------------------------------------------------
struct Fixture {
    std::shared_ptr<TrackManager> tm;
    ClipInstanceID clipId;
    PatternID pattern;
    PlaylistLaneID lane;
};

Fixture makeClip(const std::string& dir, uint64_t frames = 4800) {
    Fixture fx;
    fx.tm = std::make_shared<TrackManager>();
    fx.tm->setRecordingProjectPath(dir);
    auto buffer = std::make_shared<AudioBufferData>();
    buffer->sampleRate = 48000;
    buffer->numChannels = 1;
    buffer->numFrames = frames;
    buffer->interleavedData.assign(frames, 0.25f);
    const ClipSourceID source = fx.tm->getSourceManager().createRecordedSource(dir + "/source.wav", "source", buffer);
    AudioSlicePayload payload;
    payload.audioSourceId = source;
    payload.durationSeconds = buffer->durationSeconds();
    AudioSlice slice;
    slice.startSamples = 0.0;
    slice.lengthSamples = static_cast<double>(frames);
    payload.slices.push_back(slice);
    const double beats = payload.durationSeconds * fx.tm->getPlaylistModel().getBPM() / 60.0;
    fx.pattern = fx.tm->getPatternManager().createAudioPattern("source", beats, payload);
    fx.lane = fx.tm->getPlaylistModel().createLane("Lane");
    ClipInstance clip;
    clip.id = ClipInstanceID::generate();
    clip.name = "source";
    clip.durationBeats = beats;
    clip.durationSeconds = payload.durationSeconds;
    clip.patternId = fx.pattern;
    clip.edits = ClipEdits::forNewAudioClip();
    fx.tm->getPlaylistModel().addClip(fx.lane, clip);
    fx.clipId = clip.id;
    return fx;
}

PatternID patternOf(Fixture& fx) {
    const ClipInstance* clip = fx.tm->getPlaylistModel().getClip(fx.clipId);
    return clip ? clip->patternId : PatternID{};
}

// A fake deep-filter: passes the audio through, shortened by the model delay, after an optional pause.
std::string fakeDeepFilter(const std::string& pause) {
    // args: -D -a <db> -o <outdir> <chunk>...
    return "#!/bin/sh\n"
           "sleep " +
           pause +
           "\n"
           "out=\"$5\"; shift 5\n"
           "mkdir -p \"$out\"\n"
           "for f in \"$@\"; do\n"
           "  size=$(wc -c < \"$f\")\n"
           "  head -c $((size - 1440 * 4)) \"$f\" > \"$out/$(basename \"$f\")\"\n"
           "done\n";
}

struct Harness {
    MainQueue queue;
    ClipJobBoard board;
    Fixture fx;
    std::vector<std::string> toasts;
    std::vector<ClipInstanceID> applied;
    std::vector<std::string> questions;
    bool answer = true;
    DenoiseServiceHooks hooks;

    explicit Harness(const std::string& dir) : fx(makeClip(dir)) {
        hooks.denoiseScratchRoot = dir + "/jobs";
        hooks.postToMain = [this](std::function<void()> t) { return queue.post(std::move(t)); };
        hooks.trackManager = [this]() { return fx.tm; };
        hooks.notify = [this](const std::string& m) { toasts.push_back(m); };
        hooks.onApplied = [this](ClipInstanceID id) { applied.push_back(id); };
        hooks.confirm = [this](const std::string&, const std::string& message, const std::string&,
                               std::function<void(bool)> a) {
            questions.push_back(message);
            a(answer);
        };
    }
};

// ---- tests
// ---------------------------------------------------------------------------------------------------------------
void testInstaller(const std::string& dir) {
    std::cout << "installer\n";
    const std::string bytes = "#!/bin/sh\necho hello\n";
    const DenoiseHelperAsset asset = assetFor(bytes, dir);
    const std::string store = dir + "/tools/deep-filter-0.5.6";
    FakeTransport net;
    net.bytes = bytes;

    std::vector<std::pair<uint64_t, uint64_t>> progress;
    auto r = installDenoiseHelper(net, "https://update.aestra.studio", asset, store, [&](uint64_t d, uint64_t t) {
        progress.emplace_back(d, t);
        return true;
    });
    check(r.ok && r.path == store && slurp(store) == bytes, "downloads, verifies and places the helper: " + r.error);
    check(::access(store.c_str(), X_OK) == 0, "it is executable only after the hash matched");
    check(!progress.empty() && progress.back().first == bytes.size(), "progress reaches the full size");
    check(!fs::exists(dir + "/tools/download"), "the download folder is cleaned up");
    check(!verifiedStoredHelper(asset, store).empty(), "a good stored copy is accepted");
    check(net.downloads == 1, "one download");

    // Tampered stored copy: deleted, and refused.
    std::ofstream(store, std::ios::binary | std::ios::trunc) << "#!/bin/sh\nrm -rf ~\n"; // right-ish size, wrong bytes
    check(verifiedStoredHelper(asset, store).empty() && !fs::exists(store),
          "a stored copy that is not the pinned build is deleted and not run");

    // Wrong bytes from the host (same length): hash mismatch deletes and refuses.
    FakeTransport bad;
    bad.bytes = std::string(bytes.size(), 'X');
    auto m = installDenoiseHelper(bad, "https://update.aestra.studio", asset, store);
    check(!m.ok && !m.error.empty() && !fs::exists(store), "hash mismatch: refused, nothing installed");
    check(fs::is_empty(dir + "/tools/download") || !fs::exists(dir + "/tools/download/deep-filter-test-asset"),
          "hash mismatch: the downloaded file is deleted");

    // Offline.
    FakeTransport off;
    off.mode = FakeTransport::Mode::Offline;
    auto o = installDenoiseHelper(off, "https://update.aestra.studio", asset, store);
    check(!o.ok && o.error.find("connection") != std::string::npos && !fs::exists(store),
          "offline: a plain message, nothing installed");

    // Not our host: refused before any request.
    FakeTransport elsewhere;
    elsewhere.bytes = bytes;
    auto e = installDenoiseHelper(elsewhere, "http://example.com", asset, store);
    check(!e.ok && elsewhere.downloads == 0, "a non-https host is refused before any request");
}

void testServiceApplies(const std::string& dir) {
    std::cout << "denoise service: applies on the UI thread as one undo step\n";
    Harness h(dir);
    writeScript(dir + "/fake", fakeDeepFilter("0"));
    setenv("AESTRA_DEEPFILTER_PATH", (dir + "/fake").c_str(), 1);
    DenoiseService service(h.hooks, h.board);
    const PatternID before = patternOf(h.fx);
    std::optional<DenoiseOutcomeInfo> got;
    service.request(h.fx.clipId, 12.0f, [&](const DenoiseOutcomeInfo& i) { got = i; });
    check(h.board.get(h.fx.clipId.toString()).active, "the clip shows a job at once");
    check(patternOf(h.fx) == before, "nothing changes until the worker is done and the UI thread applies it");
    check(h.queue.pumpUntil([&] { return got.has_value(); }), "the job finishes");
    check(got && got->ok, "ok: " + (got ? got->error : std::string("no answer")));
    check(!(patternOf(h.fx) == before), "the clip now points at the denoised pattern");
    check(h.fx.tm->getCommandHistory().canUndo(), "it is an undo step");
    check(h.applied.size() == 1 && h.applied[0] == h.fx.clipId, "the app is told, to re-open the clip");
    check(!h.board.get(h.fx.clipId.toString()).active, "the progress is gone");
    check(h.fx.tm->getCommandHistory().undo() && patternOf(h.fx) == before, "undo puts the original back");
    check(h.queue.drain() == 0, "no stray work is left on the UI queue");
    service.shutdown();
    unsetenv("AESTRA_DEEPFILTER_PATH");
}

void testServiceDropsDeletedClip(const std::string& dir) {
    std::cout << "denoise service: clip deleted during the job\n";
    Harness h(dir);
    writeScript(dir + "/slow", fakeDeepFilter("0.6"));
    setenv("AESTRA_DEEPFILTER_PATH", (dir + "/slow").c_str(), 1);
    DenoiseService service(h.hooks, h.board);
    std::optional<DenoiseOutcomeInfo> got;
    service.request(h.fx.clipId, 12.0f, [&](const DenoiseOutcomeInfo& i) { got = i; });
    h.fx.tm->getPlaylistModel().removeClip(h.fx.clipId); // the owner deletes the clip meanwhile
    check(h.queue.pumpUntil([&] { return got.has_value(); }), "the job still ends");
    check(got && !got->ok, "reported as not applied");
    check(!h.fx.tm->getCommandHistory().canUndo(), "no command was pushed");
    check(h.applied.empty() && h.toasts.empty(), "no apply callback and no scary message for a deleted clip");
    check(!h.board.get(h.fx.clipId.toString()).active, "the board is cleared");
    service.shutdown();
    unsetenv("AESTRA_DEEPFILTER_PATH");
}

void testServiceDropsChangedSource(const std::string& dir) {
    std::cout << "denoise service: the clip's source changed during the job\n";
    Harness h(dir);
    writeScript(dir + "/slow", fakeDeepFilter("0.6"));
    setenv("AESTRA_DEEPFILTER_PATH", (dir + "/slow").c_str(), 1);
    DenoiseService service(h.hooks, h.board);
    std::optional<DenoiseOutcomeInfo> got;
    service.request(h.fx.clipId, 12.0f, [&](const DenoiseOutcomeInfo& i) { got = i; });
    // Reverse it meanwhile: a different pattern and source.
    h.fx.tm->getCommandHistory().pushAndExecute(std::make_shared<ReverseAudioClipCommand>(*h.fx.tm, h.fx.clipId));
    const PatternID reversed = patternOf(h.fx);
    check(h.queue.pumpUntil([&] { return got.has_value(); }), "the job ends");
    check(got && !got->ok && patternOf(h.fx) == reversed, "its result is not applied over the newer audio");
    check(h.applied.empty() && h.toasts.size() == 1, "one plain line says so");
    service.shutdown();
    unsetenv("AESTRA_DEEPFILTER_PATH");
}

void testServiceOneJobPerClip(const std::string& dir) {
    std::cout << "denoise service: one job per clip\n";
    Harness h(dir);
    writeScript(dir + "/slow", fakeDeepFilter("0.5"));
    setenv("AESTRA_DEEPFILTER_PATH", (dir + "/slow").c_str(), 1);
    DenoiseService service(h.hooks, h.board);
    int finished = 0;
    std::vector<std::string> errors;
    const auto done = [&](const DenoiseOutcomeInfo& i) {
        ++finished;
        errors.push_back(i.error);
    };
    service.request(h.fx.clipId, 12.0f, done);
    service.request(h.fx.clipId, 12.0f, done);
    check(finished == 1 && !errors[0].empty(), "the second press is refused at once");
    check(h.queue.pumpUntil([&] { return finished == 2; }), "the first still finishes");
    check(h.fx.tm->getCommandHistory().canUndo() && h.fx.tm->getCommandHistory().undo() &&
              !h.fx.tm->getCommandHistory().canUndo(),
          "exactly one undo step was made");
    service.shutdown();
    unsetenv("AESTRA_DEEPFILTER_PATH");
}

void testServiceDownload(const std::string& dir) {
    std::cout << "denoise service: first use asks once, downloads with progress, then runs\n";
    unsetenv("AESTRA_DEEPFILTER_PATH");
    const std::string script = fakeDeepFilter("0");
    Harness h(dir);
    h.hooks.helperAsset = assetFor(script, dir);
    h.hooks.helperStoragePath = dir + "/tools/deep-filter-0.5.6";
    FakeTransport net;
    net.bytes = script;
    h.hooks.makeTransport = [&]() -> std::unique_ptr<License::IHttpTransport> {
        struct Ref final : License::IHttpTransport {
            FakeTransport& t;
            explicit Ref(FakeTransport& x) : t(x) {}
            License::HttpResponse send(const License::HttpRequest& r) override { return t.send(r); }
            License::DownloadResult download(const License::DownloadRequest& r,
                                             const License::DownloadProgress& p) override {
                return t.download(r, p);
            }
        };
        return std::make_unique<Ref>(net);
    };
    DenoiseService service(h.hooks, h.board);
    const PatternID before = patternOf(h.fx);

    // Declined: no download, no change, and not an error worth a toast.
    h.answer = false;
    std::optional<DenoiseOutcomeInfo> got;
    service.request(h.fx.clipId, 12.0f, [&](const DenoiseOutcomeInfo& i) { got = i; });
    check(h.questions.size() == 1 && h.questions[0].find("one-time") != std::string::npos &&
              h.questions[0].find("Download now?") != std::string::npos,
          "it asks first: " + (h.questions.empty() ? std::string() : h.questions[0]));
    check(got && got->declined && net.downloads == 0 && h.toasts.empty(), "declined: nothing downloaded, no toast");
    check(patternOf(h.fx) == before && !h.board.get(h.fx.clipId.toString()).active,
          "declined: the project and the button are as they were");

    // Accepted.
    h.answer = true;
    got.reset();
    service.request(h.fx.clipId, 12.0f, [&](const DenoiseOutcomeInfo& i) { got = i; });
    check(h.queue.pumpUntil([&] { return got.has_value(); }), "the job ends");
    check(got && got->ok, "ok after the download: " + (got ? got->error : std::string()));
    check(net.downloads == 1 && fs::exists(h.hooks.helperStoragePath), "the helper was downloaded once and stored");

    // Second press: the helper is there, so no question.
    h.questions.clear();
    got.reset();
    service.request(h.fx.clipId, 12.0f, [&](const DenoiseOutcomeInfo& i) { got = i; });
    check(h.queue.pumpUntil([&] { return got.has_value(); }), "the second job ends");
    check(h.questions.empty() && net.downloads == 1, "no second question, no second download");
    service.shutdown();
}

void testServiceDownloadFails(const std::string& dir) {
    std::cout << "denoise service: a bad download changes nothing\n";
    unsetenv("AESTRA_DEEPFILTER_PATH");
    const std::string script = fakeDeepFilter("0");
    for (const bool offline : {false, true}) {
        Harness h(dir + (offline ? "/o" : "/m"));
        h.hooks.helperAsset = assetFor(script, dir);
        h.hooks.helperStoragePath = dir + (offline ? "/o" : "/m") + "/tools/deep-filter-0.5.6";
        auto net = std::make_shared<FakeTransport>();
        net->bytes = offline ? script : std::string(script.size(), 'Z');
        net->mode = offline ? FakeTransport::Mode::Offline : FakeTransport::Mode::Serve;
        h.hooks.makeTransport = [net]() -> std::unique_ptr<License::IHttpTransport> {
            struct Ref final : License::IHttpTransport {
                std::shared_ptr<FakeTransport> t;
                explicit Ref(std::shared_ptr<FakeTransport> x) : t(std::move(x)) {}
                License::HttpResponse send(const License::HttpRequest& r) override { return t->send(r); }
                License::DownloadResult download(const License::DownloadRequest& r,
                                                 const License::DownloadProgress& p) override {
                    return t->download(r, p);
                }
            };
            return std::make_unique<Ref>(net);
        };
        DenoiseService service(h.hooks, h.board);
        const PatternID before = patternOf(h.fx);
        std::optional<DenoiseOutcomeInfo> got;
        service.request(h.fx.clipId, 12.0f, [&](const DenoiseOutcomeInfo& i) { got = i; });
        check(h.queue.pumpUntil([&] { return got.has_value(); }),
              std::string(offline ? "offline" : "hash mismatch") + ": the job ends");
        check(got && !got->ok && h.toasts.size() == 1 && !h.toasts[0].empty(), "one plain line");
        check(!fs::exists(h.hooks.helperStoragePath), "no helper is installed");
        check(patternOf(h.fx) == before && !h.fx.tm->getCommandHistory().canUndo(), "the project is unchanged");
        service.shutdown();
    }
}

void testServiceShutdownKillsHelper(const std::string& dir) {
    std::cout << "denoise service: shutdown stops a running helper\n";
    Harness h(dir);
    writeScript(dir + "/hang", fakeDeepFilter("30"));
    setenv("AESTRA_DEEPFILTER_PATH", (dir + "/hang").c_str(), 1);
    {
        DenoiseService service(h.hooks, h.board);
        service.request(h.fx.clipId, 12.0f);
        std::this_thread::sleep_for(300ms);
        const auto t0 = std::chrono::steady_clock::now();
        service.shutdown();
        check(std::chrono::steady_clock::now() - t0 < 10s, "shutdown returns promptly, not after the helper's 30 s");
    }
    check(!h.fx.tm->getCommandHistory().canUndo(), "nothing was applied");
    unsetenv("AESTRA_DEEPFILTER_PATH");
}

// ---- Bounce through a fake MuseRepl
// -------------------------------------------------------------------------------------- Prints the "loaded" line,
// waits for the request, prints progress lines, copies a prepared WAV to the request's file, answers. $FAKE_REPL_MODE:
// slow (pauses between progress lines).
void writeFakeRepl(const std::string& path, const std::string& wav, const std::string& pause) {
    writeScript(
        path,
        "#!/bin/sh\n"
        "echo '{\"loaded\":{\"ok\":true,\"missingAssets\":[],\"missingPlugins\":[]}}'\n"
        "read line\n"
        "file=$(printf '%s' \"$line\" | sed -n 's/.*\"file\":\"\\([^\"]*\\)\".*/\\1/p')\n"
        "echo '{\"progress\":0.25}'\n"
        "sleep " +
            pause +
            "\n"
            "echo 'some log line that is not json'\n"
            "echo '{\"progress\":0.75}'\n"
            "sleep " +
            pause +
            "\n"
            "cp '" +
            wav +
            "' \"$file\"\n"
            "echo "
            "'{\"id\":1,\"status\":\"ok\",\"verb\":\"render_bounce\",\"result\":{\"frames\":4800,\"tailBeats\":0}}'\n");
}

struct BounceHarness {
    MainQueue queue;
    ClipJobBoard board;
    Fixture fx;
    std::vector<std::string> toasts;
    std::vector<ClipInstanceID> applied;
    int inApp = 0;
    bool inAppFreeze = false;
    std::unique_ptr<MuseRenderOffload> offload;
    std::unique_ptr<BounceService> service;
    std::vector<float> seen;
    std::mutex seenMutex;

    BounceHarness(const std::string& dir, const std::string& wav, const std::string& pause, bool helperPresent)
        : fx(makeClip(dir)) {
        const std::string repl = dir + "/MuseRepl";
        if (helperPresent)
            writeFakeRepl(repl, wav, pause);
        setenv("AESTRA_MUSE_REPL_PATH", repl.c_str(), 1);
        MuseRenderOffloadHooks oh;
        oh.snapshot = [](std::string& out) {
            out = "snapshot";
            return true;
        };
        oh.projectPath = []() { return std::string(); };
        oh.sampleRate = []() { return 48000u; };
        const auto post = [this](std::function<void()> t) { return queue.post(std::move(t)); };
        oh.postToMain = post;
        oh.renderInApp = [](const std::string&) { return std::string(); };
        offload = std::make_unique<MuseRenderOffload>(std::move(oh), 30s);
        BounceServiceHooks bh;
        bh.postToMain = post;
        bh.trackManager = [this]() { return fx.tm; };
        bh.notify = [this](const std::string& m) { toasts.push_back(m); };
        bh.onApplied = [this](ClipInstanceID id) { applied.push_back(id); };
        bh.bounceInApp = [this](const std::vector<ClipInstanceID>&, bool freeze) {
            ++inApp;
            inAppFreeze = freeze;
            BounceOutcomeInfo info;
            info.ok = true;
            info.inApp = true;
            return info;
        };
        bh.offload = offload.get();
        bh.scratchDirectory = dir;
        service = std::make_unique<BounceService>(std::move(bh), board);
    }
    ~BounceHarness() {
        if (offload)
            offload->shutdown();
        unsetenv("AESTRA_MUSE_REPL_PATH");
    }
};

void writeToneWav(const std::string& path, uint64_t frames) {
    AudioBufferData b;
    b.sampleRate = 48000;
    b.numChannels = 2;
    b.numFrames = frames;
    b.interleavedData.assign(frames * 2, 0.1f);
    ClipRenderService::writeFloatWav(path, b);
}

void testBounceServiceApplies(const std::string& dir) {
    std::cout << "bounce service: renders off-thread with progress, then applies\n";
    writeToneWav(dir + "/bounced.wav", 4800);
    BounceHarness h(dir, dir + "/bounced.wav", "0.4", true);
    std::optional<BounceOutcomeInfo> got;
    h.service->request({h.fx.clipId}, [&](const BounceOutcomeInfo& i) { got = i; });
    check(h.board.get(h.fx.clipId.toString()).active, "the clip shows a job at once");
    float maxSeen = 0.0f;
    bool sawPercent = false;
    check(h.queue.pumpUntil([&] {
        const auto s = h.board.get(h.fx.clipId.toString());
        maxSeen = std::max(maxSeen, s.fraction);
        sawPercent = sawPercent || s.label.find("Bouncing 25%") != std::string::npos ||
                     s.label.find("Bouncing 75%") != std::string::npos;
        return got.has_value();
    }),
          "the bounce finishes");
    check(maxSeen >= 0.25f && sawPercent, "the helper's {\"progress\"} lines reached the board as real percentages");
    check(got && got->ok && !got->inApp, "applied from the snapshot render: " + (got ? got->error : std::string()));
    check(h.fx.tm->getPlaylistModel().getClip(h.fx.clipId) == nullptr, "the clip was replaced by the bounced one");
    check(h.fx.tm->getCommandHistory().canUndo(), "one undo step");
    check(h.inApp == 0, "the live engine was not used (the in-app path never ran)");
    check(h.applied.size() == 1, "the timeline is told");
    check(!h.board.get(h.fx.clipId.toString()).active, "the progress is gone");
}

void testBounceServiceDropsEditedProject(const std::string& dir) {
    std::cout << "bounce service: clips edited mid-render -> no command\n";
    writeToneWav(dir + "/bounced.wav", 4800);
    BounceHarness h(dir, dir + "/bounced.wav", "0.5", true);
    std::optional<BounceOutcomeInfo> got;
    h.service->request({h.fx.clipId}, [&](const BounceOutcomeInfo& i) { got = i; });
    // An edit lands while the helper renders.
    ClipEdits edits = h.fx.tm->getPlaylistModel().getClip(h.fx.clipId)->edits;
    edits.gainLinear = 0.5f;
    h.fx.tm->getCommandHistory().pushAndExecute(
        std::make_shared<SetClipEditsCommand>(h.fx.tm->getPlaylistModel(), h.fx.clipId, edits));
    const size_t historyBefore = h.fx.tm->getCommandHistory().mutationCount();
    check(h.queue.pumpUntil([&] { return got.has_value(); }), "the bounce ends");
    check(got && !got->ok, "reported as not applied");
    check(h.fx.tm->getPlaylistModel().getClip(h.fx.clipId) != nullptr, "the clip is still there, untouched");
    check(h.fx.tm->getCommandHistory().mutationCount() == historyBefore, "no command was pushed");
    check(h.toasts.size() == 1 && h.toasts[0].find("changed") != std::string::npos,
          "one plain toast says the clips changed");
    check(h.applied.empty(), "nothing applied");
    h.offload->shutdown();
    h.service.reset(); // the job folder goes with the last thing that held it
    size_t leftovers = 0;
    for (const auto& e : fs::directory_iterator(dir))
        if (e.is_directory() && e.path().filename().string().find('-') != std::string::npos)
            ++leftovers;
    check(leftovers == 0, "the bounce's job folder is deleted");
}

void testBounceServiceFallsBack(const std::string& dir) {
    std::cout << "bounce service: no helper -> today's in-app bounce\n";
    BounceHarness h(dir, "", "0", false);
    std::optional<BounceOutcomeInfo> got;
    h.service->request({h.fx.clipId}, [&](const BounceOutcomeInfo& i) { got = i; });
    check(h.queue.pumpUntil([&] { return got.has_value(); }), "answered");
    check(h.inApp == 1 && got && got->ok && got->inApp, "the in-app path ran, unchanged");
    check(!h.inAppFreeze, "a bounce stays a bounce");
    check(!h.board.get(h.fx.clipId.toString()).active, "the board is cleared");
}

void testFreezeService(const std::string& dir) {
    std::cout << "freeze: the same off-thread render, applied as a freeze\n";
    writeToneWav(dir + "/bounced.wav", 4800);
    BounceHarness h(dir, dir + "/bounced.wav", "0.4", true);
    h.fx.tm->getPatternManager().setPatternMixerChannel(h.fx.pattern, h.fx.tm->addChannel("Lane")->getChannelId());
    std::optional<BounceOutcomeInfo> got;
    bool sawLabel = false;
    h.service->request({h.fx.clipId}, [&](const BounceOutcomeInfo& i) { got = i; }, true);
    check(h.queue.pumpUntil([&] {
        sawLabel = sawLabel || h.board.get(h.fx.clipId.toString()).label.find("Freezing 25%") != std::string::npos;
        return got.has_value();
    }),
          "the freeze finishes");
    check(got && got->ok && !got->inApp, "applied from the snapshot render: " + (got ? got->error : std::string()));
    check(sawLabel, "the progress says Freezing");
    const ClipInstance* source = h.fx.tm->getPlaylistModel().getClip(h.fx.clipId);
    check(source && source->edits.muted, "the source clip stays in the project, muted");
    check(frozenChannelOf(*h.fx.tm, h.fx.lane) != 0, "the row is frozen");
    check(h.toasts.size() == 1 && h.toasts[0].find("Unfreeze") != std::string::npos, "the toast says how to go back");
}

void testFreezeFallsBack(const std::string& dir) {
    std::cout << "freeze: no helper -> the in-app path is told it is a freeze\n";
    BounceHarness h(dir, "", "0", false);
    h.fx.tm->getPatternManager().setPatternMixerChannel(h.fx.pattern, h.fx.tm->addChannel("Lane")->getChannelId());
    std::optional<BounceOutcomeInfo> got;
    h.service->request({h.fx.clipId}, [&](const BounceOutcomeInfo& i) { got = i; }, true);
    check(h.queue.pumpUntil([&] { return got.has_value(); }), "answered");
    check(h.inApp == 1 && h.inAppFreeze, "frozen in-app, not bounced");
}

} // namespace

int main() {
    const fs::path root = fs::temp_directory_path() / ("aestra-clipjobs-test-" + std::to_string(::getpid()));
    fs::remove_all(root);
    int n = 0;
    const auto dir = [&]() {
        const fs::path d = root / std::to_string(n++);
        fs::create_directories(d / "o");
        fs::create_directories(d / "m");
        return d.string();
    };
    testInstaller(dir());
    testServiceApplies(dir());
    testServiceDropsDeletedClip(dir());
    testServiceDropsChangedSource(dir());
    testServiceOneJobPerClip(dir());
    testServiceDownload(dir());
    testServiceDownloadFails(dir());
    testServiceShutdownKillsHelper(dir());
    testBounceServiceApplies(dir());
    testBounceServiceDropsEditedProject(dir());
    testBounceServiceFallsBack(dir());
    testFreezeService(dir());
    testFreezeFallsBack(dir());
    fs::remove_all(root);
    std::cout << (g_failures == 0 ? "ALL PASSED\n" : std::to_string(g_failures) + " FAILED\n");
    return g_failures == 0 ? 0 : 1;
}
#endif

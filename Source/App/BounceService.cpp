// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "BounceService.h"

#include "AestraJSON.h"
#include "AestraLog.h"
#include "IO/BounceInPlace.h"
#include "IO/MiniAudioDecoder.h"
#include "JobScratch.h"
#include "Models/ClipRenderService.h"
#include "Models/TrackManager.h"
#include "MuseRenderOffload.h"

#include <atomic>
#include <filesystem>
#include <mutex>

namespace Aestra {

using namespace Audio;
namespace fs = std::filesystem;

struct BounceService::State {
    BounceServiceHooks hooks;
    ClipJobBoard& board;
    std::atomic<bool> stopping{false};
    std::atomic<unsigned> nextJob{0};

    State(BounceServiceHooks h, ClipJobBoard& b) : hooks(std::move(h)), board(b) {}

    void endAll(const std::vector<std::string>& keys) {
        for (const auto& k : keys)
            board.end(k);
    }
};

namespace {

bool sameBounce(const BouncePlan& a, const BouncePlan& b) {
    return a.ok && b.ok && a.channels == b.channels && a.toMaster == b.toMaster && a.spanStart == b.spanStart &&
           a.spanEnd == b.spanEnd && a.freeze == b.freeze;
}

struct StagedBounce {
    bool ok{false};
    std::string error;
    double tailBeats{0};
    std::shared_ptr<AudioBufferData> buffer;
    std::string renderedPath;
};

struct StagedBounceGuard {
    explicit StagedBounceGuard(std::string p) : path(std::move(p)) {}
    std::string path;
    bool released{false};
    ~StagedBounceGuard() {
        if (!released && !path.empty()) {
            std::error_code ec;
            std::filesystem::remove(path, ec);
        }
    }
};

std::string clipIdsJson(const std::vector<ClipInstanceID>& clips, const std::string& file, bool freeze) {
    JSON ids = JSON::array();
    for (const auto& c : clips)
        ids.push(JSON(c.toString()));
    JSON args = JSON::object();
    args.set("clips", ids);
    args.set("file", JSON(file));
    if (freeze)
        args.set("freeze", JSON(true));
    JSON request = JSON::object();
    request.set("id", JSON(1.0));
    request.set("verb", JSON("render_bounce"));
    request.set("args", args);
    return request.toString();
}

} // namespace

BounceService::BounceService(BounceServiceHooks hooks, ClipJobBoard& board)
    : m_state(std::make_shared<State>(std::move(hooks), board)) {}

BounceService::~BounceService() {
    shutdown();
}

void BounceService::shutdown() {
    m_state->stopping.store(true);
}

void BounceService::request(const std::vector<ClipInstanceID>& clips, Done done, bool freeze) {
    const std::shared_ptr<State> state = m_state;
    const auto refuse = [&](const std::string& why) {
        if (state->hooks.notify)
            state->hooks.notify(why);
        if (done) {
            BounceOutcomeInfo info;
            info.error = why;
            done(info);
        }
    };
    if (state->stopping.load())
        return;
    auto tm = state->hooks.trackManager ? state->hooks.trackManager() : nullptr;
    if (!tm) {
        refuse("There is no project to bounce.");
        return;
    }
    const BouncePlan plan = planBounce(*tm, clips, freeze);
    if (!plan.ok) {
        refuse(plan.error);
        return;
    }

    std::vector<std::string> keys;
    for (const auto& c : clips) {
        const std::string key = c.toString();
        if (!state->board.tryBegin(key)) {
            state->endAll(keys);
            refuse("A bounce is already working on these clips.");
            return;
        }
        keys.push_back(key);
    }
    for (const auto& k : keys)
        state->board.setFraction(k, 0.0f, freeze ? "Freezing..." : "Bouncing...");

    // The edit counter the result must still match, taken with the snapshot (same moment, same thread).
    const uint64_t revision = tm->getCommandHistory().mutationCount();
    // The rendered WAV goes to a private folder on DISK, never the system temp folder (often tmpfs, i.e. RAM: a bounce
    // written there fails exactly when memory is tight). The folder goes with the last lambda that holds it.
    auto job = std::make_shared<JobDirectory>();
    if (!job->create(state->hooks.scratchDirectory.empty() ? fs::path() : fs::path(state->hooks.scratchDirectory))) {
        state->endAll(keys);
        refuse("The bounce could not make a working folder (is the disk full?).");
        return;
    }
    const std::string file = (job->path() / "bounce.wav").string();
    const std::string renderRoot = tm->renderRootDirectory();
    std::string baseNameHint = "Clip Bounced";
    if (const Audio::ClipInstance* first = tm->getPlaylistModel().getClip(clips.front()))
        baseNameHint = (first->name.empty() ? std::string("Clip") : first->name) + (freeze ? " Frozen" : " Bounced");

    // Back on the UI thread with the staged result (or its failure). The WAV was decoded and
    // written to its final home on the worker; registration here is metadata only.
    const auto applyOnMain = [state, clips, plan, revision, keys, file, done, job](
                                 StagedBounce staged, const std::shared_ptr<StagedBounceGuard>& guard) {
        std::error_code ec;
        const auto cleanup = [&]() {
            fs::remove(file, ec);
            state->endAll(keys);
        };
        BounceOutcomeInfo info;
        const auto fail = [&](const std::string& why) {
            cleanup();
            info.error = why;
            if (state->hooks.notify)
                state->hooks.notify(why);
            if (done)
                done(info);
        };
        if (state->stopping.load()) {
            cleanup();
            return;
        }
        if (!staged.ok) {
            fail(staged.error);
            return;
        }
        auto tm = state->hooks.trackManager ? state->hooks.trackManager() : nullptr;
        if (!tm) {
            cleanup();
            return;
        }
        bool gone = false;
        for (const auto& c : clips)
            gone = gone || tm->getPlaylistModel().getClip(c) == nullptr;
        if (gone || tm->getCommandHistory().mutationCount() != revision || !sameBounce(planBounce(*tm, clips, plan.freeze), plan)) {
            Log::info("[Bounce] the project changed while the bounce rendered; the result is dropped");
            fail(plan.freeze ? "The project changed while the track was freezing, so it was not frozen. Try again."
                             : "The clips changed while they were bouncing, so the bounce was not applied.");
            return;
        }
        const BounceInPlaceResult applied =
            applyBounce(*tm, clips, plan, std::move(staged.buffer), staged.tailBeats, staged.renderedPath);
        cleanup();
        if (!applied.ok) {
            info.error = applied.error;
            if (state->hooks.notify)
                state->hooks.notify(applied.error);
            if (done)
                done(info);
            return;
        }
        guard->released = true; // the registered clip owns the staged file now
        if (state->hooks.notify)
            state->hooks.notify(plan.freeze ? "Track frozen. Right-click it and choose Unfreeze Track to edit it again."
                                            : "Bounced in place. Undo puts the clips and effects back.");
        if (state->hooks.onApplied)
            state->hooks.onApplied(applied.clip);
        info.ok = true;
        info.clip = applied.clip.toString();
        if (done)
            done(info);
    };

    // Today's path, for when the helper cannot run. It reports through its own toast.
    const auto inApp = [state, clips, keys, done, job, freeze](const std::string& reason) {
        Log::info("[Bounce] rendering in-app: " + reason);
        state->endAll(keys);
        if (state->stopping.load())
            return;
        BounceOutcomeInfo info;
        info.inApp = true;
        if (state->hooks.bounceInApp)
            info = state->hooks.bounceInApp(clips, freeze);
        info.inApp = true;
        if (done)
            done(info);
    };

    if (!state->hooks.offload) {
        inApp("no snapshot runner");
        return;
    }
    MuseRenderOffload::Request req;
    req.line = clipIdsJson(clips, file, freeze);
    req.progress = [state, keys, freeze](float f) {
        const int percent = static_cast<int>(std::clamp(f, 0.0f, 1.0f) * 100.0f);
        for (const auto& k : keys)
            state->board.setFraction(k, f, (freeze ? "Freezing " : "Bouncing ") + std::to_string(percent) + "%");
    };
    req.reply = [state, file, renderRoot, baseNameHint, applyOnMain](std::string response) {
        StagedBounce staged;
        try {
            const JSON parsed = JSON::parse(response);
            if (!parsed.isObject() || !parsed.has("status") || parsed["status"].asString() != "ok") {
                staged.error = parsed.isObject() && parsed.has("message") && parsed["message"].isString()
                                   ? parsed["message"].asString()
                                   : "The bounce could not be rendered.";
                // The verb's answer names a private path; the person needs to know what to do.
                if (staged.error.rfind("cannot write output file", 0) == 0)
                    staged.error = "There wasn't enough disk space to save the audio. Free some space and try again.";
            } else {
                if (parsed.has("result") && parsed["result"].has("tailBeats") &&
                    parsed["result"]["tailBeats"].isNumber())
                    staged.tailBeats = parsed["result"]["tailBeats"].asNumber();
                std::vector<float> samples;
                uint32_t rate = 0, channels = 0;
                if (!decodeAudioFile(file, samples, rate, channels) || samples.empty() || channels != 2) {
                    staged.error = "The bounce could not be read back.";
                } else {
                    auto buffer = std::make_shared<AudioBufferData>();
                    buffer->sampleRate = rate;
                    buffer->numChannels = 2;
                    buffer->numFrames = samples.size() / 2;
                    buffer->interleavedData = std::move(samples);
                    staged.renderedPath =
                        ClipRenderService::writeRenderedFile(*buffer, renderRoot, baseNameHint);
                    if (staged.renderedPath.empty()) {
                        staged.error = "The bounce could not be saved.";
                    } else {
                        staged.buffer = std::move(buffer);
                        staged.ok = true;
                    }
                }
            }
        } catch (...) {
            staged = StagedBounce{};
            staged.error = "The bounce could not be rendered.";
        }
        auto guard = std::make_shared<StagedBounceGuard>(staged.renderedPath);
        if (!state->hooks.postToMain ||
            !state->hooks.postToMain([applyOnMain, staged = std::move(staged), guard]() mutable {
                applyOnMain(std::move(staged), guard);
            }))
            return; // guard removes the staged file: the queued task was discarded
    };
    req.fallback = inApp;
    const auto submitted = state->hooks.offload->submit(std::move(req));
    if (submitted == MuseRenderOffload::SubmitResult::Busy) {
        state->endAll(keys);
        BounceOutcomeInfo info;
        info.error = "Render queue is full; try the bounce again in a moment.";
        if (state->hooks.notify)
            state->hooks.notify(info.error);
        if (done)
            done(info);
    } else if (submitted == MuseRenderOffload::SubmitResult::Refused) {
        inApp("the snapshot runner is not running");
    }
}

} // namespace Aestra

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "DenoiseService.h"

#include "AestraLog.h"
#include "Commands/RenderAudioClipCommand.h"
#include "Commands/RenderedName.h"
#include "Denoise/DenoiseProcessor.h"
#include "DenoiseHelperInstaller.h"
#include "Models/ClipRenderService.h"
#include "Models/TrackManager.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <thread>
#include <vector>

namespace Aestra {

using namespace Audio;

namespace {

std::string keyOf(const ClipInstanceID& id) {
    return id.toString();
}

// What the clip played when Denoise began: the same audio region Reverse reads.
struct RegionIdentity {
    PatternID pattern;
    const AudioBufferData* buffer = nullptr;
    uint64_t startFrame = 0;
    uint64_t frameCount = 0;
    bool operator==(const RegionIdentity& o) const {
        return pattern == o.pattern && buffer == o.buffer && startFrame == o.startFrame && frameCount == o.frameCount;
    }
};

bool resolveIdentity(TrackManager& tm, const ClipInstanceID& id, RegionIdentity& out,
                     std::shared_ptr<const AudioBufferData>* keepAlive) {
    const ClipInstance* clip = tm.getPlaylistModel().getClip(id);
    if (!clip)
        return false;
    ClipRenderService service(tm.getSourceManager(), tm.getPatternManager());
    const auto region = service.resolveClipRegion(*clip, tm.getPlaylistModel().getProjectSampleRate());
    if (!region.isValid())
        return false;
    out.pattern = clip->patternId;
    out.buffer = region.buffer.get();
    out.startFrame = region.startFrame;
    out.frameCount = region.frameCount;
    if (keepAlive)
        *keepAlive = region.buffer;
    return true;
}

std::string megabytesText(uint64_t bytes) {
    return std::to_string(static_cast<unsigned long long>((bytes + 500000ull) / 1000000ull)) + " MB";
}

} // namespace

struct DenoiseService::State : std::enable_shared_from_this<DenoiseService::State> {
    DenoiseServiceHooks hooks;
    ClipJobBoard& board;
    std::atomic<bool> stopping{false};

    struct Worker {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> done;
    };
    std::mutex workersMutex;
    std::vector<Worker> workers;

    State(DenoiseServiceHooks h, ClipJobBoard& b) : hooks(std::move(h)), board(b) {}

    // Owns a worker-written WAV until apply() registers it: if the queued apply task is
    // discarded at shutdown, the file still goes away with the guard.
    struct StagedFileGuard {
        explicit StagedFileGuard(std::string p) : path(std::move(p)) {}
        std::string path;
        bool released{false};
        ~StagedFileGuard() {
            if (!released && !path.empty()) {
                std::error_code ec;
                std::filesystem::remove(path, ec);
            }
        }
    };

    DenoiseHelperAsset pinnedAsset() const {
        return hooks.helperAsset.name.empty() ? denoiseHelperAssetForThisPlatform() : hooks.helperAsset;
    }

    std::string storagePath() const {
        return hooks.helperStoragePath.empty() ? denoiseHelperStoragePath() : hooks.helperStoragePath;
    }

    // UI thread: end the job, say how it went.
    void finish(const std::string& key, const Done& done, DenoiseOutcomeInfo info, bool toast) {
        board.end(key);
        info.clipKey = key;
        if (toast && !info.ok && !info.declined && !info.error.empty() && hooks.notify)
            hooks.notify(info.error);
        if (done)
            done(info);
    }

    void reapFinishedWorkers() {
        std::lock_guard<std::mutex> lock(workersMutex);
        for (auto it = workers.begin(); it != workers.end();) {
            if (it->done->load()) {
                if (it->thread.joinable())
                    it->thread.join();
                it = workers.erase(it);
            } else {
                ++it;
            }
        }
    }

    // Worker thread: the helper's path (downloading it if needed), or an error sentence.
    std::string obtainHelper(const std::string& key, std::string& error) {
        const char* overridePath = std::getenv("AESTRA_DEEPFILTER_PATH");
        if (std::string installed = denoiseInstalledHelperPath();
            !installed.empty() && overridePath && *overridePath)
            return installed; // the developer override: no download, no pin check
        const DenoiseHelperAsset asset = pinnedAsset();
        const std::string path = storagePath();
        if (asset.name.empty()) {
            error = denoiseUnavailableReason();
            return {};
        }
        if (std::string ok = verifiedStoredHelper(asset, path); !ok.empty())
            return ok;

        board.setFraction(key, 0.0f, "Downloading 0%");
        std::unique_ptr<License::IHttpTransport> transport =
            hooks.makeTransport ? hooks.makeTransport() : License::createDefaultHttpTransport();
        if (!transport) {
            error = "Denoise could not download its helper. Check your connection and try again.";
            return {};
        }
        int lastPercent = -1;
        const DenoiseInstallResult installed =
            installDenoiseHelper(*transport, hooks.updateBaseUrl, asset, path, [&](uint64_t done, uint64_t total) {
                if (stopping.load())
                    return false;
                const uint64_t whole = total > 0 ? total : asset.size;
                const float f =
                    whole > 0 ? std::clamp(static_cast<float>(done) / static_cast<float>(whole), 0.0f, 1.0f) : 0.0f;
                const int percent = static_cast<int>(f * 100.0f);
                if (percent != lastPercent) {
                    lastPercent = percent;
                    board.setFraction(key, f, "Downloading " + std::to_string(percent) + "%");
                }
                return true;
            });
        if (!installed.ok) {
            error = installed.error;
            return {};
        }
        return installed.path;
    }

    // UI thread: the worker finished. Apply or drop.
    void apply(const std::string& key, const ClipInstanceID& clipId, const RegionIdentity& began,
               DenoiseOutcome outcome, const Done& done, const std::shared_ptr<StagedFileGuard>& stagedGuard) {
        const auto dropRenderedFile = [&outcome]() {
            if (!outcome.renderedPath.empty()) {
                std::error_code ec;
                std::filesystem::remove(outcome.renderedPath, ec);
            }
        };
        DenoiseOutcomeInfo info;
        if (stopping.load()) {
            dropRenderedFile();
            board.end(key);
            return;
        }
        if (!outcome.ok) {
            info.error = outcome.error;
            finish(key, done, info, true);
            return;
        }
        auto tm = hooks.trackManager ? hooks.trackManager() : nullptr;
        RegionIdentity now;
        if (!tm || !tm->getPlaylistModel().getClip(clipId)) {
            Log::info("[Denoise] the clip was deleted while it ran; the result is dropped");
            dropRenderedFile();
            info.error = "The clip was removed while Denoise ran.";
            finish(key, done, info, false);
            return;
        }
        if (hooks.beforeApply)
            hooks.beforeApply(clipId);
        if (!resolveIdentity(*tm, clipId, now, nullptr) || !(now == began)) {
            Log::info("[Denoise] the clip's audio changed while it ran; the result is dropped");
            dropRenderedFile();
            info.error = "The clip changed while Denoise ran, so its result was not applied.";
            finish(key, done, info, true);
            return;
        }
        auto command =
            std::make_shared<DenoiseAudioClipCommand>(*tm, clipId, std::move(outcome.buffer), outcome.renderedPath);
        tm->getCommandHistory().pushAndExecute(command);
        if (!command->isUndoable()) {
            dropRenderedFile();
            info.error = "Denoise could not save the cleaned clip.";
            finish(key, done, info, true);
            return;
        }
        if (stagedGuard)
            stagedGuard->released = true; // the registered clip owns the file now
        if (hooks.onApplied)
            hooks.onApplied(clipId);
        info.ok = true;
        finish(key, done, info, false);
    }

    void startWorker(const std::shared_ptr<State>& self, ClipInstanceID clipId, RegionIdentity began,
                     std::shared_ptr<const AudioBufferData> keepAlive, float attenuationDb,
                     const std::string& renderRoot, const std::string& baseName, Done done) {
        reapFinishedWorkers();
        auto finished = std::make_shared<std::atomic<bool>>(false);
        std::unique_lock<std::mutex> lock(workersMutex);
        workers.push_back(Worker{});
        Worker& worker = workers.back();
        worker.done = finished;
        try {
            worker.thread = std::thread([self, clipId, began, keepAlive, attenuationDb, renderRoot, baseName, done,
                                         finished]() noexcept {
                const std::string key = keyOf(clipId);
                DenoiseOutcome outcome;
                try {
                    std::string helperError;
                    const std::string helper = self->obtainHelper(key, helperError);
                    if (helper.empty()) {
                        outcome.error = helperError.empty() ? "Denoise's helper is not available." : helperError;
                    } else if (!self->stopping.load()) {
                        auto input = ClipRenderService::extractRegion(*keepAlive, began.startFrame, began.frameCount);
                        if (!input) {
                            outcome.error = "There is no audio in this clip to clean up.";
                        } else {
                            self->board.setFraction(key, 0.0f, "Denoising\xE2\x80\xA6");
                            DenoiseOptions options;
                            options.attenuationDb = attenuationDb;
                            options.helperPath = helper;
                            options.stop = &self->stopping;
                            // Real progress: finished chunks / chunks, polled from the helper's output folder.
                            options.progress = [self, key](float f, bool real) {
                                self->board.setFraction(
                                    key, f, real ? "Denoising " + std::to_string(static_cast<int>(f * 100.0f)) + "%"
                                                 : std::string("Denoising\xE2\x80\xA6"));
                            };
                            if (self->hooks.denoiseScratchRoot.size())
                                options.scratchRoot = self->hooks.denoiseScratchRoot;
                            outcome = denoiseBuffer(*input, options);
                            if (outcome.ok) {
                                // The WAV write lands here on the worker, never on the UI thread.
                                outcome.renderedPath =
                                    ClipRenderService::writeRenderedFile(*outcome.buffer, renderRoot, baseName);
                                if (outcome.renderedPath.empty()) {
                                    outcome.ok = false;
                                    outcome.error = "Denoise could not save the cleaned clip.";
                                    outcome.buffer.reset();
                                }
                            }
                        }
                    }
                } catch (...) {
                    outcome = DenoiseOutcome{};
                    outcome.error = "Denoise failed unexpectedly.";
                }
                auto holder = std::make_shared<DenoiseOutcome>(std::move(outcome));
                auto stagedGuard = std::make_shared<StagedFileGuard>(holder->renderedPath);
                const bool queued = self->hooks.postToMain && !self->stopping.load() &&
                                    self->hooks.postToMain([self, key, clipId, began, holder, stagedGuard, done]() {
                                        self->apply(key, clipId, began, std::move(*holder), done, stagedGuard);
                                    });
                if (!queued) {
                    self->board.end(key); // shutting down: nothing is left to tell
                    if (holder && !holder->renderedPath.empty()) {
                        std::error_code ec;
                        std::filesystem::remove(holder->renderedPath, ec);
                    }
                }
                finished->store(true);
            });
        } catch (...) {
            workers.pop_back();
            lock.unlock();
            DenoiseOutcomeInfo info;
            info.error = "Denoise could not start its worker.";
            finish(keyOf(clipId), done, info, true);
            finished->store(true);
        }
    }
};

DenoiseService::DenoiseService(DenoiseServiceHooks hooks, ClipJobBoard& board)
    : m_state(std::make_shared<State>(std::move(hooks), board)) {}

DenoiseService::~DenoiseService() {
    shutdown();
}

std::string DenoiseService::downloadQuestion() {
    return "Denoise needs a one-time " + megabytesText(denoiseHelperDownloadBytes()) + " download. Download now?";
}

void DenoiseService::request(ClipInstanceID clip, float attenuationDb, Done done) {
    const std::shared_ptr<State> state = m_state;
    const std::string key = keyOf(clip);
    const auto refuse = [&](const std::string& why, bool toast) {
        DenoiseOutcomeInfo info;
        info.error = why;
        info.clipKey = key;
        if (toast && state->hooks.notify)
            state->hooks.notify(why);
        if (done)
            done(info);
    };
    if (state->stopping.load())
        return;
    if (const std::string why = state->hooks.helperAsset.name.empty() ? denoiseUnavailableReason() : std::string();
        !why.empty() && !std::getenv("AESTRA_DEEPFILTER_PATH")) {
        refuse(why, true);
        return;
    }
    auto tm = state->hooks.trackManager ? state->hooks.trackManager() : nullptr;
    RegionIdentity began;
    std::shared_ptr<const AudioBufferData> keepAlive;
    if (!tm || !resolveIdentity(*tm, clip, began, &keepAlive)) {
        refuse("This clip has no audio to clean up.", true);
        return;
    }
    if (!state->board.tryBegin(key)) {
        refuse("Denoise is already working on this clip.", false);
        return;
    }
    const float atten =
        std::isfinite(attenuationDb) ? std::clamp(attenuationDb, 0.0f, 100.0f) : kDefaultDenoiseAttenuationDb;
    const std::string renderRoot = tm->renderRootDirectory();
    std::string baseName;
    {
        ClipRenderService nameService(tm->getSourceManager(), tm->getPatternManager());
        if (const ClipInstance* clipPtr = tm->getPlaylistModel().getClip(clip)) {
            const auto region = nameService.resolveClipRegion(*clipPtr, tm->getPlaylistModel().getProjectSampleRate());
            baseName = renderedName(region.name.empty() ? clipPtr->name : region.name, "Denoised", false);
        }
    }
    state->board.setFraction(key, 0.0f, "Denoising\xE2\x80\xA6");

    // The one-time download is asked about once, before anything is fetched. A developer override or a helper that is
    // already stored (same size as the pin) needs no question.
    bool needsDownload = false;
    if (!std::getenv("AESTRA_DEEPFILTER_PATH")) {
        const DenoiseHelperAsset asset = state->pinnedAsset();
        std::error_code ec;
        const std::string path = state->storagePath();
        needsDownload = path.empty() || !std::filesystem::is_regular_file(path, ec) ||
                        std::filesystem::file_size(path, ec) != asset.size;
    }
    const auto go = [state, clip, began, keepAlive, atten, renderRoot, baseName, done]() {
        state->startWorker(state, clip, began, keepAlive, atten, renderRoot, baseName, done);
    };
    if (!needsDownload || !state->hooks.confirm) {
        go();
        return;
    }
    state->hooks.confirm("Denoise", downloadQuestion(), "Download", [state, key, done, go](bool yes) {
        if (state->stopping.load()) {
            state->board.end(key);
            return;
        }
        if (!yes) {
            DenoiseOutcomeInfo info;
            info.declined = true;
            state->finish(key, done, info, false);
            return;
        }
        go();
    });
}

void DenoiseService::shutdown() {
    m_state->stopping.store(true);
    std::vector<State::Worker> workers;
    {
        std::lock_guard<std::mutex> lock(m_state->workersMutex);
        workers.swap(m_state->workers);
    }
    for (auto& worker : workers)
        if (worker.thread.joinable())
            worker.thread.join();
}

} // namespace Aestra

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The app's side of FD-105 / FD-106: Denoise and Bounce in Place run off the UI thread, and the control that was
// pressed is the progress bar. This wires the services to the window (toast, confirmation dialog, main-thread queue),
// to the clip views (ClipJobUiHooks) and to Muse (denoise_clip, bounce_in_place answered through deferred replies).
#include "AestraApp.h"
#include "AestraJSON.h"
#include "AestraRootComponent.h"
#include "ConfirmationDialog.h"
#include "Denoise/DenoiseProcessor.h"
#include "DenoiseHelperInstaller.h"
#include "JobScratch.h"
#include "Models/TrackManager.h"

#include <cstdlib>

using namespace Aestra;

namespace {

JSON museReply(double id, const std::string& verb, bool ok, const std::string& message, JSON result = JSON::object()) {
    JSON response = JSON::object();
    response.set("id", JSON(id));
    response.set("verb", JSON(verb));
    if (ok) {
        response.set("status", JSON("ok"));
        response.set("result", std::move(result));
    } else {
        response.set("status", JSON("execution_error"));
        response.set("message", JSON(message));
    }
    return response;
}

double requestId(const JSON& request) {
    return request.isObject() && request.has("id") && request["id"].isNumber() ? request["id"].asNumber() : 0.0;
}

} // namespace

void AestraApp::installClipJobs() {
    if (m_clipJobBoard || !m_content)
        return;
    m_clipJobBoard = std::make_unique<ClipJobBoard>();
    sweepStaleJobDirectories(); // job folders a crashed run left behind (older than a day)
    ensureMuseRenderOffload();

    const auto toast = [this](const std::string& message) {
        if (m_content)
            m_content->showToast(message);
    };
    const auto tracks = [this]() { return m_content ? m_content->getTrackManager() : nullptr; };
    const auto post = [this](std::function<void()> task) { return enqueueMainThreadTask(std::move(task)); };

    DenoiseServiceHooks denoise;
    denoise.postToMain = post;
    denoise.trackManager = tracks;
    denoise.notify = toast;
    denoise.onApplied = [this](Audio::ClipInstanceID clip) {
        if (m_content)
            m_content->clipJobApplied(clip);
    };
    denoise.beforeApply = [this](Audio::ClipInstanceID clip) {
        if (m_content)
            m_content->finalizeClipEditorGesture(clip);
    };
    denoise.confirm = [this](const std::string& title, const std::string& message, const std::string& confirmLabel,
                             std::function<void(bool)> answer) {
        if (!answer)
            return;
        if (m_windowManager)
            ensureSettingsAndDialogs(); // the confirmation dialog is built with the others
        auto dialog = m_windowManager ? m_windowManager->getConfirmationDialog() : nullptr;
        if (!dialog) {
            answer(false); // no surface to ask on: do not download unasked
            return;
        }
        if (dialog->isDialogVisible()) {
            answer(false); // a question is already open: decline rather than replace its callback
            return;
        }
        if (auto* root = m_windowManager->getRootComponent()) {
            dialog->setBounds(root->getBounds());
            root->removeChild(dialog);
            root->addChild(dialog);
        }
        dialog->showConfirm(title, message, confirmLabel, [answer](Aestra::DialogResponse response) {
            answer(response == Aestra::DialogResponse::Confirm);
        });
    };
    m_denoise = std::make_unique<DenoiseService>(std::move(denoise), *m_clipJobBoard);

    BounceServiceHooks bounce;
    bounce.postToMain = post;
    bounce.trackManager = tracks;
    bounce.notify = toast;
    bounce.onApplied = [this](Audio::ClipInstanceID clip) {
        if (m_content)
            m_content->clipJobApplied(clip);
    };
    bounce.bounceInApp = [this](const std::vector<Audio::ClipInstanceID>& clips, bool freeze) -> BounceOutcomeInfo {
        BounceOutcomeInfo info;
        info.inApp = true;
        if (!m_content)
            return info;
        const auto result = m_content->bounceClipsInPlaceBlocking(clips, freeze);
        info.ok = result.ok;
        info.error = result.error;
        if (result.clip.isValid())
            info.clip = result.clip.toString();
        return info;
    };
    bounce.offload = m_museRenderOffload.get();
    m_bounce = std::make_unique<BounceService>(std::move(bounce), *m_clipJobBoard);

    ClipJobUiHooks ui;
    ClipJobBoard* board = m_clipJobBoard.get();
    DenoiseService* denoiseService = m_denoise.get();
    BounceService* bounceService = m_bounce.get();
    ui.status = [board](Audio::ClipInstanceID clip) { return board->get(clip.toString()); };
    ui.denoise = [denoiseService](Audio::ClipInstanceID clip) {
        denoiseService->request(clip, Audio::kDefaultDenoiseAttenuationDb);
    };
    ui.bounce = [bounceService](const std::vector<Audio::ClipInstanceID>& clips) { bounceService->request(clips); };
    ui.freeze = [bounceService](const std::vector<Audio::ClipInstanceID>& clips) {
        bounceService->request(clips, nullptr, true);
    };
    ui.denoiseUnavailable = []() {
        return std::getenv("AESTRA_DEEPFILTER_PATH") ? std::string() : denoiseUnavailableReason();
    };
    m_content->setClipJobHooks(std::move(ui));
}

void AestraApp::installMuseClipJobVerbs() {
    if (!m_museService)
        return;
    installClipJobs();
    if (!m_denoise || !m_bounce)
        return;
    DenoiseService* denoiseService = m_denoise.get();
    BounceService* bounceService = m_bounce.get();

    // Anything these handlers cannot make sense of is left to handleRequest, which owns every error response.
    m_museService->setDeferredVerbHandler(
        "denoise_clip", [this, denoiseService](const std::string& line, Audio::MuseService::Reply reply) -> bool {
            const JSON request = JSON::parse(line);
            if (!request.has("args") || !request["args"].isObject() || !request["args"].has("clip") ||
                !request["args"]["clip"].isString())
                return false;
            const JSON& args = request["args"];
            const auto clip = Audio::ClipInstanceID::fromString(args["clip"].asString());
            auto tm = m_content ? m_content->getTrackManager() : nullptr;
            if (!clip.isValid() || !tm || !tm->getPlaylistModel().getClip(clip))
                return false;
            float attenuation = Audio::kDefaultDenoiseAttenuationDb;
            if (args.has("attenuation")) {
                if (!args["attenuation"].isNumber() || args["attenuation"].asNumber() < 0.0 ||
                    args["attenuation"].asNumber() > 100.0)
                    return false;
                attenuation = static_cast<float>(args["attenuation"].asNumber());
            }
            const double id = requestId(request);
            denoiseService->request(clip, attenuation, [reply, id, clip](const DenoiseOutcomeInfo& info) {
                JSON result = JSON::object();
                result.set("clip", JSON(clip.toString()));
                result.set("undoable", JSON(true));
                const std::string why = info.declined ? "The person declined Denoise's one-time download." : info.error;
                reply(museReply(id, "denoise_clip", info.ok, why, std::move(result)).toString());
            });
            return true;
        });

    m_museService->setDeferredVerbHandler(
        "bounce_in_place", [this, bounceService](const std::string& line, Audio::MuseService::Reply reply) -> bool {
            const JSON request = JSON::parse(line);
            if (!request.has("args") || !request["args"].isObject() || !request["args"].has("clips") ||
                !request["args"]["clips"].isArray() || request["args"]["clips"].size() == 0)
                return false;
            auto tm = m_content ? m_content->getTrackManager() : nullptr;
            std::vector<Audio::ClipInstanceID> clips;
            const JSON& list = request["args"]["clips"];
            for (size_t i = 0; i < list.size(); ++i) {
                if (!list[i].isString())
                    return false;
                const auto clip = Audio::ClipInstanceID::fromString(list[i].asString());
                if (!clip.isValid() || !tm || !tm->getPlaylistModel().getClip(clip))
                    return false;
                clips.push_back(clip);
            }
            const double id = requestId(request);
            bounceService->request(clips, [reply, id](const BounceOutcomeInfo& info) {
                JSON result = JSON::object();
                result.set("clip", JSON(info.clip));
                result.set("undoable", JSON(true));
                result.set("renderedBy", JSON(info.inApp ? "in-app" : "snapshot"));
                reply(museReply(id, "bounce_in_place", info.ok, info.error, std::move(result)).toString());
            });
            return true;
        });
}

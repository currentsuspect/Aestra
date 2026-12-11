// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// DenoiseService — SPEC-030 / FD-105, FD-106: Denoise a clip without ever holding up the window.
//
//   request()  UI thread: claim the clip (one job per clip), ask once about the one-time download if the helper is not
//              there, then hand the clip's audio region to a worker.
//   worker     get the helper (verify the stored copy, or download it, with progress), run it (Denoise::denoiseBuffer),
//              then hop back to the UI thread through postToMain.
//   apply      UI thread: if the clip is still there and still plays the same audio, push DenoiseAudioClipCommand (the
//              undo step) and tell the app; if it was deleted or its source changed meanwhile, drop the result with a
//              log line. Nothing is ever applied to a clip that moved.
//
// Progress is on the ClipJobBoard, which the pressed button, the context-menu row and the clip itself read each frame.

#include "ClipJobBoard.h"
#include "DenoiseHelperInstaller.h"
#include "HttpTransport.h"
#include "Models/ClipInstance.h"

#include <atomic>
#include <functional>
#include <memory>
#include <string>

namespace Aestra {

namespace Audio {
class TrackManager;
}

struct DenoiseServiceHooks {
    /// Any thread. Queue a task onto the UI thread; false if it cannot be queued (shutting down).
    std::function<bool(std::function<void()>)> postToMain;
    /// UI thread. The open project's tracks.
    std::function<std::shared_ptr<Audio::TrackManager>()> trackManager;
    /// UI thread. One plain line for the person (the app's toast).
    std::function<void(const std::string&)> notify;
    /// UI thread. A yes/no question with a confirm button label (the app's confirmation dialog).
    std::function<void(const std::string& title, const std::string& message, const std::string& confirmLabel,
                       std::function<void(bool)> answer)>
        confirm;
    /// UI thread. After the command was pushed: re-open the clip in the editor, refresh the timeline.
    std::function<void(Audio::ClipInstanceID)> onApplied;
    /// UI thread. Before the command is pushed: commit any pending editor gesture against the
    /// pre-edit audio, so the gesture's recorded edits cannot land on the denoised result.
    std::function<void(Audio::ClipInstanceID)> beforeApply;
    /// Any thread. A fresh transport for the download. Default: the app's HTTP transport.
    std::function<std::unique_ptr<License::IHttpTransport>()> makeTransport;
    std::string updateBaseUrl = "https://update.aestra.studio";
    /// Where the stored helper lives; empty = denoiseHelperStoragePath().
    std::string helperStoragePath;
    /// The pinned asset; empty name = denoiseHelperAssetForThisPlatform(). (Tests pin a stand-in.)
    DenoiseHelperAsset helperAsset;
    /// Where job folders go; empty = the disk cache folder (JobScratch.h). Tests point it at their own.
    std::string denoiseScratchRoot;
};

struct DenoiseOutcomeInfo {
    bool ok = false;
    bool declined = false; ///< the person said no to the download: not an error worth a message
    std::string error;
    std::string clipKey;
};

class DenoiseService {
public:
    using Done = std::function<void(const DenoiseOutcomeInfo&)>; ///< UI thread, exactly once

    DenoiseService(DenoiseServiceHooks hooks, ClipJobBoard& board);
    ~DenoiseService();
    DenoiseService(const DenoiseService&) = delete;
    DenoiseService& operator=(const DenoiseService&) = delete;

    /// UI thread. Denoise @p clip at @p attenuationDb (0..100). @p done is called once when it ends either way.
    void request(Audio::ClipInstanceID clip, float attenuationDb, Done done = nullptr);

    /// Kill any helper, join the workers, drop what is still owed. Idempotent; call before the app's session goes away.
    void shutdown();

    /// "Denoise needs a one-time 36 MB download. Download now?" for the asset this machine would fetch.
    static std::string downloadQuestion();

private:
    struct State;
    std::shared_ptr<State> m_state;
};

} // namespace Aestra

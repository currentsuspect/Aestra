// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// MuseRenderOffload — FD-104: renders asked of the running app come from a snapshot.
//
// render_song, verify_render and render_pattern used to run on the UI thread and take
// over the live engine, so the owner's window froze for the length of every agent
// bounce. This runner is the MuseService render offload the app registers: on the UI
// thread it writes a snapshot of the live session, then a worker thread starts
//
//     MuseRepl --project <snapshot> [--asset-base <dir>] --sample-rate <hz>
//
// beside the app binary, hands it the same request line and returns its answer
// (with "renderedBy":"snapshot"). If the helper is missing, the platform cannot start
// one yet (Windows), or the snapshot loads with missing assets or plugins, the render
// runs in-app as before and the result says "renderedBy":"in-app" and why.

#include "Commands/MuseService.h"
#include "Plugin/PluginHost.h"

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <string>

namespace Aestra {

struct MuseRenderOffloadHooks {
    /// UI thread. Serialise the live session the way autosave does; false = could not.
    std::function<bool(std::string& outContents)> snapshot;
    /// UI thread. The live out-of-process plugin instances a snapshot must capture state from.
    /// Set together with snapshotWithPluginStates to capture plugin state on a worker thread
    /// instead of parking this thread on out-of-process state requests (#1548).
    std::function<std::vector<Audio::PluginInstancePtr>()> collectPluginStateTargets;
    /// UI thread. Serialise the live session serving out-of-process plugin state from a
    /// pre-capture; false = could not (including a failed or missing pre-capture).
    std::function<bool(const Audio::PluginStatePreCapture& captured, std::string& outContents)>
        snapshotWithPluginStates;
    /// UI thread. The open project's file, or empty for an unsaved session.
    std::function<std::string()> projectPath;
    /// UI thread. The engine's sample rate, handed to the helper.
    std::function<uint32_t()> sampleRate;
    /// UI thread. Live master DSP the helper must render with (FD-104 parity): unset = helper defaults.
    std::function<bool()> safetyLimiterEnabled;
    std::function<bool()> dcRemovalEnabled;
    /// UI thread. The current document generation, bumped whenever the session is replaced
    /// (project load, Take switch). A fallback queued under an older generation must not
    /// render against the new session; 0/unset disables the check.
    std::function<uint64_t()> documentGeneration;
    /// UI thread. Monotonic edit revision of the live document; the async capture
    /// path falls back in-app when it moves during capture, so plugin state and
    /// session state always come from one moment. Unset = no check.
    std::function<uint64_t()> editRevision;
    /// Any thread. Queue a task onto the UI thread; false if it cannot be queued.
    std::function<bool(std::function<void()>)> postToMain;
    /// UI thread. The in-app render: service.handleRequest(line).
    std::function<std::string(const std::string& line)> renderInApp;
};

class MuseRenderOffload {
public:
    explicit MuseRenderOffload(MuseRenderOffloadHooks hooks,
                               std::chrono::milliseconds jobTimeout = std::chrono::minutes(15));
    ~MuseRenderOffload();

    MuseRenderOffload(const MuseRenderOffload&) = delete;
    MuseRenderOffload& operator=(const MuseRenderOffload&) = delete;

    /// One request for a snapshot helper. FD-106: also used by Bounce in Place, which needs the progress and a
    /// fallback that is not "run the same request in-app".
    struct Request {
        std::string line;                                   ///< the JSON request line for MuseRepl
        Audio::MuseService::Reply reply;                    ///< called exactly once, with the helper's answer (any thread)
        std::function<void(float)> progress;                ///< optional, worker thread: {"progress": x} lines
        /// UI thread. Called instead of `reply` when the snapshot path cannot run (no helper, Windows, a snapshot that
        /// loads with missing assets or plugins, could not be written). Required.
        std::function<void(const std::string& reason)> fallback;
        /// Document generation captured with the snapshot; a delayed fallback must not run against a
        /// replaced session. ~0 (the default) means capture from the hook at submit time.
        uint64_t documentGeneration{~uint64_t{0}};
        /// Muse hook requests answer a full job queue with a correlated busy error; other submitters
        /// prefer a false return so their own fallback runs instead.
        bool replyBusyWhenFull{false};
    };

    enum class SubmitResult {
        Accepted, ///< taken: the worker (or an immediate fallback) owns the reply
        Busy,     ///< refused because every job slot is taken; nothing was called
        Refused,  ///< not taken: shutting down, or the request has no fallback
    };

    /// Start @p request. Busy/Refused guarantee nothing will be called.
    SubmitResult submit(Request request);

    /// The function to hand to MuseService::setRenderOffload. Valid while this lives.
    Audio::MuseService::RenderOffload hook();

    /// Kill every helper (SIGTERM, then SIGKILL) and join the workers. Idempotent;
    /// replies still owed are dropped. Call before the app's service goes away.
    void shutdown();

    /// $AESTRA_MUSE_REPL_PATH, else MuseRepl beside the running binary.
    static std::string helperPath();

    /// Adds "renderedBy" (and "renderFallback" when @p fallbackReason is non-empty) to
    /// the "result" of an ok response. Error responses and non-JSON pass through untouched.
    static std::string annotate(const std::string& response, const std::string& renderedBy,
                                const std::string& fallbackReason = "");

private:
    struct State;
    static SubmitResult submitRequest(const std::shared_ptr<State>& state, Request request);
    std::shared_ptr<State> m_state;
};

} // namespace Aestra

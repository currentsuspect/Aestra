// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Commands/HostVerbRegistry.h"
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace Aestra {
namespace Audio {

class AudioEngine;
class TrackManager;

/**
 * @brief Muse's structured machine interface: one JSON request in, one JSON
 *        response out.
 *
 * This is the single surface every external driver (CLI, socket, local model,
 * tests, future in-app chat) talks through — nothing should reach past it to
 * command objects or engine internals.
 *
 * Request:  {"id": 42, "verb": "set_bpm", "args": {"value": 142}}
 * Response: {"id": 42, "status": "ok", "verb": "set_bpm",
 *            "result": {...}, "executionMs": 0.18}
 *
 * - Mutation verbs run through the MuseGrammar schema validation, the
 *   CommandRegistry factories, and CommandHistory — every mutation is
 *   undoable and identical to the equivalent UI edit.
 * - Query verbs (get_transport, list_tracks, list_clips, get_session_state)
 *   are read-only, never touch history, and return stable IDs so an agent
 *   never has to infer object identity across edits.
 * - handleRequest never throws; malformed input comes back as a
 *   status:"parse_error" response.
 */
class MuseService {
public:
    MuseService(TrackManager* trackManager, AudioEngine* engine);

    /** @brief Process one JSON request line and return the JSON response. */
    std::string handleRequest(const std::string& requestJson);

    /** @brief Delivers one response line; the offload owns calling it exactly once. */
    using Reply = std::function<void(std::string)>;

    /**
     * @brief Hands a render request to somewhere that is not the caller's thread (FD-104).
     *
     * Called on the thread that called handleRequestDeferred() with the verb and the
     * raw request line. Return true to take the request: the offload then calls
     * @p reply exactly once, possibly from another thread, and handleRequestDeferred()
     * does nothing more. Return false and the request runs in-process as usual.
     */
    using RenderOffload =
        std::function<bool(const std::string& verb, const std::string& line, Reply reply)>;

    /**
     * @brief Verbs the host answers later, off the caller's thread (FD-105, FD-106: denoise_clip, bounce_in_place).
     *
     * Called by handleRequestDeferred() on the caller's thread with the raw request line. Return true to take it: the
     * handler then calls @p reply exactly once, possibly from another thread. Return false to run it in-process
     * (handleRequest), which is what a headless host like MuseRepl does for these verbs.
     */
    using DeferredVerbHandler = std::function<bool(const std::string& line, Reply reply)>;
    void setDeferredVerbHandler(const std::string& verb, DeferredVerbHandler handler) {
        if (handler)
            m_deferredVerbs[verb] = std::move(handler);
        else
            m_deferredVerbs.erase(verb);
    }

    /**
     * @brief Long renders report 0..1 progress here (MuseRepl prints {"progress": x} lines for the app to show).
     * Called on the thread handling the request, at most about once per percent.
     */
    void setProgressSink(std::function<void(float)> sink) { m_progressSink = std::move(sink); }

    /** @brief Install (or clear, with an empty function) the render offload. */
    void setRenderOffload(RenderOffload offload) { m_renderOffload = std::move(offload); }

    /**
     * @brief handleRequest() for hosts that can take the answer later.
     *
     * render_song, verify_render, render_pattern and render_bounce go to the render offload when
     * one is set and takes them; verbs with a deferred handler go there; everything else, and every request the offload
     * declines, is answered at once through @p reply(handleRequest(line)).
     */
    void handleRequestDeferred(const std::string& requestJson, Reply reply);

    /**
     * @brief Attach an engine to a track manager the way the app does.
     *
     * Headless hosts (MuseRepl, tests) must wire the same five links
     * AestraContent wires — unit manager, pattern playback engine, continuous
     * params, channel slot map, and the transport command sink — or units
     * render silence and transport commands never reach the engine.
     * Both objects must outlive the wiring (the sink captures raw pointers).
     */
    static void wireHeadlessEngine(const std::shared_ptr<TrackManager>& trackManager,
                                   AudioEngine& engine);

    /// Helper-process only (MuseRepl --staging-file): the exact staging path the parent
    /// offload owns for its render, so it can remove an unfinished WAV after killing the
    /// helper. Empty (the default) stages under a random name beside each destination.
    static void setHelperStagingFile(std::string path);

    /**
     * @brief The seam the application registers its capabilities into.
     *
     * MuseService cannot reach the UI layer — the dependency runs the other
     * way. The host calls this during startup to register `settings.*`,
     * `view.*`, `browser.*`, `dialog.*` and `project.*` verbs; MuseService
     * only ever sees a name, an argument schema and a callable. See
     * HostVerbRegistry.h for why this is a typed registry rather than a
     * generic (name, function) escape hatch.
     */
    HostVerbRegistry& hostVerbs() { return m_hostVerbs; }
    const HostVerbRegistry& hostVerbs() const { return m_hostVerbs; }

    /**
     * @brief Declare that requests run where the host's UI thread lives.
     *
     * Default false, so a headless process refuses UI-affine host verbs with
     * a reason instead of running host code on a thread that does not own the
     * state it touches. The in-app socket server executes requests from the
     * main-thread pump, so AestraApp sets this true.
     */
    void setHostUiThreadAvailable(bool available) { m_hostUiThreadAvailable = available; }
    bool hostUiThreadAvailable() const { return m_hostUiThreadAvailable; }

    /**
     * @brief Publish the application-owned result of the latest project load attempt.
     *
     * The application maps ProjectSerializer::LoadResult into this protocol
     * payload because AestraAudio must not depend on Source/. A new/blank
     * project clears it; beginning or completing another load replaces it.
     */
    void setProjectLoadReport(JSON report) { m_projectLoadReport = std::move(report); }
    void clearProjectLoadReport() { m_projectLoadReport.reset(); }

    /**
     * @brief Let the host pause its live audio stream around offline renders.
     *
     * An offline render pumps AudioEngine::processBlock on the calling thread.
     * In the running app the device callback pumps the same engine at the
     * same time, and the two interleave: the same render came out with peaks
     * from -2 to +3.3 dBFS. The app's Export, Bounce and Versions paths all
     * stop the device stream first; Muse renders must too. @p pause returns
     * whether a stream was running (so it is resumed only then); @p resume
     * restarts it. Headless processes have no stream and set nothing.
     */
    void setOfflineRenderStreamHooks(std::function<bool()> pause, std::function<void()> resume) {
        m_pauseStreamForRender = std::move(pause);
        m_resumeStreamAfterRender = std::move(resume);
    }

private:
    TrackManager* m_trackManager = nullptr;
    AudioEngine* m_engine = nullptr;
    HostVerbRegistry m_hostVerbs;
    bool m_hostUiThreadAvailable = false;
    std::optional<JSON> m_projectLoadReport;
    std::function<bool()> m_pauseStreamForRender;
    std::function<void()> m_resumeStreamAfterRender;
    RenderOffload m_renderOffload;
    std::map<std::string, DeferredVerbHandler> m_deferredVerbs;
    std::function<bool(const std::string&)> m_hasDeferredVerb = [this](const std::string& verb) {
        return m_deferredVerbs.count(verb) > 0;
    };
    std::function<void(float)> m_progressSink;
};

} // namespace Audio
} // namespace Aestra

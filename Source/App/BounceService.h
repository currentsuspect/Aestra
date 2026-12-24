// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// BounceService — FD-106: Bounce in Place renders off the UI thread, and the live audio is never stopped.
//
//   request()  UI thread: plan the bounce (the same checks as before), write nothing yet, ask MuseRenderOffload to run
//              `render_bounce` in a MuseRepl on a SNAPSHOT of the session. Its {"progress": x} lines go on the
//              ClipJobBoard, which the pressed menu row (and the clips themselves) draw.
//   apply      UI thread, when the helper answers: if nothing was edited meanwhile (the command history is where it
//   was)
//              and the plan is still the same, read the WAV and push BounceInPlaceCommand (one undo step). Otherwise
//              drop the result with a plain toast.
//   fallback   no helper, no snapshot, an unloadable snapshot, or Windows: today's in-app bounce, unchanged
//              (AestraContent::bounceClipsInPlace stops the stream and renders on the UI thread).

#include "ClipJobBoard.h"
#include "Models/ClipInstance.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Aestra {

class MuseRenderOffload;

namespace Audio {
class TrackManager;
}

struct BounceOutcomeInfo {
    bool ok = false;
    bool inApp = false; ///< done by the in-app path (it reports through its own toast)
    std::string error;
    std::string clip; ///< the new clip's id, when ok and not in-app
};

struct BounceServiceHooks {
    std::function<bool(std::function<void()>)> postToMain;              ///< any thread
    std::function<std::shared_ptr<Audio::TrackManager>()> trackManager; ///< UI thread
    std::function<void(const std::string&)> notify;                     ///< UI thread: one plain line
    std::function<void(Audio::ClipInstanceID)> onApplied;               ///< UI thread: refresh the timeline
    /// UI thread. Today's blocking bounce, for when the snapshot path cannot run. Returns the real outcome.
    /// The flag says freeze (the sources stay, muted) rather than bounce.
    std::function<BounceOutcomeInfo(const std::vector<Audio::ClipInstanceID>&, bool freeze)> bounceInApp;
    /// The snapshot runner. Null: always the in-app path.
    MuseRenderOffload* offload = nullptr;
    /// Where the helper writes the rendered WAV; empty = the system temp folder.
    std::string scratchDirectory;
};

class BounceService {
public:
    using Done = std::function<void(const BounceOutcomeInfo&)>; ///< UI thread, once

    BounceService(BounceServiceHooks hooks, ClipJobBoard& board);
    ~BounceService();
    BounceService(const BounceService&) = delete;
    BounceService& operator=(const BounceService&) = delete;

    /// @p freeze: Freeze Track instead of Bounce in Place. The same render with a tail; the sources stay, muted.
    void request(const std::vector<Audio::ClipInstanceID>& clips, Done done = nullptr, bool freeze = false);

    /// Drop what is still owed (the offload itself is shut down by its owner).
    void shutdown();

private:
    struct State;
    std::shared_ptr<State> m_state;
};

} // namespace Aestra

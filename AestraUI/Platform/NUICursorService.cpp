// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "NUICursorService.h"

#include "../../AestraCore/include/AestraLog.h"

#include <cstdlib>
#include <string>

namespace AestraUI {

namespace {
// AESTRA_CURSOR_TRACE=1 logs every capture step: what the pointer reported, whether the recenter warp landed, and
// where the release warp went. Off by default; for chasing knob-drag cursor behaviour on a given platform.
bool cursorTrace() {
    static const bool on = [] { const char* v = std::getenv("AESTRA_CURSOR_TRACE"); return v && v[0] == '1'; }();
    return on;
}
void trace(const std::string& line) {
    if (cursorTrace()) AESTRA_LOG_INFO("[CursorTrace] " + line);
}
} // namespace

bool cursorTraceEnabled() { return cursorTrace(); }

bool NUICursorService::beginDragCapture(NUICursorRestorePolicy policy, int grabOriginX, int grabOriginY) {
    if (m_inTransition) {
        // A host callback fired during end/cancel tried to start a new capture
        // before the old one reached idle. Refuse: interleaving hide/show/grab
        // sequences would corrupt both captures' host state.
        return false;
    }
    if (m_captured) {
        // A begin while captured means a release event was lost (focus churn,
        // popup, teardown). Recover instead of wedging: restore visibility at
        // the platform's current position, then start the new capture.
        cancelDragCapture();
    }
    m_policy = policy;
    m_grabOriginX = grabOriginX;
    m_grabOriginY = grabOriginY;
    trace("begin anchor=" + std::to_string(grabOriginX) + "," + std::to_string(grabOriginY) +
          " policy=" + std::to_string(static_cast<int>(policy)));
    m_captured = true;

    m_lastPhysX = grabOriginX;
    m_lastPhysY = grabOriginY;
    m_expectRecenterEvent = false;

    m_host.hostHideCursor();
    // Confine the pointer for the duration of the capture: on native Wayland a
    // warp is a silent no-op once the (hidden) pointer drifts out of the
    // window and loses focus — the grab keeps the release-warp valid.
    m_host.hostSetPointerGrab(true);
    return true;
}

void NUICursorService::endDragCapture(int restoreX, int restoreY) {
    if (!m_captured) {
        return;
    }
    m_captured = false;
    m_inTransition = true;

    const int x = (m_policy == NUICursorRestorePolicy::GrabOrigin) ? m_grabOriginX : restoreX;
    const int y = (m_policy == NUICursorRestorePolicy::GrabOrigin) ? m_grabOriginY : restoreY;

    // Order matters: warp while still hidden so the cursor never renders a
    // frame at the drifted pre-warp position, then unhide, then release the
    // grab (releasing first would let the warp race the un-confinement).
    trace("end warp-to=" + std::to_string(x) + "," + std::to_string(y) + " last-phys=" + std::to_string(m_lastPhysX) +
          "," + std::to_string(m_lastPhysY));
    m_host.hostWarpCursor(x, y);
    m_host.hostShowCursor();
    m_host.hostSetPointerGrab(false);
    m_inTransition = false;
}

void NUICursorService::cancelDragCapture() {
    if (!m_captured) {
        return;
    }
    m_captured = false;
    m_inTransition = true;
    // No warp: a cancel means the warp target may no longer be valid (focus
    // gone, window hidden). Just make the cursor visible wherever it is.
    m_host.hostShowCursor();
    m_host.hostSetPointerGrab(false);
    m_inTransition = false;
}

NUICursorService::Delta NUICursorService::feedRelativeMotion(int dx, int dy) {
    if (!m_captured) {
        return {};
    }
    m_expectRecenterEvent = false;  // a relative platform never warps: no echo is coming
    return {dx, dy};
}

NUICursorService::Delta NUICursorService::feedPhysicalMotion(int physX, int physY) {
    if (!m_captured) {
        return {};
    }
    // Suppress the synthetic motion produced by our own recenter warp: it lands
    // on the anchor and must not be reported as drag motion.
    if (m_expectRecenterEvent && physX == m_grabOriginX && physY == m_grabOriginY) {
        trace("echo of recenter at anchor (suppressed)");
        m_expectRecenterEvent = false;
        m_lastPhysX = m_grabOriginX;
        m_lastPhysY = m_grabOriginY;
        return {};
    }

    const Delta d{physX - m_lastPhysX, physY - m_lastPhysY};
    if (d.dx == 0 && d.dy == 0) {
        return d; // no motion, no recenter (avoids warp spam while idle)
    }

    // Recenter to the anchor so the pointer can never drift to the window edge. Where the next reading is measured from
    // depends on whether the warp is known to have landed:
    // - Confirmed (Win32): the pointer is at the anchor now, so the anchor is the reference. The warp's echo reports
    //   wherever the pointer is when it is retrieved, the anchor plus any motion since, and that motion is real.
    // - Not known (SDL): THIS reading is the reference until the echo arrives on the anchor (above). A platform that
    //   ignores the warp (native Wayland without a pointer lock) keeps the pointer moving, and measuring from the
    //   anchor made every reading report the whole distance from it, so the value ran away from the hand.
    trace("motion phys=" + std::to_string(physX) + "," + std::to_string(physY) + " delta=" + std::to_string(d.dx) +
          "," + std::to_string(d.dy) + (m_expectRecenterEvent ? " (echo still pending)" : ""));
    if (m_host.hostWarpCursor(m_grabOriginX, m_grabOriginY)) {
        m_lastPhysX = m_grabOriginX;
        m_lastPhysY = m_grabOriginY;
        m_expectRecenterEvent = false;
    } else {
        m_lastPhysX = physX;
        m_lastPhysY = physY;
        m_expectRecenterEvent = true;
    }
    return d;
}

} // namespace AestraUI

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The transport's record aids that act on the recorder: Loop record and Punch (FD-114). Kept out of AestraContent.cpp,
// which is at its size pin.
#include "AestraContent.h"
#include "TrackManager.h"
#include "TransportBar.h"

using namespace Aestra;

void AestraContent::wireRecordAids() {
    m_transportBar->setOnLoopRecordToggle([this](bool on) { if (m_trackManager) m_trackManager->setLoopRecordEnabled(on); });
    m_transportBar->setOnPunchToggle([this](bool on) {
        if (!m_trackManager) return;
        m_trackManager->setPunchEnabled(on);
        // Without a region there is nothing to punch into, and a take would be kept whole.
        if (on && m_trackManager->getTimelineLoopEndBeat() <= m_trackManager->getTimelineLoopStartBeat()) {
            showToast("Punch records inside the loop region. Right-drag along the ruler to set one.");
        }
    });
    if (m_trackManager) {
        m_trackManager->setOnPunchMissed(
            [this]() { showToast("Nothing recorded: the take stopped before it reached the punch region."); });
    }
}

void AestraContent::releaseRecordCallbacks() {
    m_trackManager->setOnTakeCommitted(nullptr);
    m_trackManager->setOnPunchMissed(nullptr);
}

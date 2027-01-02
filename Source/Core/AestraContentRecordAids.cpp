// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The transport's record aids that act on the recorder: Loop record and Punch; and recording notes (FD-114). Kept out of AestraContent.cpp,
// which is at its size pin.
#include "AestraContent.h"
#include "ArsenalPanel.h"
#include "Commands/RecordNotesTake.h"
#include "Core/AudioEngine.h"
#include "Models/RecordHint.h"
#include "Playback/PlaybackContextController.h"
#include "TrackManager.h"
#include "TrackManagerUI.h"
#include "TransportBar.h"

#include <algorithm>

using namespace Aestra;
using namespace Aestra::Audio;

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
    m_transportBar->setRecordHint([this]() -> std::string {
        if (!m_trackManager) return "Record";
        const auto selected = static_cast<UnitID>(m_sequencerPanel ? m_sequencerPanel->getSelectedUnitId() : 0);
        // While the computer keyboard plays notes, R is a note and not the shortcut.
        return recordHint(*m_trackManager, m_trackManager->getUnitManager().getUnit(selected)) + (m_musicalTyping.isEnabled() ? "" : " (R)");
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

bool AestraContent::canRecordNotes() const {
    return m_trackManager && m_audioEngine && m_sequencerPanel && m_sequencerPanel->getSelectedUnitId() != 0 &&
           !m_trackManager->isPatternMode();
}

void AestraContent::discardNotesTake() {
    if (m_audioEngine) m_notesRecorder.discard(m_audioEngine->liveNoteStamps());
    if (m_trackManager) m_trackManager->setNotesTakeRunning(false);
    m_notesPunch = {};
}

// A take past the longest WAV Aestra opens would be saved and then missing from the song for good (AUD-17).
void AestraContent::updateTakeLength() {
    if (!m_trackManager) return;
    auto& tm = *m_trackManager;
    switch (m_takeLength.update(tm.recordingFrames(), tm.longestTakeFrames(), tm.getInputSampleRate())) {
    case TakeLengthWatch::Say::Nothing: return;
    case TakeLengthWatch::Say::FiveMinutesLeft:
        return showToast("Recording stops in 5 minutes. Aestra can't reopen a longer take.");
    case TakeLengthWatch::Say::OneMinuteLeft: return showToast("Recording stops in 1 minute.");
    case TakeLengthWatch::Say::Stop: break;
    }
    // As if Record had been pressed: the song plays on, and the take goes on its track.
    if (m_playbackContext) m_playbackContext->setRecordArmed(false, getActivePatternLengthBeats());
    else if (tm.isRecordArmed()) tm.record();
    showToast("Recording stopped at the longest take Aestra can reopen. Press Record to start another.");
}

void AestraContent::updateNotesRecording() {
    if (!m_trackManager || !m_audioEngine) return;
    auto& tm = *m_trackManager;
    const double bpm = std::max(1.0, tm.getPlaylistModel().getBPM());

    NotesRecorder::Transport now;
    now.armed = tm.isRecordArmed() && !tm.isPatternMode();
    now.rolling = m_audioEngine->isTransportPlaying();
    now.loopEndBeat = std::max(0.0, tm.getTimelineLoopEndBeat());
    const bool wasRunning = m_notesRecorder.running();
    auto played = m_notesRecorder.update(m_audioEngine->liveNoteStamps(), now);
    if (!played) {
        // Fixed when the take starts, as it is for audio: moving the region mid-take does not change this take.
        if (!wasRunning && m_notesRecorder.running()) {
            tm.setNotesTakeRunning(true);
            m_notesPunch = tm.isPunchEnabled() ? PunchWindow{tm.getTimelineLoopStartBeat(), tm.getTimelineLoopEndBeat()} : PunchWindow{};
        }
        return;
    }
    tm.setNotesTakeRunning(false);
    const uint32_t lost = m_audioEngine->liveNoteStamps().takeLost();
    if (played->empty()) {
        if (tm.hasArmedTracks()) return;
        const auto* selected = tm.getUnitManager().getUnit(m_sequencerPanel ? m_sequencerPanel->getSelectedUnitId() : 0);
        // An empty sound is silent under the keys, and the engine has nothing to send its notes to.
        showToast(selected && !selected->plugin ? "Nothing recorded: " + selected->name + " has no sound loaded yet."
                                                : "Nothing recorded: no notes were played, and no track was armed for audio.");
        return;
    }

    const double late = tm.heardLatencySeconds() * bpm / 60.0;
    for (auto& note : *played) note.startBeat = std::max(0.0, note.startBeat - late);
    const auto* sound = tm.getUnitManager().getUnit(static_cast<UnitID>(played->front().unitId));
    const auto lane = recordNotesTake(tm, std::move(*played), sound ? sound->name : std::string(),
                                      static_cast<double>(tm.getTimelineClock().getBeatsPerBar()), m_notesPunch);
    if (!lane.isValid()) {
        showToast(m_notesPunch.active() ? "Nothing recorded: no notes were played inside the punch region."
                                 : "The notes could not be put on the timeline.");
        return;
    }
    tm.refreshTimelinePatternInstances();
    if (m_trackManagerUI) {
        m_trackManagerUI->refreshTracks();
        m_trackManagerUI->invalidateCache();
        m_trackManagerUI->revealLane(lane);
    }
    setDirty(true);
    if (lost > 0) showToast("Some notes came in too fast to record. Check the take.");
}

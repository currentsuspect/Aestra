// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// The transport bar's DSP load (DspLoadReadout): the last audio callback's time over its buffer's duration, read
// from the engine's telemetry each UI frame. Relaxed atomic loads only; the audio thread writes them.
#include "ArsenalPanel.h"
#include "MidiInputService.h"
#include "AestraContent.h"
#include "AudioEngine.h"
#include "TransportBar.h"

#include <utility>

void AestraContent::updateDspLoadReadout(double dt) {
    if (!m_transportBar)
        return;
    if (!m_audioEngine) {
        m_transportBar->setDspLoad(-1.0f);
        return;
    }
    auto& telemetry = m_audioEngine->telemetry();
    const float percent = Aestra::DspLoadReadout::percentOf(telemetry.lastCallbackNs.load(std::memory_order_relaxed),
                                                            telemetry.getCallbackBudgetNs());
    const float shown = m_dspLoad.update(percent, dt);
    m_dspSinceDrawn += dt;
    if (Aestra::DspLoadReadout::refreshDue(shown, m_dspDrawn, m_dspSinceDrawn)) {
        m_transportBar->setDspLoad(shown); // repaints the window: only on a tick, a spike or a level change
        m_dspDrawn = shown;
        m_dspSinceDrawn = 0.0;
    }
}

void AestraContent::followPatternLength() {
    if (!m_trackManager || !m_sequencerPanel) return;
    const Aestra::Audio::PatternID open = m_sequencerPanel->getActivePatternID();
    const auto* pattern = open.isValid() ? m_trackManager->getPatternManager().getPattern(open) : nullptr;
    const std::pair<uint64_t, double> now{open.value, pattern ? pattern->lengthBeats : 0.0};
    const auto before = std::exchange(m_patternLengthSeen, now);
    if (!pattern || before == now || before.first != now.first) return; // another pattern sets its own loop when it is opened
    m_sequencerPanel->refreshUnits();
    if (m_trackManager->isPlaying()) m_trackManager->patternContentEdited();
    updatePatternLoopLength(open);
}

// #456: MidiInputService::refreshPorts() re-scans and opens newly connected ports, but nothing called it, so a
// controller plugged in after startup was never picked up. The UI thread is a control thread, so it polls here, at a
// low rate: a rescan enumerates the system's MIDI ports, which is cheap but not free.
void AestraContent::updateFrameServices(double dt) {
    updateDspLoadReadout(dt);
    updateNotesRecording();
    followPatternLength();
    updateStoppedPlugins(dt);
    if (m_trackManager) m_pluginWindowEdits.update(*m_trackManager, dt);
    showKeyModule(); // undo, redo and Muse change the song key behind the bar
    constexpr double kMidiPortPollSeconds = 2.0;
    m_midiPortPollSeconds += dt;
    if (m_midiPortPollSeconds >= kMidiPortPollSeconds) {
        m_midiPortPollSeconds = 0.0;
        if (m_midiInput) m_midiInput->refreshPorts();
    }
}

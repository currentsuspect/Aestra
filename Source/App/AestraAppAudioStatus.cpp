// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The app's side of #650 (FD-64): say so when the audio interface disappears, and again when it is back.
// The device manager reports from its health-monitor thread; the toast is touched on the main thread only.
#include "AestraApp.h"

#include "AudioDeviceNotice.h"
#include "../Core/AestraContent.h"
#include "../Core/AestraAudioController.h"

using namespace Aestra;

// Running without sound is a state, not an event: it stays on screen, says what to do about it, and goes when the sound is back.
void AestraApp::showAudioNotice(const AudioDeviceNotice& notice) {
    if (!notice.show || !m_content) return;
    if (!notice.lasting) {
        m_content->showToast(notice.text);
        return;
    }
    AestraUI::ActionToastSpec spec;
    spec.text = notice.text;
    spec.dotRgb = 0xfcab00; // the kit's warning
    spec.primaryLabel = notice.needsRestart ? "OK" : "Audio settings";
    if (!notice.needsRestart) spec.onPrimary = [this]() { openSettings("audio"); };
    spec.stays = true;
    m_content->showActionToast(std::move(spec));
}

void AestraApp::soundStarted() {
    const auto* manager = m_audioController ? m_audioController->getDeviceManager() : nullptr;
    if (!m_content || !manager || manager->getActiveDriverType() == Audio::AudioDriverType::DUMMY) return; // silent still
    m_content->setAudioStatus(true);
    if (m_audioDeviceNotice.onStartedAfterAll()) m_content->dismissLastingToast();
}

void AestraApp::watchAudioDevice() {
    if (!m_audioController) return;
    auto* manager = m_audioController->getDeviceManager();
    if (!manager) return;
    manager->setDriverModeChangeCallback(
        [this, manager](Audio::AudioDriverType, Audio::AudioDriverType actual, const std::string&) {
            // Fires outside the manager's lock, so a getter is safe here. Read the name now: by the time the main
            // thread runs the task the device could have changed again.
            const bool lost = (actual == Audio::AudioDriverType::DUMMY);
            std::string name = lost ? std::string() : manager->getPreferredDeviceName();
            enqueueMainThreadTask([this, lost, name = std::move(name)]() {
                const AudioDeviceNotice notice = lost ? m_audioDeviceNotice.onLost() : m_audioDeviceNotice.onRestored(name);
                if (!lost && m_content) m_content->dismissLastingToast(); // there is sound again, however it came back
                showAudioNotice(notice);
            });
        });
}

// At startup the stream is opened once, in finalizeAudioSetup(). If no real device could be opened the app runs on the
// silent safety driver, or with no stream at all, and nothing else would tell the user why there is no sound.
// The manager keeps the technical cause; it goes to the log, and the user gets a plain sentence, once.
void AestraApp::announceAudioUnavailableAtStart(bool streamOpened) {
    logReportDetails(); // the sound is up, or has failed: both are worth having in the log
    if (!m_audioController) return;
    auto* manager = m_audioController->getDeviceManager();
    const bool onSilentDriver = manager && manager->getActiveDriverType() == Audio::AudioDriverType::DUMMY;
    if (streamOpened && !onSilentDriver) return;

    const std::string cause = manager ? manager->getDriverRegistrationFailure() : std::string();
    Log::warning(std::string("[Audio] No real audio device at startup (") +
                 (streamOpened ? "running on the silent driver" : "the stream did not open") + ")" +
                 (cause.empty() ? std::string() : ": " + cause));

    const AudioDeviceNotice notice = m_audioDeviceNotice.onUnavailableAtStart(streamOpened && cause.empty());
    showAudioNotice(notice);
}

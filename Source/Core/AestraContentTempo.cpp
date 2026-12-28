// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Follow tempo in the file browser: a previewed loop plays at the song's tempo, coming in on its next bar.
#include "AestraContent.h"

#include "../Components/BrowserLibrary.h"
#include "../Components/FilePreviewPanel.h"
#include "../Components/TrackManagerUI.h"
#include "Models/TrackManager.h"
#include "Playback/PreviewEngine.h"

#include <cmath>

using namespace Aestra;
using namespace Aestra::Audio;

void AestraContent::wireFollowTempo() {
    auto* store = surfaceStore();
    const bool on = !store || store->boolPreference(UISurfaceKeys::kLoopsFollowTempo).value_or(true);
    if (m_trackManagerUI) {
        m_trackManagerUI->setLoopsFollowTempo(on);
        m_trackManagerUI->setLoopTempoReader(&AestraUI::BrowserLibrary::statedTempo);
    }
    m_previewPanel->setFollowTempo(
        on,
        [this](const AestraUI::FileItem& file) -> std::string {
            if (!previewLoop(file.path)) return {};
            const auto bpm = [](double v) { return std::to_string(std::lround(v)); };
            const double song = m_trackManager->getPlaylistModel().getBPM();
            // Counted double or half, the loop is still shown with the tempo printed on it.
            const double stated = statedTempoOf(file.path).bpm;
            if (!m_previewPanel->followsTempo() || std::lround(stated) == std::lround(song)) return bpm(stated) + " BPM";
            return bpm(stated) + " \xe2\x86\x92 " + bpm(song) + " BPM";
        },
        [this](bool follow) {
            if (m_trackManagerUI) m_trackManagerUI->setLoopsFollowTempo(follow);
            if (auto* saved = surfaceStore()) saved->setBoolPreference(UISurfaceKeys::kLoopsFollowTempo, follow);
            if (m_previewIsPlaying && !m_currentPreviewFile.empty()) { // hear the difference now
                m_previewStartTime = std::chrono::steady_clock::now();
                startFilePreview(m_currentPreviewFile);
            }
        });
}

const AestraContent::StatedTempo& AestraContent::statedTempoOf(const std::string& path) const {
    if (m_statedTempo.path != path) {
        namespace Library = AestraUI::BrowserLibrary;
        Library::AudioInfo info;
        Library::readAudioInfo(path, info);
        m_statedTempo = {path, Library::statedTempo(path), info.durationSec};
    }
    return m_statedTempo;
}

std::optional<TempoFollow::Loop> AestraContent::previewLoop(const std::string& path) const {
    if (!m_trackManager) return std::nullopt;
    const StatedTempo& file = statedTempoOf(path);
    return TempoFollow::readLoop(file.bpm, file.seconds, m_trackManager->getPlaylistModel().getBPM());
}

PreviewResult AestraContent::startFilePreview(const std::string& path) {
    m_previewStretch = 1.0;
    // With the song stopped a sound is heard as it is; only beside a playing song does it have a tempo to fit.
    if (m_trackManager && m_trackManager->isPlaying() && m_previewPanel && m_previewPanel->followsTempo())
        if (const auto loop = previewLoop(path)) {
            m_previewStretch = TempoFollow::stretchAt(loop->bpm, m_trackManager->getPlaylistModel().getBPM());
            return m_previewEngine->playInTime(path, 0.0f, m_previewDuration, m_previewStretch);
        }
    return m_previewEngine->play(path, 0.0f, m_previewDuration);
}

void AestraContent::updatePreviewPlayhead() {
    if (m_previewPanel && m_previewEngine && m_previewOwnership.current() == PreviewOwner::BrowserPreview) {
        m_previewPanel->setDuration(m_previewEngine->getDuration() * m_previewStretch); // the picture is of the file
        m_previewPanel->setPlayheadPosition(m_previewEngine->getPlaybackPosition() * m_previewStretch);
    }
}

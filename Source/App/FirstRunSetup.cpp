// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Muse's greeting the first time Aestra opens (SPEC-021 v1): shows the card once, applies the answers, remembers them.
#include "AestraApp.h"
#include "AestraContent.h"
#include "AestraWindowManager.h"
#include "ContentPack.h"
#include "Models/TrackManager.h"
#include "PianoRollPanel.h"
#include "Preferences.h"
#include "TrackManagerUI.h"
#include "TransportBar.h"
#include "../Settings/FirstRunCard.h"

#include <cstdlib>
#include <ctime>

using namespace Aestra;

namespace {
std::string nowUtc() {
    const std::time_t now = std::time(nullptr);
    char text[32] = {};
    if (const std::tm* utc = std::gmtime(&now)) std::strftime(text, sizeof(text), "%Y-%m-%dT%H:%M:%SZ", utc);
    return text;
}
} // namespace

void AestraApp::buildFirstRunCard() {
    // What Muse has learned comes back with the other things it was told.
    if (auto roll = m_content ? m_content->getPianoRollPanel() : nullptr)
        roll->setMuseTaste(Audio::Muse::IdeaTaste::fromText(Preferences::instance().museTaste),
                           [](const Audio::Muse::IdeaTaste& taste) { Preferences::instance().museTaste = taste.toText(); });
    const auto& answers = Preferences::instance().firstRun;
    if (answers.asked()) {
        if (auto roll = m_content ? m_content->getPianoRollPanel() : nullptr)
            roll->setSnapNewPatternsToScale(answers.snapsToScale());
        return;
    }
    // The test display (tools/ui/run.sh) drives the window by itself; nobody is there to greet.
    if (const char* wanted = std::getenv("AESTRA_FIRST_RUN"); wanted && std::string(wanted) == "0") return;
    m_firstRunCard = std::make_shared<FirstRunCard>();
    m_firstRunCard->setOnStart([this](const FirstRunAnswers& given) { applyFirstRun(given); });
    m_windowManager->addSheet(m_firstRunCard);
    enqueueMainThreadTask([this]() { offerFirstRun(); });
}

void AestraApp::offerFirstRun() {
    if (!m_running || !m_firstRunCard || !m_content) return;
    if (!m_recoveryHandled || m_windowManager->isModalDialogOpen()) {
        enqueueMainThreadTask([this]() { offerFirstRun(); }); // a lost session comes first: look again next frame
        return;
    }
    // Opened with a project, or already at work: say hello another time, not over the song.
    const auto tracks = m_content->getTrackManager();
    if (!m_documentState.canonicalPath().empty() || (tracks && (tracks->isModified() || tracks->isPlaying()))) return;

    std::string note = "Opens the demo song, " + demoSongPack().title;
    if (installedPackProject(demoSongPack(), aestraDocumentsFolder()).empty())
        note += " (" + std::to_string((demoSongPack().size + 500000) / 1000000) + " MB, downloaded once)";
    m_firstRunCard->show(note);
}

void AestraApp::applyFirstRun(const FirstRunAnswers& given) {
    auto& preferences = Preferences::instance();
    preferences.firstRun = given;
    preferences.firstRun.version = FirstRunAnswers::kVersion;
    preferences.firstRun.completedAt = nowUtc();
    preferences.save();
    if (!m_content) return;

    if (auto roll = m_content->getPianoRollPanel()) roll->setSnapNewPatternsToScale(given.snapsToScale());
    const auto tracks = m_content->getTrackManager();
    if (given.makeFirst == "beat") {
        // The project on screen is already new and empty (offerFirstRun): only the tempo is left to set.
        if (auto transport = m_content->getTransportBar()) transport->setTempo(140.0f);
    } else if (given.makeFirst == "record" && tracks) {
        const auto all = tracks->getTracks();
        if (!all.empty()) tracks->setTrackArmed(all.front()->trackId, true);
        if (auto timeline = m_content->getTrackManagerUI()) {
            timeline->refreshTracks();
            timeline->invalidateCache();
        }
    }
    if (tracks) tracks->setModified(false); // Aestra set this up, not them: closing must not ask to save it
    if (given.makeFirst == "look") openDemoSong();
    Log::info("[FirstRun] Set up: experience=" + given.experience + " makeFirst=" + given.makeFirst);
}

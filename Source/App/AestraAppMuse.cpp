// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Muse in the running app: an assistant on this computer working in the open song. Off until Settings > General >
// Let Muse connect is switched on (or AESTRA_MUSE_PORT is set, for scripts). While one is connected the title bar
// shows a "Muse" sign; a click on it is where the Muse bar will open, and for now holds Disconnect.
#include "AestraApp.h"

#include "GeneralSettingsPage.h"
#include "MuseHostVerbs.h"
#include "Preferences.h"

#include "NUIContextMenu.h"

#include <cstdlib>
#include <exception>
#include <memory>
#include <string>

using namespace Aestra;

namespace {
constexpr int kUsualPort = 41952; // where the muse tools look first
} // namespace

void AestraApp::startMuseIfAllowed() {
    if (m_windowManager) m_windowManager->setOnMuseSign([this](float x) { showMuseCard(x); });
    if (const char* asked = std::getenv("AESTRA_MUSE_PORT"); asked && *asked) {
        int port = -1;
        try {
            port = std::stoi(asked);
        } catch (const std::exception&) {
        }
        if (port < 0 || port > 65535)
            Log::warning(std::string("[MuseSocket] invalid AESTRA_MUSE_PORT: ") + asked);
        else
            startMuse(port);
        return;
    }
    if (Preferences::instance().letMuseConnect) allowMuse(true);
}

bool AestraApp::startMuse(int port) {
    m_museProblem.clear();
    if (!m_content || !m_content->getTrackManager() || !m_audioController || !m_audioController->getEngine()) {
        m_museProblem = "Not ready yet";
        Log::warning("[MuseSocket] session not ready; not starting");
        return false;
    }
    if (!m_museService) { // kept when Muse is switched off: a render it asked for may still be running
        m_museService = std::make_unique<Audio::MuseService>(m_content->getTrackManager().get(), m_audioController->getEngine());
        if (m_projectLoadReport) m_museService->setProjectLoadReport(*m_projectLoadReport);
        // Requests are executed from the frame pump (see processPending in UI_Update), so UI-affine host verbs can be
        // honoured here. Headless processes leave this false and refuse them with a reason rather than running host
        // code on a thread that does not own the state it touches.
        m_museService->setHostUiThreadAvailable(true);
        registerMuseHostVerbs(*m_museService, *m_content, *this);
        installMuseRenderOffload();
        installMuseClipJobVerbs();
    }
    auto server = std::make_unique<Audio::MuseSocketServer>();
    std::string error;
    if (!server->start(static_cast<uint16_t>(port), error)) {
        Log::warning("[MuseSocket] failed to start: " + error);
        m_museProblem = "Could not start: " + error;
        return false;
    }
    m_museSocketServer = std::move(server);
    return true;
}

void AestraApp::allowMuse(bool allow) {
    auto& prefs = Preferences::instance();
    if (prefs.letMuseConnect != allow) {
        prefs.letMuseConnect = allow;
        prefs.save();
    }
    if (allow == (m_museSocketServer != nullptr)) return;
    if (!allow) {
        m_museSocketServer->stop();
        m_museSocketServer.reset();
        m_museProblem.clear();
        Log::info("[MuseSocket] switched off");
    } else if (!startMuse(kUsualPort)) {
        startMuse(0); // another Aestra has the usual one: any free port, named by its token file
    }
    showMuseConnection();
}

void AestraApp::showMuseConnection() {
    if (m_windowManager) m_windowManager->setMuseConnected(m_museSocketServer && m_museSocketServer->clientCount() > 0);
}

void AestraApp::showMuseCard(float x) {
    if (!m_windowManager) return;
    auto menu = std::make_shared<AestraUI::NUIContextMenu>();
    auto header = std::make_shared<AestraUI::NUIContextMenuItem>("MUSE IS CONNECTED");
    header->setEnabled(false);
    menu->addItem(header);
    menu->addItem("Disconnect Muse", [this]() { allowMuse(false); });
    m_windowManager->showDropdownMenu(menu, x);
}

void AestraApp::wireMuseSwitch(GeneralSettingsPage& page) {
    MuseConnection muse;
    muse.allowed = [this]() { return m_museSocketServer != nullptr; };
    muse.allow = [this](bool allow) { allowMuse(allow); };
    muse.words = [this]() -> std::string {
        if (!m_museProblem.empty()) return m_museProblem;
        if (!m_museSocketServer) return "An assistant on this computer can work in your open song";
        return m_museSocketServer->clientCount() > 0 ? "Connected to your open song" : "Waiting for an assistant on this computer";
    };
    page.setMuseConnection(std::move(muse));
}

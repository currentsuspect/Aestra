// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// After a crash the next start offers to send a report (CrashReport.h). It asks every time, and only Send sends.
#include "AestraApp.h"

#include "../Core/AestraContent.h"
#include "../Core/AestraWindowManager.h"
#include "../Settings/CrashReportCard.h"
#include "CrashReport.h"
#include "HttpTransport.h"
#include "MainThreadQueue.h"
#include "RunLog.h"

#include <cstdlib>
#include <thread>

using namespace Aestra;

void AestraApp::offerCrashReport() {
    const auto logs = RunLog::path().parent_path();
    const auto crash = findCrash(logs);
    if (!crash || !m_running || !m_content) return;
    if (!m_recoveryHandled || m_windowManager->isModalDialogOpen()) {
        enqueueMainThreadTask([this]() { offerCrashReport(); }); // the song comes first: look again next frame
        return;
    }
#ifdef _WIN32
    const wchar_t* const profile = _wgetenv(L"USERPROFILE");
    const std::string home = profile ? std::filesystem::path(profile).u8string() : std::string();
#else
    const char* const homeVariable = std::getenv("HOME");
    const std::string home = homeVariable ? homeVariable : "";
#endif
    const CrashReport report = buildCrashReport(*crash, home);
    Log::info("[CrashReport] The last session crashed in " + (report.where.empty() ? std::string("an unknown place") : report.where) + ". Asking whether to send a report");
    auto card = std::make_shared<CrashReportCard>();
    m_windowManager->addSheet(card);
    card->show(report.toText(), !report.dump.empty(), [this, report, logs](bool send) {
        if (!send) {
            Log::info("[CrashReport] Not sent, as chosen");
            return forgetCrashes(logs);
        }
        const auto done = [this, queue = m_mainThreadQueue, alive = m_aliveToken](std::string text) {
            queue->enqueue([this, alive, text = std::move(text)]() {
                if (*alive && m_content) m_content->showToast(text);
            });
        };
        try {
            std::thread([report, logs, done]() {
                const auto transport = License::createDefaultHttpTransport();
                const bool sent = transport && sendCrashReport(*transport, "https://update.aestra.studio", report);
                Log::info(sent ? "[CrashReport] Sent: " + report.id : std::string("[CrashReport] Could not be sent; kept for the next start"));
                if (sent) forgetCrashes(logs);
                done(sent ? "Report sent. Thank you" : "The report could not be sent. Aestra will ask again next time");
            }).detach();
        } catch (const std::exception&) {
            done("The report could not be sent. Aestra will ask again next time");
        }
    });
}

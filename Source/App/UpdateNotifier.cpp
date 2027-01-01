// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "UpdateNotifier.h"

#include "AestraLog.h"
#include "AestraJSON.h"
#include "UpdateInstall.h"

#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#else
#include <unistd.h>
#endif

#ifndef AESTRA_UPDATE_VERSION_STRING
#define AESTRA_UPDATE_VERSION_STRING "0.0.0"
#endif

namespace Aestra {

using namespace License;

namespace {

std::string readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

// The founder key is a credential: the file is for the user alone, and is replaced whole so a crash cannot leave half of it.
void writeFileAtomically(const std::string& path, const std::string& text) {
    std::error_code ec;
    const std::filesystem::path target(path);
    std::filesystem::create_directories(target.parent_path(), ec);
    const std::filesystem::path temp = target.string() + ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out << text;
    }
    std::filesystem::permissions(temp, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
                                 std::filesystem::perm_options::replace, ec);
    std::filesystem::rename(temp, target, ec);
    if (ec) Log::warning("[Update] could not save " + path + ": " + ec.message());
}

// The swap renames the app folder beside itself, so what matters is whether its parent folder can be written to.
bool appFolderParentWritable(const std::string& exePath) {
    if (exePath.empty()) return true; // the swap reports "cannot tell where it is installed" itself
    const std::filesystem::path parent = std::filesystem::path(exePath).parent_path().parent_path();
    std::error_code ec;
    if (parent.empty() || !std::filesystem::is_directory(parent, ec)) return true;
#ifdef _WIN32
    return true;
#else
    return ::access(parent.c_str(), W_OK) == 0;
#endif
}

} // namespace

UpdateInstallMode UpdateNotifier::installMode() const {
    static const UpdateInstallMode mode = chooseInstallMode(std::getenv("APPIMAGE"), appFolderParentWritable(currentExecutablePath()));
    return mode;
}

void UpdateNotifier::openDownloadPage() {
    const std::string url = manualDownloadUrl();
    Log::info("[Update] manual download: opening " + url);
#ifdef _WIN32
    ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#elif defined(__APPLE__)
    if (std::system(("open '" + url + "' >/dev/null 2>&1 &").c_str()) != 0) Log::warning("[Update] could not open the browser");
#else
    // The AppImage runtime puts its own folders first on the library path; the browser must not inherit them.
    if (std::system(("env -u LD_LIBRARY_PATH xdg-open '" + url + "' >/dev/null 2>&1 &").c_str()) != 0)
        Log::warning("[Update] could not open the browser");
#endif
}

std::string UpdateNotifier::currentVersion() { return AESTRA_UPDATE_VERSION_STRING; }

UpdateNotifier::UpdateNotifier(Hooks hooks) : m_hooks(std::move(hooks)) {
    Aestra::Log::info("Build: Aestra " + currentVersion()); // which beta, exactly: AestraApp logs only the release
    if (!m_hooks.settingsPath.empty()) m_settings = parseUpdateSettings(readFile(m_hooks.settingsPath));

    auto transport = createDefaultHttpTransport();
    m_checker = std::make_unique<UpdateChecker>(std::move(transport), [this] { return makeConfig(); },
                                                [this](const UpdateCheckResult& r) { onResult(r); });
    m_checker->setAutomaticAllowed([this] { return settings().autoCheck; });
}

UpdateNotifier::~UpdateNotifier() { stop(); }

void UpdateNotifier::start() {
    handleLastUpdate();
    m_checker->start();
}
void UpdateNotifier::stop() {
    if (m_checker) m_checker->stop();
}
void UpdateNotifier::checkNow() { m_checker->checkNow(); }

UpdateSettings UpdateNotifier::settings() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_settings;
}

void UpdateNotifier::setSettings(const UpdateSettings& settings) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_settings = settings;
    }
    save();
}

UpdateCheckResult UpdateNotifier::lastResult() const { return m_checker->lastResult(); }
bool UpdateNotifier::hasResult() const { return m_checker->hasResult(); }
uint64_t UpdateNotifier::resultCount() const { return m_checker->resultCount(); }

std::filesystem::path UpdateNotifier::dataDir() const {
    return m_hooks.settingsPath.empty() ? std::filesystem::path() : std::filesystem::path(m_hooks.settingsPath).parent_path();
}

// What happened to the last update, told once, and the old version's backup cleared only at the start AFTER the new
// version has run for a whole session. Each install folder has its own note (updateResultFileName), so another copy of
// Aestra on the same account (the AppImage beside an installed one) never reads or replaces this one's.
void UpdateNotifier::handleLastUpdate() {
    namespace fs = std::filesystem;
    const fs::path dir = dataDir();
    if (dir.empty()) return;
    const std::string exe = currentExecutablePath();
    const fs::path appDir = exe.empty() ? fs::path() : fs::path(exe).parent_path();
    const std::string own = updateResultFileName(appDir.string());
    const std::string ownSeen = own.substr(0, own.size() - 5) + ".seen.json";
    // This install's own note first. The shared name is only read when this install has none (an update started by an
    // older Aestra, whose updater wrote the shared name): it is still reported, but it never clears a backup, since
    // an older note can't say which install or which update it was for. A backup left that way costs only disk space.
    std::error_code ec;
    if (fs::exists(dir / own, ec) || fs::exists(dir / ownSeen, ec)) {
        handleUpdateNote(dir / own, dir / ownSeen, appDir, true);
        return;
    }
    handleUpdateNote(dir / "last-update.json", dir / "last-update.seen.json", appDir, false);
}

void UpdateNotifier::handleUpdateNote(const std::filesystem::path& fresh, const std::filesystem::path& seen,
                                      const std::filesystem::path& appDir, bool mayClearBackup) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (fs::exists(fresh, ec)) {
        std::string text = readFile(fresh.string());
        bool ok = false, rolledBack = false;
        std::string to, message, noteAppDir;
        try {
            const JSON j = JSON::parse(text);
            ok = j["ok"].isBool() && j["ok"].asBool();
            rolledBack = j["rolledBack"].isBool() && j["rolledBack"].asBool();
            if (j["to"].isString()) to = j["to"].asString();
            if (j["message"].isString()) message = j["message"].asString();
            if (j["appDir"].isString()) noteAppDir = j["appDir"].asString();
        } catch (...) {
            fs::remove(fresh, ec);
            return;
        }
        // Another copy's note (only possible with the shared name) is left for that copy, and nothing else is done on
        // this start: an older "seen" note here may be from before the update that note reports.
        if (!updateResultIsForApp(noteAppDir, appDir.string())) return;
        Log::info(std::string("[Update] last update: ") + (ok ? "installed " : "did not install ") + to + " (" + message + ")");
        if (m_hooks.showMessage) {
            if (ok) m_hooks.showMessage("Aestra was updated to " + to + ".");
            else m_hooks.showMessage("The update to " + to + " did not work" + (rolledBack ? " and was undone" : "") + ": " + message + ".");
        }
        fs::rename(fresh, seen, ec);
        return;
    }
    if (fs::exists(seen, ec) && !appDir.empty()) {
        // One whole session has passed since the update: the new version is the one to keep.
        const std::string text = readFile(seen.string());
        bool ok = false;
        std::string noteAppDir;
        try {
            const JSON j = JSON::parse(text);
            ok = j["ok"].isBool() && j["ok"].asBool();
            if (j["appDir"].isString()) noteAppDir = j["appDir"].asString();
        } catch (...) {
        }
        if (!updateResultIsForApp(noteAppDir, appDir.string())) return;
        if (ok && mayClearBackup) fs::remove_all(appDir.string() + ".old", ec);
        fs::remove(seen, ec);
    }
}

UpdateLayout UpdateNotifier::makeLayout(std::string* error) const {
    namespace fs = std::filesystem;
    UpdateLayout layout;
    const std::string exe = currentExecutablePath();
    if (exe.empty() || dataDir().empty()) {
        if (error) *error = "Aestra cannot tell where it is installed, so it cannot update itself.";
        return layout;
    }
    const fs::path exePath(exe);
    layout.appDir = exePath.parent_path().string();
    layout.executableName = exePath.filename().string();
    layout.updaterName = std::string("AestraUpdater") + (exePath.extension() == ".exe" ? ".exe" : "");
    layout.downloadDir = (dataDir() / "updates-download").string();
    return layout;
}

void UpdateNotifier::startInstall() {
    const UpdateCheckResult result = lastResult();
    if (result.status != UpdateCheckStatus::Available) return;
    if (installMode() == UpdateInstallMode::ManualDownload) { // nothing can be swapped here: send them to the website
        openDownloadPage();
        return;
    }
    m_localFailure.clear();
    std::string error;
    const UpdateLayout layout = makeLayout(&error);
    if (layout.appDir.empty()) {
        m_localFailure = error;
        return;
    }
    if (!m_session) m_session = std::make_unique<UpdateSession>(createDefaultHttpTransport());
    m_layout = layout;
    m_installingVersion = result.manifest.version;
    m_restartRequested = false;
    m_session->start(makeConfig(), result.manifest, layout);
}

void UpdateNotifier::cancelInstall() {
    if (m_session) m_session->cancel();
}

InstallState UpdateNotifier::installState() const {
    if (!m_localFailure.empty()) {
        InstallState failed;
        failed.phase = InstallPhase::Failed;
        failed.message = m_localFailure;
        return failed;
    }
    return m_session ? m_session->state() : InstallState();
}

void UpdateNotifier::restartToUpdate() {
    if (!m_session || m_session->state().phase != InstallPhase::Ready) return;
    m_restartRequested = true;
    if (m_hooks.requestQuit) m_hooks.requestQuit();
}

void UpdateNotifier::applyPendingRestart() {
    if (!m_restartRequested || !m_session || m_session->state().phase != InstallPhase::Ready) return;
    m_restartRequested = false;
    std::string error;
    const std::filesystem::path result = dataDir() / updateResultFileName(m_layout.appDir);
    if (!launchUpdater(m_layout, result.string(), currentVersion(), m_installingVersion, currentProcessId(), &error))
        Log::error("[Update] could not hand over to the updater: " + error);
    else
        Log::info("[Update] handed over to the updater for " + m_installingVersion);
}

UpdateConfig UpdateNotifier::makeConfig() const {
    const UpdateSettings s = settings();
    UpdateConfig config;
    config.channel = s.channel;
    config.founderKey = s.founderKey;
    config.currentVersion = currentVersion();
    config.platform = currentUpdatePlatform();
    std::memcpy(config.publicKey, bundledUpdatePublicKey(), 32);
    config.countThisWeek = mayCountUse(s, useWeekOf(std::time(nullptr)));
    return config;
}

void UpdateNotifier::save() const {
    if (m_hooks.settingsPath.empty()) return;
    writeFileAtomically(m_hooks.settingsPath, serializeUpdateSettings(settings()));
}

void UpdateNotifier::onResult(const UpdateCheckResult& result) {
    // Never the key, never the feed body: the status and one line.
    Log::info("[Update] " + std::string(result.status == UpdateCheckStatus::Available ? "available" : "no update") + ": " + result.detail);
    if (!m_hooks.postToMain) return;
    const std::weak_ptr<bool> alive = m_alive;
    m_hooks.postToMain([this, result, alive]() {
        if (!alive.expired()) afterCheck(result);
    });
}

void UpdateNotifier::afterCheck(const UpdateCheckResult& result) {
    UpdateSettings s = settings();
    const bool announce = shouldAnnounceUpdate(result.status, result.manifest.version, s);
    // One message at a time: the note about counting waits for a check that has nothing else to say.
    const bool tellAboutCount = !announce && s.countUse && !s.countNoticeShown && result.status != UpdateCheckStatus::NetworkError && m_hooks.showMessage;
    if (!announce && !tellAboutCount && !result.counted) return;
    if (announce) s.lastNotified = result.manifest.version;
    if (tellAboutCount) s.countNoticeShown = true;
    if (result.counted) s.countedWeek = useWeekOf(std::time(nullptr));
    setSettings(s);
    if (!m_hooks.showMessage) return;
    if (tellAboutCount) m_hooks.showMessage(countNoticeText());
    if (!announce) return;
    if (installMode() == UpdateInstallMode::ManualDownload)
        m_hooks.showMessage("Aestra " + result.manifest.version + " is available. Settings > Updates has the download.");
    else
        m_hooks.showMessage("Aestra " + result.manifest.version + " is available. Settings > Updates has the details.");
}

} // namespace Aestra

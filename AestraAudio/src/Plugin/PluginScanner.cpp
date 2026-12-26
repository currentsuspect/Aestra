// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.

#include "PluginScanner.h"

#include "AestraJSON.h"
#include "AestraLog.h"
#include "AestraPlatform.h"
#include "Plugin/BuiltInPlugins.h"
#include "Plugin/InternalPluginRegistry.h"
#include "Plugin/PluginHostStatus.h"
#include "Plugin/PluginScanProtocol.h"
#include "PluginHostProcess.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>
#include <thread>

namespace Aestra {
namespace Audio {

namespace {
constexpr uint32_t kScanCacheSchemaVersion = 2;

/// On Windows a VST3 bundle is a folder with the plugin itself inside, under the same ending:
/// Synth.vst3/Contents/x86_64-win/Synth.vst3. The folder is the plugin; what is in it is not a second one.
bool insideVst3Bundle(const std::filesystem::path& path) {
    for (auto part = path.parent_path(); part.has_relative_path(); part = part.parent_path())
        if (part.filename() == "Contents" && part.parent_path().extension() == ".vst3") return true;
    return false;
}

bool isVisiblePlugin(const PluginInfo& plugin) {
    auto& registry = InternalPluginRegistry::instance();
    if (plugin.format == PluginFormat::Internal) {
        return registry.isPluginAvailable(plugin.id);
    }
    return !registry.isRegisteredPlugin(plugin.id);
}

void sanitizeInternalPlugins(std::vector<PluginInfo>& plugins) {
    plugins.erase(std::remove_if(plugins.begin(), plugins.end(),
                                 [](const PluginInfo& plugin) { return !isVisiblePlugin(plugin); }),
                  plugins.end());
}

void mergeBuiltInPlugins(std::vector<PluginInfo>& plugins) {
    BuiltInPlugins::registerCoreBuiltIns();
    for (auto& builtIn : BuiltInPlugins::all()) {
        const auto it = std::find_if(plugins.begin(), plugins.end(),
                                     [&](const PluginInfo& existing) { return existing.id == builtIn.id; });
        if (it == plugins.end()) {
            plugins.push_back(std::move(builtIn));
        } else {
            *it = std::move(builtIn);
        }
    }
    sanitizeInternalPlugins(plugins);
}

std::string normalizedGenericPath(const std::filesystem::path& path) {
    std::error_code ec;
    std::filesystem::path normalizedPath = std::filesystem::weakly_canonical(path, ec);
    if (ec) {
        ec.clear();
        normalizedPath = std::filesystem::absolute(path, ec);
        if (ec) {
            normalizedPath = path;
        }
    }
    std::string normalized = normalizedPath.lexically_normal().generic_string();
    std::replace(normalized.begin(), normalized.end(), '\\', '/');
#ifdef _WIN32
    std::transform(normalized.begin(), normalized.end(), normalized.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
#endif
    while (normalized.size() > 1 && normalized.back() == '/') {
        normalized.pop_back();
    }
    return normalized;
}

bool pathIsOrUnder(const std::filesystem::path& path, const std::filesystem::path& root) {
    const std::string candidate = normalizedGenericPath(path);
    const std::string base = normalizedGenericPath(root);
    if (candidate == base) {
        return true;
    }
    return !base.empty() && candidate.size() > base.size() && candidate.compare(0, base.size(), base) == 0 &&
           candidate[base.size()] == '/';
}

/// The plugins in one VST3 or CLAP file, as the helper process sees them. Finding out means running the plugin's own code, and
/// a plugin that crashes there takes its process with it: so it is never loaded here, on any system, not even when the helper is
/// missing or got nowhere (nothing external can play without the helper anyway). Such a plugin is left out, with a log line
/// that names it. Until 0.9.0-beta.1 Windows scanned inside the app, and one bad plugin closed Aestra at every start.
std::vector<PluginInfo> scanInHelper(PluginFormat format, const std::filesystem::path& path, const std::atomic<bool>& cancelled) {
    // A first load can be slow: a big sample library, a licence check, a cold disk.
    constexpr auto kLongestScan = std::chrono::seconds(30);
    const bool vst3 = format == PluginFormat::VST3;
    const std::string file = path.string();
    const auto leaveOut = [&](const std::string& why) {
        Log::warning("[PluginScanner] Left out " + file + ": " + why);
        return std::vector<PluginInfo>{};
    };
    Log::info("[PluginScanner] Scanning " + file);
    if (const auto host = externalPluginHostStatus(); host.status != PluginHostStatus::Ok) return leaveOut(host.message);
    PluginHostProcess helper(defaultExternalPluginHostPath());
    if (!helper.start()) return leaveOut("the plugin helper did not start");
    if (!helper.sendLine(std::string("SCANALL ") + (vst3 ? "vst3 " : "clap ") + ScanProtocol::hexEncode(file)))
        return leaveOut("the plugin helper stopped");

    std::string reply;
    const auto deadline = std::chrono::steady_clock::now() + kLongestScan;
    while (!helper.readLine(reply, std::chrono::milliseconds(200), true)) { // a long list can take several rounds
        if (cancelled.load()) return {};
        if (!helper.isRunning() || helper.framingLost()) return leaveOut("it crashed while being scanned");
        if (std::chrono::steady_clock::now() >= deadline) return leaveOut("it did not answer in 30 seconds");
    }
    if (reply.compare(0, 2, "OK") != 0) return leaveOut("the helper said: " + reply);
    const std::string payload = reply.size() > 3 ? reply.substr(3) : std::string();
    if (vst3) return ScanProtocol::decodeRecords(payload, path);

    // One record per plugin in the bundle, ';' apart; fields (id,name,vendor,version,features) are hex, ',' apart.
    std::vector<PluginInfo> result;
    std::istringstream records(payload);
    std::string record;
    while (std::getline(records, record, ';')) {
        std::vector<std::string> field;
        std::istringstream parts(record);
        std::string part;
        while (std::getline(parts, part, ',')) field.push_back(ScanProtocol::hexDecode(part));
        field.resize(std::max<size_t>(field.size(), 5));
        PluginInfo info;
        info.id = field[0];
        info.name = field[1];
        info.vendor = field[2];
        info.version = field[3];
        info.category = field[4];
        info.format = PluginFormat::CLAP;
        info.type = info.category.find("instrument") != std::string::npos ||
                            info.category.find("synthesizer") != std::string::npos
                        ? PluginType::Instrument
                        : PluginType::Effect;
        info.path = path;
        info.hasEditor = true;
        if (info.isValid()) result.push_back(std::move(info));
    }
    return result;
}
} // namespace

PluginScanner::PluginScanner() {
    loadTrustedPaths(); // [SEC-RTM-005 Part B] Load user-configured trusted paths
    mergeBuiltInPlugins(m_scannedPlugins);
}

PluginScanner::~PluginScanner() {
    cancelScan();
    if (m_scanThread.joinable()) {
        m_scanThread.join();
    }
}

// ==============================
// Search Paths
// ==============================

void PluginScanner::addSearchPath(const std::filesystem::path& path) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_searchPaths.insert(path);
}

void PluginScanner::removeSearchPath(const std::filesystem::path& path) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_searchPaths.erase(path);
}

void PluginScanner::clearSearchPaths() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_searchPaths.clear();
}

std::vector<std::filesystem::path> PluginScanner::getSearchPaths() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return std::vector<std::filesystem::path>(m_searchPaths.begin(), m_searchPaths.end());
}

void PluginScanner::addDefaultSearchPaths() {
#ifdef _WIN32
    // Windows default paths
    addSearchPath("C:/Program Files/Common Files/VST3");
    addSearchPath("C:/Program Files/Common Files/CLAP");

    // User-specific paths
    if (const char* appdata = std::getenv("LOCALAPPDATA")) {
        addSearchPath(std::filesystem::path(appdata) / "Programs" / "Common" / "VST3");
        addSearchPath(std::filesystem::path(appdata) / "Programs" / "Common" / "CLAP");
    }
#elif __APPLE__
    // macOS default paths
    addSearchPath("/Library/Audio/Plug-Ins/VST3");
    addSearchPath("/Library/Audio/Plug-Ins/CLAP");

    if (const char* home = std::getenv("HOME")) {
        addSearchPath(std::filesystem::path(home) / "Library" / "Audio" / "Plug-Ins" / "VST3");
        addSearchPath(std::filesystem::path(home) / "Library" / "Audio" / "Plug-Ins" / "CLAP");
    }
#else
    // Linux default paths
    addSearchPath("/usr/lib/vst3");
    addSearchPath("/usr/local/lib/vst3");
    addSearchPath("/usr/lib/clap");
    addSearchPath("/usr/local/lib/clap");

    if (const char* home = std::getenv("HOME")) {
        addSearchPath(std::filesystem::path(home) / ".vst3");
        addSearchPath(std::filesystem::path(home) / ".clap");
    }
#endif
}

// ==============================
// Scanning
// ==============================

void PluginScanner::scanAsync(ScanProgressCallback progressCallback, ScanCompleteCallback completeCallback) {
    // Cancel any existing scan
    cancelScan();
    if (m_scanThread.joinable()) {
        m_scanThread.join();
    }

    m_scanning.store(true);
    m_cancelRequested.store(false);

    m_scanThread = std::thread([this, progressCallback, completeCallback]() {
        std::vector<PluginInfo> results;
        bool success = true;

        try {
            // Count total plugins first
            int totalCount = countPluginFiles();
            int currentIndex = 0;

            // Get search paths (thread-safe copy)
            std::vector<std::filesystem::path> paths;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                paths = std::vector<std::filesystem::path>(m_searchPaths.begin(), m_searchPaths.end());
            }

            // Scan each path
            for (const auto& path : paths) {
                if (m_cancelRequested.load()) {
                    success = false;
                    break;
                }

                if (std::filesystem::exists(path) && std::filesystem::is_directory(path)) {
                    scanDirectory(path, results, progressCallback, currentIndex, totalCount);
                }

                // A cancelled scan must not report partial results as success.
                if (m_cancelRequested.load()) {
                    success = false;
                    break;
                }
            }

            if (m_cancelRequested.load()) {
                success = false;
            }

            // Store results
            if (success) {
                mergeBuiltInPlugins(results);
                std::lock_guard<std::mutex> lock(m_mutex);
                m_scannedPlugins = std::move(results);
            }
        } catch (const std::exception& e) {
            Log::warning("[PluginScanner] Async scan failed: " + std::string(e.what()));
            success = false;
        } catch (...) {
            Log::warning("[PluginScanner] Async scan failed with unknown exception");
            success = false;
        }

        m_scanning.store(false);

        // Call completion callback OUTSIDE the mutex lock to prevent deadlock
        // when the callback tries to update UI that has its own mutex
        std::vector<PluginInfo> resultsCopy;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            resultsCopy = m_scannedPlugins;
        }

        if (completeCallback) {
            completeCallback(resultsCopy, success);
        }
    });
}

void PluginScanner::cancelScan() {
    m_cancelRequested.store(true);
    cancelOutstandingApprovals();
}

void PluginScanner::cancelAndJoin() {
    cancelScan();
    if (m_scanThread.joinable() && m_scanThread.get_id() != std::this_thread::get_id()) {
        m_scanThread.join();
    }
}

bool PluginScanner::registerOutstandingApproval(const std::shared_ptr<FirstLoadApprovalRequest>& request) {
    if (!request) {
        return false;
    }
    std::lock_guard<std::mutex> lock(m_approvalsMutex);
    if (m_cancelRequested.load()) {
        return false;
    }
    m_outstandingApprovals.insert(request);
    return true;
}

bool PluginScanner::isUntrustedPluginAcknowledged(const std::filesystem::path& path) const {
    const std::string pathKey = normalizedGenericPath(path);
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_seenUntrustedPlugins.find(pathKey) != m_seenUntrustedPlugins.end();
}

void PluginScanner::unregisterOutstandingApproval(const std::shared_ptr<FirstLoadApprovalRequest>& request) {
    if (!request) {
        return;
    }
    std::lock_guard<std::mutex> lock(m_approvalsMutex);
    m_outstandingApprovals.erase(request);
}

void PluginScanner::cancelOutstandingApprovals() {
    std::vector<std::shared_ptr<FirstLoadApprovalRequest>> pending;
    {
        std::lock_guard<std::mutex> lock(m_approvalsMutex);
        pending.assign(m_outstandingApprovals.begin(), m_outstandingApprovals.end());
    }
    // Resolve outside the tracking mutex: resolution takes the request's own mutex.
    for (const auto& request : pending) {
        request->cancel();
    }
}

bool PluginScanner::isScanning() const {
    return m_scanning.load();
}

std::vector<PluginInfo> PluginScanner::scanBlocking() {
    // A cancelled scan leaves the flag set, and only scanAsync cleared it: every
    // blocking scan after a cancel walked no directory and returned only the
    // built-ins (V82-H7). Stop any background scan first, as scanAsync does.
    cancelAndJoin();
    m_cancelRequested.store(false);

    // Get paths
    std::vector<std::filesystem::path> paths;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        paths = std::vector<std::filesystem::path>(m_searchPaths.begin(), m_searchPaths.end());
    }

    std::vector<PluginInfo> results;
    int totalCount = countPluginFiles();
    int currentIndex = 0;

    for (const auto& path : paths) {
        if (std::filesystem::exists(path) && std::filesystem::is_directory(path)) {
            scanDirectory(path, results, nullptr, currentIndex, totalCount);
        }
    }

    mergeBuiltInPlugins(results);

    // Store results
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_scannedPlugins = results;
    }

    return results;
}

std::vector<PluginInfo> PluginScanner::rescanPlugin(const std::filesystem::path& path) {
    const std::atomic<bool> notCancelled{false}; // a folder scan's cancel, which stays set, is not about this file
    if (path.extension() == ".vst3") return scanInHelper(PluginFormat::VST3, path, notCancelled);
    if (path.extension() == ".clap") return scanInHelper(PluginFormat::CLAP, path, notCancelled);
    return {};
}

// ==============================
// Results
// ==============================

std::vector<PluginInfo> PluginScanner::getScannedPlugins() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_scannedPlugins;
}

std::vector<PluginInfo> PluginScanner::getPluginsByType(PluginType type) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    std::vector<PluginInfo> result;
    for (const auto& p : m_scannedPlugins) {
        if (p.type == type) {
            result.push_back(p);
        }
    }
    return result;
}

std::vector<PluginInfo> PluginScanner::getPluginsByFormat(PluginFormat format) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    std::vector<PluginInfo> result;
    for (const auto& p : m_scannedPlugins) {
        if (p.format == format) {
            result.push_back(p);
        }
    }
    return result;
}

const PluginInfo* PluginScanner::findPlugin(const std::string& id) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (const auto& p : m_scannedPlugins) {
        if (p.id == id) {
            return &p;
        }
    }
    return nullptr;
}

std::vector<PluginInfo> PluginScanner::searchPlugins(const std::string& query) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    std::vector<PluginInfo> result;

    // Convert query to lowercase
    std::string lowerQuery = query;
    std::transform(lowerQuery.begin(), lowerQuery.end(), lowerQuery.begin(),
                   [](unsigned char c) { return std::tolower(c); });

    for (const auto& p : m_scannedPlugins) {
        // Convert name and vendor to lowercase for comparison
        std::string lowerName = p.name;
        std::string lowerVendor = p.vendor;
        std::transform(lowerName.begin(), lowerName.end(), lowerName.begin(),
                       [](unsigned char c) { return std::tolower(c); });
        std::transform(lowerVendor.begin(), lowerVendor.end(), lowerVendor.begin(),
                       [](unsigned char c) { return std::tolower(c); });

        if (lowerName.find(lowerQuery) != std::string::npos || lowerVendor.find(lowerQuery) != std::string::npos) {
            result.push_back(p);
        }
    }

    return result;
}

// ==============================
// Cache Persistence
// ==============================

bool PluginScanner::saveScanCache(const std::filesystem::path& cachePath) const {
    std::lock_guard<std::mutex> lock(m_mutex);

    try {
        std::ofstream file(cachePath, std::ios::binary);
        if (!file.is_open())
            return false;

        // Write header
        const char magic[4] = {'N', 'P', 'S', 'C'}; // Aestra Plugin Scan Cache
        file.write(magic, 4);

        uint32_t version = kScanCacheSchemaVersion;
        file.write(reinterpret_cast<const char*>(&version), sizeof(version));

        // Write plugin count
        uint32_t count = static_cast<uint32_t>(m_scannedPlugins.size());
        file.write(reinterpret_cast<const char*>(&count), sizeof(count));

        // Write each plugin
        for (const auto& p : m_scannedPlugins) {
            // Write strings (length-prefixed)
            auto writeString = [&file](const std::string& s) {
                uint32_t len = static_cast<uint32_t>(s.size());
                file.write(reinterpret_cast<const char*>(&len), sizeof(len));
                file.write(s.data(), len);
            };

            writeString(p.id);
            writeString(p.name);
            writeString(p.vendor);
            writeString(p.version);
            writeString(p.category);
            writeString(p.path.string());

            file.write(reinterpret_cast<const char*>(&p.format), sizeof(p.format));
            file.write(reinterpret_cast<const char*>(&p.type), sizeof(p.type));
            file.write(reinterpret_cast<const char*>(&p.numAudioInputs), sizeof(p.numAudioInputs));
            file.write(reinterpret_cast<const char*>(&p.numAudioOutputs), sizeof(p.numAudioOutputs));
            file.write(reinterpret_cast<const char*>(&p.hasMidiInput), sizeof(p.hasMidiInput));
            file.write(reinterpret_cast<const char*>(&p.hasMidiOutput), sizeof(p.hasMidiOutput));
            file.write(reinterpret_cast<const char*>(&p.hasEditor), sizeof(p.hasEditor));

            // [SEC-RTM-006] Cache the file modification time for integrity verification
            std::error_code ec;
            auto mtime = std::filesystem::last_write_time(p.path, ec);
            uint64_t mtimeBits = ec ? 0 : mtime.time_since_epoch().count();
            file.write(reinterpret_cast<const char*>(&mtimeBits), sizeof(mtimeBits));
        }

        return true;
    } catch (const std::exception& e) {
        Log::warning("[PluginScanner] Failed to save scan cache: " + std::string(e.what()));
        return false;
    } catch (...) {
        Log::warning("[PluginScanner] Failed to save scan cache with unknown exception");
        return false;
    }
}

bool PluginScanner::loadScanCache(const std::filesystem::path& cachePath) {
    std::lock_guard<std::mutex> lock(m_mutex);

    try {
        std::ifstream file(cachePath, std::ios::binary);
        if (!file.is_open())
            return false;

        // Read header
        char magic[4];
        file.read(magic, 4);
        if (magic[0] != 'N' || magic[1] != 'P' || magic[2] != 'S' || magic[3] != 'C') {
            return false;
        }

        uint32_t version;
        file.read(reinterpret_cast<char*>(&version), sizeof(version));
        if (version != kScanCacheSchemaVersion)
            return false;

        // Read plugin count
        uint32_t count;
        file.read(reinterpret_cast<char*>(&count), sizeof(count));

        // [SEC-RTM-010] Guard against crafted cache files with massive counts
        constexpr uint32_t kMaxCachedPlugins = 10000;
        if (count > kMaxCachedPlugins) {
            return false;
        }

        std::vector<PluginInfo> plugins;
        plugins.reserve(count);

        // Read each plugin
        // [SEC-RTM-010] String length cap: no single metadata string > 64 KB
        constexpr uint32_t kMaxStringLen = 65536;
        auto readString = [&file, kMaxStringLen]() -> std::string {
            uint32_t len;
            file.read(reinterpret_cast<char*>(&len), sizeof(len));
            if (!file.good())
                return "";
            if (len > kMaxStringLen)
                return "";
            std::string s(len, '\0');
            file.read(s.data(), len);
            if (!file.good())
                return "";
            return s;
        };

        for (uint32_t i = 0; i < count; ++i) {
            PluginInfo p;
            p.id = readString();
            p.name = readString();
            p.vendor = readString();
            p.version = readString();
            p.category = readString();
            p.path = readString();

            file.read(reinterpret_cast<char*>(&p.format), sizeof(p.format));
            file.read(reinterpret_cast<char*>(&p.type), sizeof(p.type));
            file.read(reinterpret_cast<char*>(&p.numAudioInputs), sizeof(p.numAudioInputs));
            file.read(reinterpret_cast<char*>(&p.numAudioOutputs), sizeof(p.numAudioOutputs));
            file.read(reinterpret_cast<char*>(&p.hasMidiInput), sizeof(p.hasMidiInput));
            file.read(reinterpret_cast<char*>(&p.hasMidiOutput), sizeof(p.hasMidiOutput));
            file.read(reinterpret_cast<char*>(&p.hasEditor), sizeof(p.hasEditor));

            // [SEC-RTM-006] Verify file integrity: compare cached mtime with current mtime
            bool integrityOk = true;
            if (version >= 2) {
                uint64_t cachedMtimeBits = 0;
                file.read(reinterpret_cast<char*>(&cachedMtimeBits), sizeof(cachedMtimeBits));
                if (cachedMtimeBits != 0) {
                    std::error_code ec;
                    auto currentMtime = std::filesystem::last_write_time(p.path, ec);
                    if (!ec) {
                        uint64_t currentMtimeBits = currentMtime.time_since_epoch().count();
                        if (currentMtimeBits != cachedMtimeBits) {
                            integrityOk = false; // File modified — needs rescan
                        }
                    }
                }
            }

            if (!p.isValid() || !integrityOk || insideVst3Bundle(p.path)) {
                // Skip invalid or tampered entries, and the doubles an older Aestra listed
                continue;
            }
            plugins.push_back(std::move(p));
        }

        mergeBuiltInPlugins(plugins);
        m_scannedPlugins = std::move(plugins);
        return true;
    } catch (const std::exception& e) {
        Log::warning("[PluginScanner] Failed to load scan cache: " + std::string(e.what()));
        return false;
    } catch (...) {
        Log::warning("[PluginScanner] Failed to load scan cache with unknown exception");
        return false;
    }
}

void PluginScanner::clearCache() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_scannedPlugins.clear();
    mergeBuiltInPlugins(m_scannedPlugins);
    m_fileTimestamps.clear();
}

bool PluginScanner::isPluginModified(const std::filesystem::path& pluginPath) const {
    std::lock_guard<std::mutex> lock(m_mutex);

    auto it = m_fileTimestamps.find(pluginPath.string());
    if (it == m_fileTimestamps.end()) {
        return true; // Not in cache, consider modified
    }

    try {
        auto currentTime = std::filesystem::last_write_time(pluginPath);
        return currentTime != it->second;
    } catch (const std::exception& e) {
        Log::warning("[PluginScanner] Failed to check plugin timestamp: " + pluginPath.string() + ": " +
                     std::string(e.what()));
        return true;
    } catch (...) {
        Log::warning("[PluginScanner] Failed to check plugin timestamp: " + pluginPath.string());
        return true;
    }
}

// ==============================
// Internal Scanning Methods
// ==============================

void PluginScanner::scanDirectory(const std::filesystem::path& dir, std::vector<PluginInfo>& results,
                                  ScanProgressCallback callback, int& currentIndex, int totalCount) {
    try {
        for (const auto& entry : std::filesystem::recursive_directory_iterator(
                 dir, std::filesystem::directory_options::skip_permission_denied)) {
            if (m_cancelRequested.load()) {
                return;
            }

            if (!entry.is_regular_file() && !entry.is_directory()) {
                continue;
            }

            const auto& path = entry.path();
            std::vector<PluginInfo> scanned;

            const bool isVst3 = path.extension() == ".vst3";
            const bool isClap = path.extension() == ".clap" && entry.is_regular_file();
            if ((!isVst3 && !isClap) || insideVst3Bundle(path)) {
                continue;
            }
            // On Windows a name can hold letters its language setting has no code for, and string() throws (#1625). That is
            // one plugin left out, not the rest of the folder.
            try {
                (void)path.string();
            } catch (const std::exception&) {
                Log::warning("[PluginScanner] Left out " + path.u8string() + ": its name cannot be read here");
                continue;
            }

            if (!checkPathTrusted(path)) {
                FirstLoadWarningCallback warningCb;
                bool allowed = false;
                const std::string pathKey = normalizedGenericPath(path);
                {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    if (m_seenUntrustedPlugins.find(pathKey) != m_seenUntrustedPlugins.end()) {
                        allowed = true;
                    } else {
                        warningCb = m_firstLoadWarningCb;
                    }
                }

                if (warningCb) {
                    allowed = warningCb(path, path.stem().string());
                }

                // A cancellation while waiting for approval means deny.
                if (m_cancelRequested.load()) {
                    allowed = false;
                }

                if (!allowed) {
                    Log::warning("[PluginSecurity] Skipping untrusted plugin before binary load: " + path.string());
                    continue;
                }

                std::lock_guard<std::mutex> lock(m_mutex);
                m_seenUntrustedPlugins.insert(pathKey);
            }

            // VST3 plugins are bundles (directories on Windows, .vst3 extension)
            if (isVst3) {
                scanned = scanVST3Plugin(path);
            }
            // CLAP plugins are DLLs with .clap extension
            else if (isClap) {
                scanned = scanCLAPPlugin(path);
            }

            if (!scanned.empty()) {
                ++currentIndex;

                if (callback) {
                    callback(path.string(), currentIndex, totalCount);
                }

                for (auto& info : scanned) {
                    results.push_back(std::move(info));
                }

                // Store timestamp
                {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    m_fileTimestamps[path.string()] = std::filesystem::last_write_time(path);
                }
            }
        }
    } catch (const std::filesystem::filesystem_error& e) {
        Log::warning("[PluginScanner] Skipping inaccessible plugin directory " + dir.string() + ": " +
                     std::string(e.what()));
    } catch (const std::exception& e) {
        Log::warning("[PluginScanner] Failed while scanning directory " + dir.string() + ": " +
                     std::string(e.what()));
    } catch (...) {
        Log::warning("[PluginScanner] Failed while scanning directory " + dir.string());
    }
}

std::vector<PluginInfo> PluginScanner::scanVST3Plugin(const std::filesystem::path& path) {
    return scanInHelper(PluginFormat::VST3, path, m_cancelRequested);
}

std::vector<PluginInfo> PluginScanner::scanCLAPPlugin(const std::filesystem::path& path) {
    return scanInHelper(PluginFormat::CLAP, path, m_cancelRequested);
}

int PluginScanner::countPluginFiles() const {
    int count = 0;

    std::vector<std::filesystem::path> paths;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        paths = std::vector<std::filesystem::path>(m_searchPaths.begin(), m_searchPaths.end());
    }

    for (const auto& path : paths) {
        try {
            if (!std::filesystem::exists(path))
                continue;

            for (const auto& entry : std::filesystem::recursive_directory_iterator(
                     path, std::filesystem::directory_options::skip_permission_denied)) {
                const bool plugin = entry.path().extension() == ".vst3" || entry.path().extension() == ".clap";
                if (plugin && !insideVst3Bundle(entry.path())) {
                    ++count;
                }
            }
        } catch (const std::exception& e) {
            Log::warning("[PluginScanner] Failed while counting plugins in " + path.string() + ": " +
                         std::string(e.what()));
        } catch (...) {
            Log::warning("[PluginScanner] Failed while counting plugins in " + path.string());
        }
    }

    return count;
}

// ==============================
// Security: Trusted Paths (SEC-RTM-005)
// ==============================

// Static method: only checks system paths (no member access)
bool PluginScanner::isTrustedPath(const std::filesystem::path& path) {
    // Linux: system-wide paths are trusted
    if (pathIsOrUnder(path, "/usr/lib/vst3") || pathIsOrUnder(path, "/usr/lib/clap") ||
        pathIsOrUnder(path, "/usr/local/lib/vst3") || pathIsOrUnder(path, "/usr/local/lib/clap")) {
        return true;
    }

    // Windows: Program Files paths are trusted
    if (pathIsOrUnder(path, "C:/Program Files/Common Files/VST3") ||
        pathIsOrUnder(path, "C:/Program Files/Common Files/CLAP")) {
        return true;
    }

    // macOS: system Library paths are trusted
    if (pathIsOrUnder(path, "/Library/Audio/Plug-Ins/VST3") || pathIsOrUnder(path, "/Library/Audio/Plug-Ins/CLAP")) {
        return true;
    }

    // Everything else (user home directories, custom paths) is untrusted
    // Note: User-configured paths checked in non-static checkPath() below
    return false;
}

// Non-static method: checks both system AND user-configured paths (RTM-005 Part B)
bool PluginScanner::checkPathTrusted(const std::filesystem::path& path) const {
    // First check system paths (static method)
    if (isTrustedPath(path)) {
        return true;
    }

    // Then check user-configured paths
    std::lock_guard<std::mutex> lock(m_mutex);
    for (const auto& trusted : m_userTrustedPaths) {
        if (pathIsOrUnder(path, trusted)) {
            return true;
        }
    }

    return false;
}

// [SEC-RTM-005 Part B] User-configured trusted paths
void PluginScanner::addTrustedPath(const std::filesystem::path& path) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        const std::filesystem::path normalized = path.lexically_normal();
        const auto it = std::find_if(m_userTrustedPaths.begin(), m_userTrustedPaths.end(), [&](const auto& existing) {
            return normalizedGenericPath(existing) == normalizedGenericPath(normalized);
        });
        if (it == m_userTrustedPaths.end()) {
            m_userTrustedPaths.push_back(normalized);
        }
    }
    saveTrustedPaths();
}

void PluginScanner::removeTrustedPath(const std::filesystem::path& path) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto normalized = path.lexically_normal();
        m_userTrustedPaths.erase(std::remove_if(m_userTrustedPaths.begin(), m_userTrustedPaths.end(),
                                                [&normalized](const std::filesystem::path& p) {
                                                    return normalizedGenericPath(p) ==
                                                           normalizedGenericPath(normalized);
                                                }),
                                 m_userTrustedPaths.end());
    }
    saveTrustedPaths();
}

std::vector<std::filesystem::path> PluginScanner::getTrustedPaths() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_userTrustedPaths;
}

void PluginScanner::loadTrustedPaths() {
    // Load user-configured trusted paths from JSON file
    std::lock_guard<std::mutex> lock(m_mutex);
    m_userTrustedPaths.clear();

    try {
        // Try to get app data directory from platform utils
        std::filesystem::path configPath;
        if (Aestra::Platform::isInitialized()) {
            auto* utils = Aestra::Platform::getUtils();
            if (!utils) {
                return;
            }
            std::error_code ec;
            std::filesystem::path appDataDir(utils->getAppDataPath("Aestra"));
            if (!appDataDir.empty()) {
                std::filesystem::create_directories(appDataDir, ec);
                configPath = appDataDir / "trusted_paths.json";
            }
        } else {
            return;
        }

        if (configPath.empty() || !std::filesystem::exists(configPath)) {
            return; // No config location available yet
        }

        std::ifstream file(configPath);
        if (!file.is_open()) {
            return;
        }

        // Check file size before reading entire file into memory
        file.seekg(0, std::ios::end);
        if (!file.good()) {
            return;
        }
        const size_t fileSize = static_cast<size_t>(file.tellg());
        file.seekg(0, std::ios::beg);
        constexpr size_t kMaxTrustedPathsFileBytes = 1024 * 1024;
        if (fileSize > kMaxTrustedPathsFileBytes) {
            Log::warning("[PluginScanner] Trusted paths config too large; ignoring");
            return;
        }

        std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

        constexpr size_t kMaxTrustedPaths = 1024;
        constexpr size_t kMaxTrustedPathBytes = 32768;
        JSON root = JSON::parse(content);
        if (!root.isObject() || !root.has("paths") || !root["paths"].isArray()) {
            return;
        }

        const JSON& paths = root["paths"];
        for (size_t i = 0; i < paths.size() && m_userTrustedPaths.size() < kMaxTrustedPaths; ++i) {
            if (!paths[i].isString()) {
                continue;
            }
            const std::string& pathStr = paths[i].asString();
            if (pathStr.empty() || pathStr.size() > kMaxTrustedPathBytes) {
                continue;
            }
            std::filesystem::path normalized = std::filesystem::path(pathStr).lexically_normal();
            const auto it =
                std::find_if(m_userTrustedPaths.begin(), m_userTrustedPaths.end(), [&](const auto& existing) {
                    return normalizedGenericPath(existing) == normalizedGenericPath(normalized);
                });
            if (it == m_userTrustedPaths.end()) {
                m_userTrustedPaths.push_back(std::move(normalized));
            }
        }

        Log::info("[PluginScanner] Loaded " + std::to_string(m_userTrustedPaths.size()) + " trusted paths from config");

    } catch (const std::exception& e) {
        Log::warning("[PluginScanner] Failed to load trusted paths: " + std::string(e.what()));
    }
}

void PluginScanner::saveTrustedPaths() const {
    // Save user-configured trusted paths to JSON file
    try {
        std::filesystem::path configPath;

        // Try to get app data directory from platform utils
        if (Aestra::Platform::isInitialized()) {
            auto* utils = Aestra::Platform::getUtils();
            if (!utils) {
                return;
            }
            std::error_code ec;
            std::filesystem::path appDataDir(utils->getAppDataPath("Aestra"));
            if (!appDataDir.empty()) {
                std::filesystem::create_directories(appDataDir, ec);
                configPath = appDataDir / "trusted_paths.json";
            }
        } else {
            return;
        }

        if (configPath.empty()) {
            Log::warning("[PluginScanner] No config path available to save trusted paths");
            return;
        }

        JSON root = JSON::object();
        JSON paths = JSON::array();
        size_t trustedPathCount = 0;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            trustedPathCount = m_userTrustedPaths.size();
            for (const auto& trustedPath : m_userTrustedPaths) {
                paths.push(trustedPath.lexically_normal().string());
            }
        }
        root.set("paths", paths);

        // Write file
        std::ofstream file(configPath);
        if (!file.is_open()) {
            Log::warning("[PluginScanner] Failed to open config file for trusted paths");
            return;
        }
        file << root.toString(2) << "\n";
        file.close();

        Log::info("[PluginScanner] Saved " + std::to_string(trustedPathCount) + " trusted paths to config");

    } catch (const std::exception& e) {
        Log::warning("[PluginScanner] Failed to save trusted paths: " + std::string(e.what()));
    }
}

void PluginScanner::setFirstLoadWarningCallback(FirstLoadWarningCallback cb) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_firstLoadWarningCb = std::move(cb);
}

} // namespace Audio
} // namespace Aestra

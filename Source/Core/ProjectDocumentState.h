// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>

namespace Aestra {

/**
 * @brief Tracks the distinct file identities involved in one editing session.
 *
 * The canonical path is the only path targeted by an ordinary Save. Autosave,
 * recovery, and snapshot paths are sources of session state, never implicit
 * canonical documents.
 */
class ProjectDocumentState {
public:
    enum class SourceKind { Untitled, Canonical, Recovery, Snapshot };
    /// Why Save must not replace the project's own file.
    enum class Protection { None, Damaged, FromNewerAestra };

    void startUntitled(std::string autosavePath) {
        m_canonicalPath.clear();
        m_autosavePath = std::move(autosavePath);
        m_recoveryPath.clear();
        m_snapshotPath.clear();
        m_protection = Protection::None;
        m_sourceKind = SourceKind::Untitled;
    }

    void openCanonical(std::string canonicalPath) {
        m_canonicalPath = std::move(canonicalPath);
        m_recoveryPath.clear();
        m_snapshotPath.clear();
        m_protection = Protection::None;
        m_sourceKind = m_canonicalPath.empty() ? SourceKind::Untitled : SourceKind::Canonical;
    }

    void recoverFrom(std::string recoveryPath, std::string canonicalPath = {}) {
        m_canonicalPath = std::move(canonicalPath);
        m_recoveryPath = std::move(recoveryPath);
        m_snapshotPath.clear();
        m_protection = Protection::None;
        m_sourceKind = SourceKind::Recovery;
    }

    void restoreSnapshot(std::string snapshotPath, std::string canonicalPath) {
        m_canonicalPath = std::move(canonicalPath);
        m_recoveryPath.clear();
        m_snapshotPath = std::move(snapshotPath);
        m_protection = Protection::None;
        m_sourceKind = SourceKind::Snapshot;
    }

    void adoptCanonical(std::string canonicalPath) {
        m_canonicalPath = std::move(canonicalPath);
        m_recoveryPath.clear();
        m_snapshotPath.clear();
        m_protection = Protection::None;
        m_sourceKind = m_canonicalPath.empty() ? SourceKind::Untitled : SourceKind::Canonical;
    }

    const std::string& canonicalPath() const { return m_canonicalPath; }
    const std::string& autosavePath() const { return m_autosavePath; }
    void setAutosavePath(std::string path) { m_autosavePath = std::move(path); }

    static std::string autosavePathForProject(const std::string& autosavesRoot, const std::string& canonicalPath) {
        std::string root = autosavesRoot;
        while (root.size() > 1 && root.back() == '/')
            root.pop_back();
        uint64_t hash = 1469598103934665603ull;
        for (const unsigned char c : canonicalPath) {
            hash ^= c;
            hash *= 1099511628211ull;
        }
        char hex[17];
        std::snprintf(hex, sizeof(hex), "%016llx", static_cast<unsigned long long>(hash));
        std::string file = canonicalPath;
        const size_t slash = file.find_last_of("/\\");
        if (slash != std::string::npos)
            file = file.substr(slash + 1);
        const size_t dot = file.find_last_of('.');
        if (dot != std::string::npos && dot > 0)
            file = file.substr(0, dot);
        std::string stem;
        for (const char c : file) {
            const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' ||
                            c == '-' || c == '_';
            stem.push_back(ok ? c : '_');
            if (stem.size() >= 40)
                break;
        }
        if (stem.empty())
            stem = "project";
        return root + "/" + stem + "-" + hex + "/autosave.aes";
    }

    static std::string autosavePathForUntitled(const std::string& autosavesRoot, const std::string& sessionToken,
                                               uint64_t untitledIndex) {
        std::string root = autosavesRoot;
        while (root.size() > 1 && root.back() == '/')
            root.pop_back();
        std::string token;
        for (const char c : sessionToken) {
            const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' ||
                            c == '-' || c == '_';
            token.push_back(ok ? c : '_');
            if (token.size() >= 32)
                break;
        }
        if (token.empty())
            token = "session";
        return root + "/untitled-" + token + "-" + std::to_string(untitledIndex) + "/autosave.aes";
    }
    const std::string& recoveryPath() const { return m_recoveryPath; }
    const std::string& snapshotPath() const { return m_snapshotPath; }
    SourceKind sourceKind() const { return m_sourceKind; }
    void protectCanonicalFromOverwrite(Protection why = Protection::Damaged) { m_protection = why; }
    bool requiresSaveAs() const { return m_canonicalPath.empty() || isOverwriteProtected(); }
    Protection protection() const { return m_protection; }
    bool isOverwriteProtected() const { return m_protection != Protection::None; }
    bool isRecovered() const { return m_sourceKind == SourceKind::Recovery; }
    bool isSnapshotRestore() const { return m_sourceKind == SourceKind::Snapshot; }

    /** @brief The project as people name it: the file's stem, or "Untitled". */
    std::string displayName() const {
        if (m_canonicalPath.empty()) return "Untitled";
        const size_t slash = m_canonicalPath.find_last_of("/\\");
        std::string name = slash == std::string::npos ? m_canonicalPath : m_canonicalPath.substr(slash + 1);
        const size_t dot = name.find_last_of('.');
        if (dot != std::string::npos && dot > 0) name.erase(dot);
        return name;
    }

    /** @brief A document condition worth stating instead of Saved/Unsaved, or empty. */
    std::string statusNote() const {
        if (m_protection == Protection::Damaged) return "Integrity warning";
        if (m_protection == Protection::FromNewerAestra) return "From a newer Aestra";
        if (isRecovered()) return "Recovered";
        if (isSnapshotRestore()) return "Snapshot";
        return {};
    }

    std::string windowTitle() const {
        std::string title = m_canonicalPath.empty() ? "Untitled - Aestra" : m_canonicalPath + " - Aestra";
        if (isRecovered()) {
            title = "Recovered - " + title;
        } else if (isSnapshotRestore()) {
            title = "Snapshot Restore - " + title;
        }
        if (m_protection == Protection::Damaged) {
            title = "Integrity Warning - " + title;
        }
        return title;
    }

private:
    std::string m_canonicalPath;
    std::string m_autosavePath;
    std::string m_recoveryPath;
    std::string m_snapshotPath;
    Protection m_protection{Protection::None};
    SourceKind m_sourceKind{SourceKind::Untitled};
};

/// The path a project is saved to always ends in a project extension. Linux file pickers often ignore the dialog's
/// default extension, so "Song" was saved as an extensionless file the Open dialog could not see (13 Dec 2026).
/// "Song" -> "Song.aes"; "Song.v2" -> "Song.v2.aes"; "Song.aes" / "Song.AESTRA" stay as they are.
inline std::string withProjectExtension(const std::string& path) {
    if (path.empty()) return path;
    const size_t slash = path.find_last_of("/\\");
    const size_t dot = path.find_last_of('.');
    if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) {
        std::string ext = path.substr(dot);
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (ext == ".aes" || ext == ".aestra" || ext == ".madproj") return path;
    }
    return path + ".aes";
}

} // namespace Aestra

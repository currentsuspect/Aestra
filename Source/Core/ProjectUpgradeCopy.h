// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "../AestraCore/include/AestraJSON.h"
#include "../AestraCore/include/AestraLog.h"
#include "ProjectVersion.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

namespace Aestra {
namespace ProjectUpgradeCopy {

/// Where a project's last pre-upgrade file is kept: "Song.aes" from schema v3
/// is kept as "Song.v3.aes" beside it.
inline std::string pathFor(const std::string& projectPath, int schemaVersion) {
    const std::filesystem::path p(projectPath);
    return (p.parent_path() / (p.stem().string() + ".v" + std::to_string(schemaVersion) + p.extension().string()))
        .string();
}

/// Where a file a newer Aestra wrote is kept: "Song.newer.aes", then "Song.newer-2.aes". Each one holds other work,
/// so none is ever replaced.
inline std::string newerPathFor(const std::string& projectPath) {
    const std::filesystem::path p(projectPath);
    std::error_code ec;
    for (int n = 1;; ++n) {
        const std::string mark = n == 1 ? ".newer" : ".newer-" + std::to_string(n);
        const auto copy = p.parent_path() / (p.stem().string() + mark + p.extension().string());
        if (!std::filesystem::exists(copy, ec)) return copy.string();
    }
}

/// What became of the copy: Failed only for a newer Aestra's file, which must then not be written over.
enum class Kept { NotNeeded, Copied, Failed };

/**
 * @brief Before a save overwrites @p projectPath, keep it if an older schema, or a newer Aestra, wrote it.
 *
 * .bak rotates on every save and history snapshots are pruned, so without this
 * the last file an older Aestra can open is gone after two saves. The copy is
 * made once and never replaced: it is the file as the older version last wrote
 * it. An unreadable file is left alone and the save goes ahead.
 *
 * An older schema's copy that cannot be made does not stop the save: this Aestra knows all that file holds.
 *
 * @param beside the file the copy is named after and put next to, when that is not @p projectPath itself.
 */
inline Kept keepBeforeSave(const std::string& projectPath, int currentVersion, const std::string& beside = {}) {
    namespace fs = std::filesystem;
    std::ifstream in(projectPath, std::ios::binary);
    if (!in) return Kept::NotNeeded;
    std::ostringstream text;
    text << in.rdbuf();
    JSON root;
    try {
        root = JSON::parse(text.str());
    } catch (...) {
        return Kept::NotNeeded;
    }
    if (!root.isObject() || !root.has("version") || !root["version"].isNumber() ||
        !std::isfinite(root["version"].asNumber())) {
        return Kept::NotNeeded;
    }
    const int version = static_cast<int>(root["version"].asNumber());
    const bool newer = ProjectVersion::isFromNewer(root);
    if (version <= 0 || (version >= currentVersion && !newer)) return Kept::NotNeeded;

    const std::string copyPath = newer ? newerPathFor(beside.empty() ? projectPath : beside) : pathFor(projectPath, version);
    std::error_code ec;
    if (!newer && fs::exists(copyPath, ec)) return Kept::NotNeeded; // made by an earlier save
    fs::copy_file(projectPath, copyPath, fs::copy_options::none, ec);
    if (ec) {
        Log::warning(std::string(newer ? "The newer Aestra's file could not be copied" : "Pre-upgrade copy failed (non-fatal)") + ": " + ec.message());
        std::error_code partial;
        if (newer && ec != std::errc::file_exists) fs::remove(copyPath, partial); // half a copy is not a copy
        return newer ? Kept::Failed : Kept::NotNeeded;
    }
    Log::info("[ProjectSave] Kept the schema v" + std::to_string(version) + " file as " + copyPath +
              " before saving as v" + std::to_string(currentVersion));
    return Kept::Copied;
}

/**
 * @brief Before autosave goes on after a recovery: keep what a newer Aestra autosaved.
 *
 * Autosave writes over @p candidates' first file and prunes the backups, which are the rest. So the first one, and the
 * one that was opened, get a copy beside the first, where nothing is pruned.
 * @return false when one of them could not be read or copied; autosave must then not go on there.
 */
inline bool keepNewerAutosaves(const std::vector<std::string>& candidates, const std::string& opened, int currentVersion) {
    if (candidates.empty()) return true;
    const std::string& main = candidates.front();
    const auto safe = [&](const std::string& file) {
        std::ifstream in(file, std::ios::binary);
        std::ostringstream text;
        std::error_code ec;
        if (!in || !(text << in.rdbuf())) return !std::filesystem::exists(file, ec) && !ec; // there, but unreadable: not known to be ours
        try {
            if (!ProjectVersion::isFromNewer(JSON::parse(text.str()))) return true;
        } catch (...) {
            return true;
        }
        return keepBeforeSave(file, currentVersion, main) != Kept::Failed;
    };
    return safe(main) && (opened == main || opened.empty() || safe(opened));
}

} // namespace ProjectUpgradeCopy
} // namespace Aestra

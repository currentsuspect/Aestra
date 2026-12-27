// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// Where a project's audio sources live on disk. Shared by ProjectSerializer::load (which attaches the audio)
// and the app's project opener (which decodes it ahead on a background thread while the loading animation
// runs). Kept out of ProjectSerializer.cpp, which is size-pinned.

#include "AestraJSON.h"
#include "ProjectSerializer.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <system_error>
#include <vector>

namespace Aestra {
namespace ProjectAssets {

inline constexpr uintmax_t kMaxProjectFileBytes = 256ull * 1024ull * 1024ull; // same cap the loader applies
inline constexpr size_t kMaxStoredPathBytes = 32768;
inline constexpr size_t kMaxStoredNameBytes = 4096;
inline constexpr const char* kSamplesFolder = "Samples"; ///< beside a collected project (CollectAndSave.h)

inline std::string lowerCase(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

/// A name as the project file can hold it. A save checks its own file with the loader's limits, so a longer name (a wall
/// of text pasted into a track) stopped the whole song from saving. It is cut instead, never inside a letter.
inline std::string storedName(const std::string& name) {
    if (name.size() <= kMaxStoredNameBytes) return name;
    size_t end = kMaxStoredNameBytes;
    while (end > 0 && (static_cast<unsigned char>(name[end]) & 0xC0) == 0x80) --end;
    return name.substr(0, end);
}

inline bool hasDecodableAudioExtension(const std::filesystem::path& path) {
    const std::string ext = lowerCase(path.extension().string());
    return ext == ".wav" || ext == ".wave" || ext == ".mp3" || ext == ".flac" || ext == ".ogg" || ext == ".aiff" ||
           ext == ".aif" || ext == ".m4a";
}

/// A stored path made absolute against the project file (or the asset base a rollback load passes).
inline std::filesystem::path resolveProjectAssetPath(const std::filesystem::path& projectPath,
                                                     const std::string& storedPath) {
    std::filesystem::path assetPath(storedPath);
    if (assetPath.is_relative() && projectPath.has_parent_path()) {
        assetPath = projectPath.parent_path() / assetPath;
    }
    return assetPath.lexically_normal();
}

inline bool isRegularDecodableAsset(const std::filesystem::path& path) {
    std::error_code ec;
    return hasDecodableAudioExtension(path) && std::filesystem::is_regular_file(path, ec) && !ec;
}

/// The last part of a stored path, by hand: one stored on Windows has to be read on Linux too.
inline std::string fileNameOf(const std::string& storedPath) { return storedPath.substr(storedPath.find_last_of("/\\") + 1); }

/// Another way to write @p path, for the same file: "a/b.wav" becomes "a/./b.wav". The loader keeps one source per path, so
/// two sources on one file have to be written differently to stay two.
inline std::string sameFileOtherwise(std::string path) {
    const size_t slash = path.find_last_of('/');
    return path.insert(slash == std::string::npos ? 0 : slash + 1, "./");
}

/// Where a stored path's file is: where it says, else in the Samples folder beside the project, for a song that was
/// collected and then moved or sent. Empty when it is in neither.
inline std::filesystem::path locateAsset(const std::filesystem::path& projectPath, const std::string& storedPath) {
    if (storedPath.empty() || storedPath.size() > kMaxStoredPathBytes) return {};
    std::error_code ec;
    const auto resolved = resolveProjectAssetPath(projectPath, storedPath);
    if (std::filesystem::is_regular_file(resolved, ec)) return resolved;
    const std::string fileName = fileNameOf(storedPath);
    if (fileName.empty() || fileName == "." || fileName == ".." || projectPath.empty()) return {};
    const auto collected = projectPath.parent_path() / kSamplesFolder / fileName;
    return std::filesystem::is_regular_file(collected, ec) ? collected.lexically_normal() : std::filesystem::path{};
}

/// Every place a project file names an audio file: its sources, and the sounds in Arsenal. @p visit answers with the
/// path to store there instead (the same one, to leave it), and is told whether it is a source.
template <typename Visit>
inline void forEachAudioPath(JSON& root, Visit&& visit) {
    const auto inList = [&visit](JSON& list, const char* key, bool source) {
        for (size_t i = 0; i < list.size(); ++i) {
            JSON& entry = list[i];
            if (!entry.isObject() || !entry.has(key) || !entry[key].isString() || entry[key].asString().empty()) continue;
            const std::string stored = entry[key].asString();
            const std::string now = visit(stored, source);
            if (now != stored) entry.set(key, JSON(now));
        }
    };
    if (root.has("sources") && root["sources"].isArray()) inList(root["sources"], "path", true);
    if (root.has("arsenal") && root["arsenal"].isObject() && root["arsenal"].has("units") && root["arsenal"]["units"].isArray())
        inList(root["arsenal"]["units"], "audioClipPath", false);
}

/// Point every audio path in a loaded project at the file it means, in full. Left as it is when the file is missing.
/// In full, because the song in memory can be saved somewhere else, where a relative path would mean another file.
inline void locateAssets(JSON& root, const std::filesystem::path& projectPath) {
    std::set<std::string> inUse; // the loader keeps one source per path, so two on one file must stay written differently
    forEachAudioPath(root, [&](const std::string& stored, bool source) {
        if (source) inUse.insert(stored);
        return stored;
    });
    forEachAudioPath(root, [&](const std::string& stored, bool source) {
        const auto found = locateAsset(projectPath, stored);
        // Already in full: left as written, also the second way of writing one file (sameFileOtherwise).
        const std::filesystem::path written(stored);
        if (found.empty() || (written.is_absolute() && found == written.lexically_normal())) return stored;
        std::error_code ec;
        std::string whole = std::filesystem::absolute(found, ec).lexically_normal().generic_string();
        if (ec || whole == stored) return stored;
        while (source && !inUse.insert(whole).second) whole = sameFileOtherwise(whole);
        return whole;
    });
}

/// The audio files a project's "sources" section points at that exist and can be decoded, resolved the way
/// the loader resolves them. Empty for a file that cannot be read or parsed: this only lets the opener start
/// decoding early, and the loader still validates the file and decodes anything not decoded here.
inline std::vector<std::string> listProjectAudioAssets(const std::string& projectPath, const std::string& assetBasePath) {
    std::vector<std::string> paths;
    std::error_code ec;
    const auto size = std::filesystem::file_size(projectPath, ec);
    if (ec || size > kMaxProjectFileBytes)
        return paths;
    std::ifstream in(projectPath, std::ios::binary);
    if (!in)
        return paths;
    const std::string contents((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    bool consumedAll = false;
    const JSON root = JSON::parseStrict(contents, consumedAll);
    if (!root.isObject() || !consumedAll || !root.has("sources") || !root["sources"].isArray())
        return paths;
    // A version the loader will refuse decodes nothing: the open would only throw the audio away.
    const JSON& version = root["version"];
    if (!version.isNumber() || !std::isfinite(version.asNumber()) ||
        version.asInt() < ProjectSerializer::PROJECT_VERSION_MIN_SUPPORTED ||
        version.asInt() > ProjectSerializer::PROJECT_VERSION_CURRENT)
        return paths;
    const JSON& sources = root["sources"];
    const std::filesystem::path assetRoot(assetBasePath);
    for (size_t i = 0; i < sources.size(); ++i) {
        const JSON& entry = sources[i];
        if (!entry.isObject() || !entry.has("path") || !entry["path"].isString())
            continue;
        const std::string& stored = entry["path"].asString();
        if (stored.empty() || stored.size() > kMaxStoredPathBytes)
            continue;
        const auto found = locateAsset(assetRoot, stored);
        std::error_code whole;
        const auto resolved = std::filesystem::absolute(found, whole).lexically_normal(); // as locateAssets gives the loader
        if (!found.empty() && !whole && isRegularDecodableAsset(resolved))
            paths.push_back(resolved.string());
    }
    return paths;
}

} // namespace ProjectAssets
} // namespace Aestra

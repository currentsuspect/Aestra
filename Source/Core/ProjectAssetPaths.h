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
#include <string>
#include <system_error>
#include <vector>

namespace Aestra {
namespace ProjectAssets {

inline constexpr uintmax_t kMaxProjectFileBytes = 256ull * 1024ull * 1024ull; // same cap the loader applies
inline constexpr size_t kMaxStoredPathBytes = 32768;
inline constexpr size_t kMaxStoredNameBytes = 4096;

/// A name as the project file can hold it. A save checks its own file with the loader's limits, so a longer name (a wall
/// of text pasted into a track) stopped the whole song from saving. It is cut instead, never inside a letter.
inline std::string storedName(const std::string& name) {
    if (name.size() <= kMaxStoredNameBytes) return name;
    size_t end = kMaxStoredNameBytes;
    while (end > 0 && (static_cast<unsigned char>(name[end]) & 0xC0) == 0x80) --end;
    return name.substr(0, end);
}

inline bool hasDecodableAudioExtension(const std::filesystem::path& path) {
    std::string ext = path.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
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
        const auto resolved = resolveProjectAssetPath(assetRoot, stored);
        if (isRegularDecodableAsset(resolved))
            paths.push_back(resolved.string());
    }
    return paths;
}

} // namespace ProjectAssets
} // namespace Aestra

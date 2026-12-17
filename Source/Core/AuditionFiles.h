// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "FilePicking.h"

namespace Aestra {

/**
 * @brief The files Audition lists (FD-26, V81-A): folders to move through and audio to listen to, and nothing else.
 * Plugins, projects, presets and the rest are not things you can listen to, so they are not here. Pure filesystem
 * reads, so it is tested against a temporary folder.
 */
namespace AuditionFiles {

// One rule set with Aestra's file picker (FilePicking.h): the same audio, the same order, the same places.
using Entry = FilePicking::Entry;
using Place = FilePicking::Place;

inline std::string lower(std::string s) { return FilePicking::lower(std::move(s)); }

inline bool isAudio(const std::filesystem::path& p) { return FilePicking::isAudio(p); }

/// Folders first, then audio files, each in name order (case-insensitive). Hidden entries and everything that is not
/// audio are left out; an unreadable folder lists as empty.
inline std::vector<Entry> list(const std::string& dir) { return FilePicking::list(dir, FilePicking::Kind::Audio); }

/// The folders worth jumping to, the ones that exist: the project's own, then the usual places for music.
inline std::vector<Place> places(const std::string& projectDir, const std::string& home) {
    return FilePicking::places(projectDir, home);
}

inline std::string sizeLabel(uint64_t bytes) {
    char buf[32];
    if (bytes >= 1024ull * 1024ull) std::snprintf(buf, sizeof buf, "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    else std::snprintf(buf, sizeof buf, "%llu KB", static_cast<unsigned long long>((bytes + 1023) / 1024));
    return buf;
}

} // namespace AuditionFiles
} // namespace Aestra

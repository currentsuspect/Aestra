// © 2027 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// Sounds that an older Aestra put inside its own program folder.
//
// Up to v0.9.0-beta.2, Windows had no folder for a song that was never saved (it read HOME, which Windows does not
// set), so its takes and bounces went to "Recordings" and "Renders" in the folder Aestra was started from: the program
// folder. On every system, the first export of such a song was offered that folder too. An in-app update moves the folder
// to "<folder>.old", which is deleted once the new version has run for a session. Songs name these files by their full
// path, so they are put back at exactly that path.
//
// Header-only and standard library only: the app and the updater both use it.

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace Aestra {
namespace ReplacedVersionAudio {

namespace fs = std::filesystem;

inline constexpr const char* kFolders[] = {"Recordings", "Renders"};

/// An exported song, by its ending. Aestra ships no sound beside its program.
inline bool isExport(const fs::path& file) {
    std::string end = file.extension().string();
    std::transform(end.begin(), end.end(), end.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return end == ".wav" || end == ".flac" || end == ".mp3";
}

inline bool sameBytes(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    const auto size = fs::file_size(a, ec);
    if (ec || fs::file_size(b, ec) != size || ec) return false;
    std::ifstream first(a, std::ios::binary), second(b, std::ios::binary);
    char one[65536], two[65536];
    for (uintmax_t left = size; left > 0;) {
        const auto part = static_cast<std::streamsize>(std::min<uintmax_t>(left, sizeof(one)));
        if (!first.read(one, part) || !second.read(two, part) || !std::equal(one, one + part, two)) return false;
        left -= static_cast<uintmax_t>(part);
    }
    return first.is_open() && second.is_open();
}

/// Whether @p kept holds the audio of @p original: the same file under a second name, or a copy of it.
inline bool isKept(const fs::path& original, const fs::path& kept) {
    std::error_code ec;
    if (!fs::is_regular_file(kept, ec)) return false;
    if (fs::equivalent(original, kept, ec) && !ec && !fs::is_symlink(kept, ec)) return true;
    return !fs::is_symlink(kept, ec) && sameBytes(original, kept);
}

/// Put @p original at @p kept too. A second name for the same file takes no space and no time, and leaves the original
/// where a rollback expects it. Where the disk can't do that, a copy, which gets its name only when it is whole.
inline bool keep(const fs::path& original, const fs::path& kept) {
    std::error_code ec;
    if (isKept(original, kept)) return true;
    if (fs::exists(kept, ec) || ec) return false; // another sound has this name now: both stay where they are
    fs::create_directories(kept.parent_path(), ec);
    std::error_code unlinked;
    if (!fs::is_symlink(original, unlinked)) { // a second name for a symlink would still point into the old folder
        fs::create_hard_link(original, kept, ec);
        if (!ec) return true;
    }
    fs::path unfinished = kept;
    unfinished += ".copying";
    ec.clear();
    if (!fs::copy_file(original, unfinished, fs::copy_options::overwrite_existing, ec) || ec) {
        std::error_code ignored;
        fs::remove(unfinished, ignored);
        return false;
    }
    fs::rename(unfinished, kept, ec);
    return !ec && isKept(original, kept);
}

/// keep(), but only at a place that outlives @p replacedDir: the app's Recordings may itself be a link into it.
inline bool keepOutside(const fs::path& replacedDir, const fs::path& original, const fs::path& kept) {
    std::error_code ec;
    fs::create_directories(kept.parent_path(), ec);
    const fs::path place = fs::canonical(kept.parent_path(), ec);
    if (ec) return false;
    const fs::path leaving = fs::canonical(replacedDir, ec);
    if (ec || std::mismatch(leaving.begin(), leaving.end(), place.begin(), place.end()).first == leaving.end()) return false;
    return keep(original, kept);
}

/// Bring the recordings, renders and exports in @p replacedDir back into @p appDir. True when every one of them is there
/// (also when there were none), which is when @p replacedDir may be deleted.
inline bool bringBack(const fs::path& appDir, const fs::path& replacedDir) {
    bool all = true;
    std::error_code listed;
    if (fs::is_directory(replacedDir, listed)) {
        fs::directory_iterator file(replacedDir, listed), last;
        for (; !listed && file != last; file.increment(listed)) {
            std::error_code entry;
            if (isExport(file->path()) && file->is_regular_file(entry) && !keepOutside(replacedDir, file->path(), appDir / file->path().filename()))
                all = false;
        }
        if (listed) all = false; // a folder that can't be read may hold anything
    }
    for (const char* folder : kFolders) {
        std::error_code ec;
        const fs::path from = replacedDir / folder;
        const auto type = fs::status(from, ec).type();
        if (type == fs::file_type::not_found) continue;
        if (type != fs::file_type::directory) { all = false; continue; }
        fs::recursive_directory_iterator it(from, ec), end;
        for (; !ec && it != end; it.increment(ec)) {
            std::error_code entry;
            if (it->is_directory(entry) && !it->is_symlink(entry)) continue; // a linked folder isn't walked, so it isn't kept
            if (!it->is_regular_file(entry) || !keepOutside(replacedDir, it->path(), appDir / folder / it->path().lexically_relative(from)))
                all = false;
        }
        if (ec) all = false;
    }
    return all;
}

} // namespace ReplacedVersionAudio
} // namespace Aestra

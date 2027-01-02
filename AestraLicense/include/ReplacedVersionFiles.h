// © 2027 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// What an update finds in the program folder that is not Aestra's.
//
// Up to v0.9.0-beta.2, Windows had no folder for a song that was never saved (it read HOME, which Windows does not
// set), so its takes and bounces went to "Recordings" and "Renders" in the folder Aestra was started from: the program
// folder. On every system, the first export of such a song was offered that folder too. And someone may have put songs or
// samples there, or unzipped Aestra into a folder they already used. An in-app update moves the whole folder to
// "<folder>.old", which is deleted once the new version has run for a session. Songs name their files by full path, so
// everything Aestra did not ship is put back at exactly that path.
//
// Header-only and standard library only: the app and the updater both use it.

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>

namespace Aestra {
namespace ReplacedVersionFiles {

namespace fs = std::filesystem;

/// Everything a release has beside its program, in any version so far. beta-installer.yml compares each package with
/// these lists (tools/updater/shipped_names_check.py), so a new name can't be forgotten here.
#ifdef _WIN32
inline constexpr const char* kShippedFiles[] = {"Aestra.exe", "AestraPluginHost.exe", "AestraUpdater.exe", "AestraCrashHelper.exe",
                                                "LICENSE", "READ ME FIRST.txt"};
inline constexpr const char* kShippedFolders[] = {"AestraAssets"};
#else
inline constexpr const char* kShippedFiles[] = {"Aestra", "AestraPluginHost", "AestraUpdater", "install.sh",
                                                "aestra-256.png", "aestra-project.xml", "LICENSE", "READ ME FIRST.txt"};
inline constexpr const char* kShippedFolders[] = {"AestraAssets", "lib"};
#endif

/// Written in the new version's folder once everything is back. From then on the files there are the ones in use: a song
/// saved since differs from the old copy, and one deleted since must stay deleted. A rollback or the next update removes
/// it together with that folder.
inline constexpr const char* kDone = ".aestra-files-kept";

/// Whether @p entry, straight inside the program folder, came with Aestra. A Windows library did when the version in
/// @p appDir has one by that name too; any other library is treated as someone's own.
inline bool isShipped(const fs::directory_entry& entry, const fs::path& appDir) {
    const fs::path name = entry.path().filename();
    const auto isName = [&name](const char* shipped) { return name == fs::path(shipped); };
    std::error_code ec;
    if (entry.is_directory(ec)) return std::any_of(std::begin(kShippedFolders), std::end(kShippedFolders), isName);
    if (std::any_of(std::begin(kShippedFiles), std::end(kShippedFiles), isName) || isName(kDone)) return true;
    return name.extension() == ".dll" && fs::is_regular_file(appDir / name, ec);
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

/// Whether @p kept holds what @p original does: the same file under a second name, or a copy of it.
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
    if (fs::exists(kept, ec) || ec) return false; // another file has this name now: both stay where they are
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

/// Bring what is not Aestra's in @p replacedDir back into @p appDir. True when all of it is there (also when there was
/// none), which is when @p replacedDir may be deleted.
inline bool bringBack(const fs::path& appDir, const fs::path& replacedDir) {
    bool all = true;
    std::error_code listed;
    if (fs::status(replacedDir, listed).type() == fs::file_type::not_found || fs::exists(appDir / kDone, listed)) return true;
    listed.clear();
    fs::directory_iterator entry(replacedDir, listed), last; // fails on anything but a folder that can be read
    for (; !listed && entry != last; entry.increment(listed)) {
        const fs::path from = entry->path(), to = appDir / from.filename();
        if (isShipped(*entry, appDir)) continue;
        std::error_code ec;
        if (!entry->is_directory(ec) || entry->is_symlink(ec)) { // a linked folder isn't walked, so it isn't kept
            if (!entry->is_regular_file(ec) || !keepOutside(replacedDir, from, to)) all = false;
            continue;
        }
        fs::recursive_directory_iterator it(from, ec), end;
        for (; !ec && it != end; it.increment(ec)) {
            std::error_code inner;
            if (it->is_directory(inner) && !it->is_symlink(inner)) continue;
            if (!it->is_regular_file(inner) || !keepOutside(replacedDir, it->path(), to / it->path().lexically_relative(from)))
                all = false;
        }
        if (ec) all = false;
    }
    if (!all || listed) return false; // a folder that can't be read may hold anything
    std::ofstream(appDir / kDone) << "Aestra put your files back here after an update.\n";
    return true;
}

} // namespace ReplacedVersionFiles
} // namespace Aestra

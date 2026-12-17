// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "AestraJSON.h"
#include "ProjectVersion.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>

namespace Aestra {
namespace ProjectIdentity {

/**
 * @brief A project's lasting id: who a project is, wherever its file lives and whatever happens to its Versions.
 *
 * The id is kept in the project file itself, as the top-level "projectId" (32 lower-case hex characters). It is
 * given on a project's first save and kept by every later save to the same file, so a project that is moved,
 * renamed or loses its .takes folder is still recognised (an album's link finds it by this id). Saving as a new
 * project (Save As) or saving a copy (Save a Copy) gives the new file an id of its own, so two files that Aestra
 * made are never the same project. A copy made outside Aestra (in the Finder or Explorer) keeps the id; whoever
 * matches by id must ask when two files share one.
 *
 * Older files have no id, and older builds drop it when they save, so a project without one is normal: it gets
 * one on its next save in this build. Everything here is header-only and pure, apart from read().
 */

/// The key in the project file.
constexpr const char* kKey = "projectId";
/// Project files bigger than this are not read for their id.
constexpr uintmax_t kMaxReadBytes = 256ull * 1024 * 1024;

/// True when @p root has the shape the project loader accepts: its sections and fields of the right kinds, and within
/// the loader's bounds. Defined beside the loader's own check, in ProjectSerializer.cpp, so the two cannot disagree.
bool hasProjectStructure(const JSON& root);

/// True for an id in the form generate() makes: 32 lower-case hex characters, not all zero.
inline bool isValid(const std::string& id) {
    if (id.size() != 32)
        return false;
    bool nonZero = false;
    for (char c : id) {
        const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        if (!hex)
            return false;
        nonZero = nonZero || c != '0';
    }
    return nonZero;
}

/// A new random id.
inline std::string generate() {
    static thread_local std::mt19937_64 rng = [] {
        std::random_device rd;
        std::seed_seq seq{rd(), rd(), rd(), rd(), rd(), rd(), rd(), rd()};
        return std::mt19937_64(seq);
    }();
    static const char* const kHex = "0123456789abcdef";
    std::string id;
    do {
        id.clear();
        for (int part = 0; part < 2; ++part) {
            uint64_t v = rng();
            for (int i = 0; i < 16; ++i) {
                id += kHex[v & 0xF];
                v >>= 4;
            }
        }
    } while (!isValid(id));
    return id;
}

/// The id kept in @p root (a parsed project file), or "" if it has none or it is not a valid id.
inline std::string fromJson(const JSON& root) {
    if (!root.isObject() || !root.has(kKey))
        return {};
    const JSON& v = root[kKey];
    if (!v.isString())
        return {};
    const std::string id = v.asString();
    return isValid(id) ? id : std::string();
}

/// What reading a project file's id found.
enum class ReadResult {
    Whole,      ///< The whole file was read and is a whole project the loader opens: the id it gave (possibly "") is
                ///< its own.
    NotWhole,   ///< Read, but not a whole project the loader opens (cut off mid-write, more after the project, a
                ///< version this Aestra does not open, a shape the loader refuses, too large, not a file): it gives
                ///< no id, as the loader would refuse it.
    Unreadable, ///< It could not be looked at or read (no permission, a read error), or it changed since it was
                ///< measured (grew past the size counted, or changed while it was read): it may hold any id.
};

/// Reads the id of the project file at @p aesPathUtf8 (UTF-8, any platform) into @p id ("" if it has none). Only a
/// whole project the loader opens counts: a file cut off mid-write, of a version this Aestra does not open, or of a
/// shape the loader refuses, gives no id even when its id is still there, because the loader would refuse that file. At
/// most @p maxBytes (never more than kMaxReadBytes) are read: a caller that has counted a file's size against a budget
/// passes that size, so a file that grew since is not read past what was counted. It, and a file that changes while it
/// is read (a save replacing it, say), is Unreadable: not the file measured, and it may still be this project.
inline ReadResult readId(const std::string& aesPathUtf8, std::string& id, uintmax_t maxBytes = kMaxReadBytes) {
    namespace fs = std::filesystem;
    id.clear();
    const fs::path p = fs::u8path(aesPathUtf8);
    std::error_code ec;
    const fs::file_status status = fs::status(p, ec);
    if (status.type() == fs::file_type::not_found)
        return ReadResult::NotWhole; // nothing there (any more): no project, so no id
    if (ec)
        return ReadResult::Unreadable;
    if (!fs::is_regular_file(status))
        return ReadResult::NotWhole;
    const uintmax_t size = fs::file_size(p, ec);
    if (ec)
        return ReadResult::Unreadable;
    if (size > kMaxReadBytes)
        return ReadResult::NotWhole; // too large for the loader
    if (size > maxBytes)
        return ReadResult::Unreadable; // grown since it was counted: not looked at
    std::ifstream in(p, std::ios::binary);
    if (!in)
        return ReadResult::Unreadable;
    // Read exactly the size seen above and nothing past it, so a caller that counted that size is never read past.
    // A file that shrank since comes up short; one that grew is told by its size afterwards. Either way it is not
    // the file that was measured, so what it holds now was not looked at.
    std::string text(static_cast<size_t>(size), '\0');
    if (size > 0)
        in.read(&text[0], static_cast<std::streamsize>(text.size()));
    if (in.bad())
        return ReadResult::Unreadable;
    if (static_cast<uintmax_t>(in.gcount()) != size)
        return ReadResult::Unreadable;
    const uintmax_t sizeAfter = fs::file_size(p, ec);
    if (ec) // gone since: nothing there any more, so no id
        return ec == std::errc::no_such_file_or_directory ? ReadResult::NotWhole : ReadResult::Unreadable;
    if (sizeAfter != size)
        return ReadResult::Unreadable;
    bool consumedAllInput = false;
    const JSON root = JSON::parseStrict(text, consumedAllInput);
    if (!consumedAllInput || !ProjectVersion::isSupported(ProjectVersion::of(root)) || !hasProjectStructure(root))
        return ReadResult::NotWhole;
    id = fromJson(root);
    return ReadResult::Whole;
}

/// The id of the project file at @p aesPathUtf8, or "" if it has none, is not a whole project or cannot be read.
inline std::string read(const std::string& aesPathUtf8) {
    std::string id;
    return readId(aesPathUtf8, id) == ReadResult::Whole ? id : std::string();
}

/// True when a save to either UTF-8 path replaces the same file: the same folder, however each is spelled (`.`/`..`,
/// links to the folder), and the same name in it (or the same file under a name that differs only in case, where the
/// disk ignores case). A save writes a new file and renames it over the name it was given, so a link or a second hard
/// link to the file is another place: saving there leaves the file itself as it was. A target that does not exist
/// yet is compared by its folder and name.
inline bool samePlace(const std::string& aUtf8, const std::string& bUtf8) {
    namespace fs = std::filesystem;
    if (aUtf8 == bUtf8)
        return true;
    if (aUtf8.empty() || bUtf8.empty())
        return false;
    const fs::path a = fs::u8path(aUtf8), b = fs::u8path(bUtf8);
    const fs::path nameA = a.filename(), nameB = b.filename();
    if (nameA.empty() || nameB.empty() || nameA == "." || nameA == ".." || nameB == "." || nameB == "..")
        return false;
    const fs::path dirA = a.has_parent_path() ? a.parent_path() : fs::path("."),
                   dirB = b.has_parent_path() ? b.parent_path() : fs::path(".");
    std::error_code ec;
    bool sameDir = fs::equivalent(dirA, dirB, ec) && !ec;
    if (!sameDir) {
        ec.clear();
        const fs::path ca = fs::weakly_canonical(dirA, ec);
        if (ec)
            return false;
        const fs::path cb = fs::weakly_canonical(dirB, ec);
        sameDir = !ec && ca == cb;
    }
    if (!sameDir)
        return false;
    if (nameA == nameB)
        return true;
    // A name that differs only in case is the same entry only where the disk ignores case: then both spellings open
    // the one file, neither is a link, and the folder holds only one of them.
    const std::string sa = nameA.u8string(), sb = nameB.u8string();
    if (sa.size() != sb.size())
        return false;
    for (size_t i = 0; i < sa.size(); ++i) {
        const auto lower = [](char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; };
        if (lower(sa[i]) != lower(sb[i]))
            return false;
    }
    ec.clear();
    if (!fs::equivalent(a, b, ec) || ec)
        return false;
    const bool linkA = fs::is_symlink(fs::symlink_status(a, ec));
    if (ec)
        return false;
    const bool linkB = fs::is_symlink(fs::symlink_status(b, ec));
    if (ec || linkA || linkB)
        return false;
    // Two hard links to one file can also open it, on a disk that keeps case: there the folder lists both spellings
    // as entries of their own, and a save replaces only the one it names. Where case is ignored, only one is listed.
    bool listsA = false, listsB = false;
    for (fs::directory_iterator it(dirA, ec), end; !ec && it != end; it.increment(ec)) {
        const fs::path name = it->path().filename();
        listsA = listsA || name == nameA;
        listsB = listsB || name == nameB;
    }
    return !ec && !(listsA && listsB);
}

/// What a save writes, and what the open document is afterwards.
struct SavePlan {
    std::string write; ///< The id the saved file gets.
    std::string after; ///< The open document's id once the save has succeeded (on failure it keeps its old one).
};

/**
 * @brief The id rules for a save of the open document.
 * @param current The open document's id ("" before its first save, or for an older file).
 * @param target Where this save writes.
 * @param canonical Where the open document lives ("" before its first save).
 * @param establishCanonical True when the target becomes the open document (Save As, a first save).
 *
 *   - Save to the document's own file (see samePlace): keep its id, giving it one if it has none.
 *   - Save As, or a first save, to another file: a new project, so a new id, and the document takes it.
 *   - Save a Copy to another file: the copy gets a new id; the document keeps its own.
 */
inline SavePlan planSave(const std::string& current, const std::string& target, const std::string& canonical,
                         bool establishCanonical) {
    SavePlan plan;
    if (samePlace(target, canonical)) { // the document's own file, however the path is spelled
        plan.write = isValid(current) ? current : generate();
        plan.after = plan.write;
    } else if (establishCanonical) {
        plan.write = generate();
        plan.after = plan.write;
    } else {
        plan.write = generate();
        plan.after = current;
    }
    return plan;
}

/// Where a load came from.
enum class LoadKind {
    Open,     ///< The project file itself, opened.
    Version,  ///< One of the open project's versions (a snapshot in its .takes folder).
    Recovery, ///< An autosave or recovery copy of the project at the canonical path.
};

/**
 * @brief The open document's id after a load.
 * @param loaded The id the loaded file carried ("" if none).
 * @param before The open document's id before the load.
 *
 * A version is the same project, so the document keeps its id even when the snapshot predates ids. A recovery
 * copy keeps the id it carries. One that predates ids gets none, and so a new one when it is saved: the file at its
 * old place may since have become another project, and taking that file's id could make two projects one.
 */
inline std::string afterLoad(LoadKind kind, const std::string& loaded, const std::string& before) {
    switch (kind) {
    case LoadKind::Version:
        return isValid(before) ? before : (isValid(loaded) ? loaded : std::string());
    case LoadKind::Recovery:
    case LoadKind::Open:
    default:
        return isValid(loaded) ? loaded : std::string();
    }
}

} // namespace ProjectIdentity
} // namespace Aestra

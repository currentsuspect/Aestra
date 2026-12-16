// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "AestraJSON.h"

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

/// The id of the project file at @p aesPathUtf8 (UTF-8, any platform), or "" if it has none or cannot be read.
inline std::string read(const std::string& aesPathUtf8) {
    namespace fs = std::filesystem;
    const fs::path p = fs::u8path(aesPathUtf8);
    std::error_code ec;
    if (!fs::is_regular_file(p, ec) || ec)
        return {};
    const uintmax_t size = fs::file_size(p, ec);
    if (ec || size > kMaxReadBytes)
        return {};
    std::ifstream in(p, std::ios::binary);
    if (!in)
        return {};
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return fromJson(JSON::parse(text));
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
 *   - Save to the document's own file: keep its id, giving it one if it has none.
 *   - Save As, or a first save, to another file: a new project, so a new id, and the document takes it.
 *   - Save a Copy to another file: the copy gets a new id; the document keeps its own.
 */
inline SavePlan planSave(const std::string& current, const std::string& target, const std::string& canonical,
                         bool establishCanonical) {
    SavePlan plan;
    if (!canonical.empty() && target == canonical) {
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
 * @param canonicalPathUtf8 The project the loaded file belongs to (Version and Recovery).
 *
 * A version is the same project, so the document keeps its id even when the snapshot predates ids. A recovery
 * copy that predates ids takes the id of the project file it recovers, if that file has one.
 */
inline std::string afterLoad(LoadKind kind, const std::string& loaded, const std::string& before,
                             const std::string& canonicalPathUtf8) {
    switch (kind) {
    case LoadKind::Version:
        return isValid(before) ? before : (isValid(loaded) ? loaded : std::string());
    case LoadKind::Recovery:
        if (isValid(loaded))
            return loaded;
        return canonicalPathUtf8.empty() ? std::string() : read(canonicalPathUtf8);
    case LoadKind::Open:
    default:
        return isValid(loaded) ? loaded : std::string();
    }
}

} // namespace ProjectIdentity
} // namespace Aestra

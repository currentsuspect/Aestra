// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AlbumLinks.h"

#include "AestraJSON.h"
#include "ProjectIdentity.h"
#include "Sha256.h"
#include "TakeManager.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <set>

namespace Aestra {
namespace Albums {

namespace fs = std::filesystem;

namespace {

fs::path pathOf(const std::string& utf8) {
    return fs::u8path(utf8);
}

/// A project's Versions folder: "<folder>/<stem>.takes", the rule TakeManager::getTakesDirectory follows. Built from
/// the path itself, never through a narrow string, which Windows reads in the ANSI code page and so mangles a name
/// it cannot spell there ("夜の歌.aes" on an English system).
fs::path takesDirOf(const fs::path& aes) {
    return aes.parent_path() / fs::u8path(aes.stem().u8string() + ".takes");
}

/// The largest manifest TakeManager reads. A manifest it refuses gives no version ids here either, so a link never
/// keeps ids that Versions cannot open.
constexpr uintmax_t kManifestBytes = TakeManager::kMaxManifestBytes;

/// Reads exactly @p size bytes of @p p, the size measured before. False if it comes up short, or the file's size is
/// not the same afterwards: it changed while it was read, so what was read is not the file that was measured.
bool readExactly(const fs::path& p, uintmax_t size, std::string& text) {
    std::ifstream in(p, std::ios::binary);
    if (!in)
        return false;
    text.assign(static_cast<size_t>(size), '\0');
    if (size > 0)
        in.read(&text[0], static_cast<std::streamsize>(size));
    if (static_cast<uintmax_t>(in.gcount()) != size)
        return false;
    std::error_code ec;
    const uintmax_t after = fs::file_size(p, ec);
    return !ec && after == size;
}

/// The Versions manifest's take ids, read as TakeManager writes them ({"version": n, "takes": [{"id": ...}]}). At most
/// @p counted bytes are read (a search passes the size it counted, or nothing when there was no manifest it would
/// read); a manifest that grew past that, or changed while it was read, gives no ids and sets @p changed, so the search
/// knows it did not look at it.
std::vector<std::string> manifestTakeIds(const fs::path& aes, std::optional<uintmax_t> counted = kManifestBytes,
                                         bool* changed = nullptr) {
    std::vector<std::string> ids;
    const fs::path manifest = takesDirOf(aes) / "manifest.json";
    std::error_code ec;
    if (!fs::is_regular_file(manifest, ec) || ec)
        return ids;
    const uintmax_t size = fs::file_size(manifest, ec);
    if (ec)
        return ids;
    // A manifest Versions refuses gives no ids. One that was counted, even empty, and has since grown past that limit
    // was not looked at, so the search is told, as for any other growth; one already refused when counted is not news.
    if (size > kManifestBytes) {
        if (changed && counted)
            *changed = true;
        return ids;
    }
    std::string text;
    if (!counted || size > *counted || !readExactly(manifest, size, text)) {
        if (changed)
            *changed = true;
        return ids;
    }
    // TakeManager's own rules (version, number of versions, how an id is spelled), so the ids are exactly the ones
    // the Versions screen shows. The file is opened here, by its UTF-8 path, not through TakeManager's narrow one.
    const TakeManager::Manifest read = TakeManager::parseManifest(aes.u8string(), text);
    if (!read.ok)
        return ids;
    for (const auto& take : read.takes)
        ids.push_back(take.id); // every id the Versions screen shows, however long
    return ids;
}

/// What manifestTakeIds reads for @p aes: the manifest's size (0 for an empty one), or nothing when there is no
/// manifest it would read.
std::optional<uintmax_t> manifestBytes(const fs::path& aes) {
    const fs::path manifest = takesDirOf(aes) / "manifest.json";
    std::error_code ec;
    if (!fs::is_regular_file(manifest, ec) || ec)
        return std::nullopt;
    const uintmax_t size = fs::file_size(manifest, ec);
    if (ec || size > kManifestBytes)
        return std::nullopt;
    return size;
}

fs::path absoluteOf(const fs::path& p) {
    std::error_code ec;
    fs::path a = fs::absolute(p, ec);
    return (ec ? p : a).lexically_normal();
}

/// The folder @p dir as the system reaches it, every folder link and `..` resolved, or empty if it cannot be reached
/// as a folder (gone, a file now, no permission to pass).
fs::path reachedDir(const fs::path& dir) {
    std::error_code ec;
    if (!fs::is_directory(dir, ec) || ec)
        return {};
    fs::path real = fs::canonical(dir, ec);
    return ec ? fs::path() : real;
}

/// @p p made absolute, with `.` and `..` resolved as the system resolves them. After a folder link, `..` leads out of
/// the folder the link points at on a POSIX disk, not back out of the link, so a path with `..` is resolved on the
/// disk. Only its folder is resolved: the entry it names is kept, so a link to a file, or one of several hard links
/// to it, stays the entry named and a re-export over that entry is followed. A `..` path whose folder cannot be
/// reached names nothing now: it is kept as it was spelled, so it is looked for and not found, rather than read as
/// the file its spelling alone would lead to.
fs::path physicalOf(const fs::path& p) {
    std::error_code ec;
    fs::path a = fs::absolute(p, ec);
    if (ec)
        a = p;
    const fs::path lexical = a.lexically_normal();
    bool climbs = false;
    for (const auto& part : a)
        climbs = climbs || part == "..";
    if (!climbs)
        return lexical; // `.` and doubled separators mean the same everywhere
    const fs::path name = lexical.filename();
    const bool entry = !name.empty() && name != "." && name != ".." && a.filename() == name;
    const fs::path dir = reachedDir(entry ? a.parent_path() : a);
    if (dir.empty())
        return a;
    return entry ? dir / name : dir;
}

bool isFile(const fs::path& p) {
    std::error_code ec;
    return fs::is_regular_file(p, ec) && !ec;
}

bool isDir(const fs::path& p) {
    std::error_code ec;
    return fs::is_directory(p, ec) && !ec;
}

/// A key that names one folder or file however it was spelled, for de-duplication.
std::string keyOf(const fs::path& p) {
    std::error_code ec;
    fs::path c = fs::weakly_canonical(p, ec);
    return (ec ? absoluteOf(p) : c).generic_u8string();
}

void fillPathLink(const std::string& albumFolder, const fs::path& target, PathLink& link) {
    // The place stored is the file the link was made from, as the disk found it: the same file its fingerprint and
    // hash were read from.
    const fs::path abs = physicalOf(target);
    const fs::path album = physicalOf(pathOf(albumFolder));
    link.abs = abs.generic_u8string();
    link.name = abs.filename().u8string();
    fs::path rel = abs.lexically_relative(album); // empty across drives: then only abs is kept
    // Spelled another way than the album (the album opened through a folder link, the file through the folder it
    // points at), a file inside the album still climbs out of it by its spelling. Compared as the system reaches both
    // folders, it is inside, and is kept relative so it moves with the album. A folder link inside the album keeps
    // its own spelling, so a file reached through it still moves with the album too.
    // A file outside it, beside the album, has the same trouble: the way there climbs to the top of the disk and down
    // again, which leads nowhere from where the album really is. Then the way between the two real folders is kept.
    if (rel.empty() || *rel.begin() == "..") {
        const fs::path albumDir = reachedDir(album), fileDir = reachedDir(abs.parent_path());
        if (!albumDir.empty() && !fileDir.empty()) {
            const fs::path real = (fileDir / abs.filename()).lexically_relative(albumDir);
            const auto steps = [](const fs::path& way) { return std::distance(way.begin(), way.end()); };
            const bool leads = !rel.empty() && reachedDir((albumDir / rel).parent_path()) == fileDir;
            if (!real.empty() && (*real.begin() != ".." || !leads || steps(real) < steps(rel)))
                rel = real;
        }
    }
    link.rel = rel.empty() ? std::string() : rel.generic_u8string();
}

/// The stored places of a link, in the order they are tried.
std::vector<fs::path> storedPlaces(const std::string& albumFolder, const PathLink& link) {
    std::vector<fs::path> places;
    if (!link.rel.empty())
        places.push_back(physicalOf(pathOf(albumFolder) / pathOf(link.rel)));
    if (!link.abs.empty())
        places.push_back(physicalOf(pathOf(link.abs)));
    return places;
}

bool hasAesExtension(const fs::path& p) {
    std::string ext = p.extension().u8string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return std::tolower(c); });
    return ext == ".aes";
}

/// Versions and history folders hold snapshots of a project, not projects.
/// Matched without regard to case: on a disk that ignores case (Windows, macOS by default) "Song.TAKES" is the Versions
/// folder of "Song.aes". A folder named only ".history" (where Aestra keeps an untitled document's history) is one too.
bool isProjectSidecar(const fs::path& dir) {
    auto lower = [](std::string text) {
        std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return std::tolower(c); });
        return text;
    };
    const std::string ext = lower(dir.extension().u8string());
    const std::string name = lower(dir.filename().u8string());
    return ext == ".takes" || ext == ".history" || name == ".takes" || name == ".history";
}

/// True if @p file lies inside a Versions or history folder, by its own path or the one its folder links lead to:
/// a search root, or a folder link, can lead straight into one, past the walk's check of each folder it enters.
bool inProjectSidecar(const fs::path& file) {
    auto under = [](const fs::path& p) {
        for (fs::path dir = p.parent_path(); !dir.empty() && dir != dir.parent_path(); dir = dir.parent_path())
            if (isProjectSidecar(dir))
                return true;
        return false;
    };
    // Its folders as the system reaches them: "Foo.takes/../Song.aes" is Song.aes, beside Foo.takes, not in it.
    if (under(physicalOf(file)))
        return true;
    std::error_code ec;
    const fs::path real = fs::weakly_canonical(file, ec);
    return !ec && under(real);
}

/// What a search may still read to prove its matches. Once spent, the search stops and says it did not finish.
struct ProofBudget {
    uint64_t left;
    bool spent = false;
    bool take(uintmax_t bytes) {
        if (spent || bytes > left) {
            spent = true;
            return false;
        }
        left -= bytes;
        return true;
    }
};

/// What a search walked: the files, and what it could not look at.
struct Walk {
    std::vector<fs::path> files;         ///< Every regular file, each once, in a stable order.
    std::vector<std::string> unreadable; ///< Folders it could not open or stopped reading partway, and entries it
                                         ///< could not tell the kind of.
    bool truncated = false;              ///< It hit kSearchEntries, and stopped.
    bool tooDeep = false;                ///< It left a folder unread below kSearchDepth, and went on with the rest.
};

/**
 * @brief Every regular file under the roots, bounded by depth and count.
 *
 * Each folder is opened on its own, so one that cannot be read (no permission, a disconnected drive, a folder that
 * vanished mid-search) is noted and skipped and the search goes on with the rest. Folder links are not followed, so
 * a link loop cannot trap it. With @p skipProjectSidecars (a project search) it lists only project files outside
 * Versions and history folders.
 */
Walk walkFiles(const std::vector<std::string>& roots, bool skipProjectSidecars) {
    Walk walk;
    std::set<std::string> unreadable;
    // Each file's key, with where it is in walk.files and whether it was listed through a file link.
    std::map<std::string, std::pair<size_t, bool>> seenFiles;
    size_t visited = 0;
    for (const auto& root : roots) {
        // Folders still to read, with the depth of their entries (a root's own entries are at depth 0).
        std::vector<std::pair<fs::path, int>> pending{{pathOf(root), 0}};
        while (!pending.empty() && !walk.truncated) {
            const auto [folder, depth] = pending.back();
            pending.pop_back();
            std::error_code ec;
            fs::directory_iterator it(folder, ec);
            const fs::directory_iterator end;
            std::vector<fs::path> subfolders;
            for (; !ec && it != end; it.increment(ec)) {
                if (++visited > kSearchEntries) {
                    walk.truncated = true;
                    break;
                }
                const fs::directory_entry& entry = *it;
                // An entry whose kind cannot be told may be a match, so the search says it could not read it. A link
                // to nothing (a deleted file) is not one.
                std::error_code typeEc;
                const fs::file_status own = entry.symlink_status(typeEc);
                if (typeEc) {
                    unreadable.insert(entry.path().u8string());
                    continue;
                }
                fs::file_status status = own;
                if (fs::is_symlink(own)) {
                    status = entry.status(typeEc);
                    if (status.type() == fs::file_type::not_found)
                        continue;
                    if (typeEc) {
                        unreadable.insert(entry.path().u8string());
                        continue;
                    }
                    if (fs::is_directory(status))
                        continue; // never follow a folder link
                }
                if (fs::is_directory(status)) {
                    if (skipProjectSidecars && isProjectSidecar(entry.path()))
                        continue;
                    if (depth + 1 < kSearchDepth)
                        subfolders.push_back(entry.path());
                    else
                        walk.tooDeep = true; // a match may be in there, so the search did not look everywhere
                } else if (fs::is_regular_file(status)) {
                    // In a project search only a project may claim a file's key: a link by another name to the
                    // project ("alias.bin") would otherwise hide the project itself when the walk reaches it.
                    if (skipProjectSidecars && (!hasAesExtension(entry.path()) || inProjectSidecar(entry.path())))
                        continue;
                    // The file itself wins over a link to it, whichever the walk reaches first: a project is then
                    // found where its Versions folder is, not beside a link that has none.
                    const bool viaLink = fs::is_symlink(own);
                    const auto seen =
                        seenFiles.emplace(keyOf(entry.path()), std::make_pair(walk.files.size(), viaLink));
                    if (seen.second) {
                        walk.files.push_back(entry.path());
                    } else if (seen.first->second.second && !viaLink) {
                        walk.files[seen.first->second.first] = entry.path();
                        seen.first->second.second = false;
                    }
                }
            }
            if (ec)
                unreadable.insert(folder.u8string());
            // Reverse so the folders come off the stack in the order they were listed.
            for (auto sub = subfolders.rbegin(); sub != subfolders.rend(); ++sub)
                pending.emplace_back(*sub, depth + 1);
        }
        if (walk.truncated)
            break;
    }
    std::sort(walk.files.begin(), walk.files.end());
    walk.unreadable.assign(unreadable.begin(), unreadable.end());
    return walk;
}

/// Adds what the walk could not read to what @p r already could not (a stored place, say). Paths are only appended
/// here, so a search that meets many unreadable files does no more than a linear amount of work for them; the list is
/// sorted and made unique once, by sortUnreadable, before the resolution is returned.
void noteUnreadable(Resolution& r, const std::vector<std::string>& more) {
    r.unreadable.insert(r.unreadable.end(), more.begin(), more.end());
}

/// Each unreadable path once, sorted, as Resolution promises.
Resolution sortUnreadable(Resolution r) {
    std::sort(r.unreadable.begin(), r.unreadable.end());
    r.unreadable.erase(std::unique(r.unreadable.begin(), r.unreadable.end()), r.unreadable.end());
    return r;
}

void noteWalk(const Walk& walk, Resolution& r) {
    noteUnreadable(r, walk.unreadable);
    r.truncated = r.truncated || walk.truncated || walk.tooDeep;
}

std::vector<std::string> utf8(const std::vector<fs::path>& paths) {
    std::vector<std::string> out;
    for (const auto& p : paths)
        out.push_back(p.u8string());
    return out;
}

} // namespace

bool fingerprint(const std::string& path, uint64_t& size, std::string& print, uintmax_t maxBytes) {
    const fs::path p = pathOf(path);
    std::error_code ec;
    if (!isFile(p))
        return false;
    const uintmax_t total = fs::file_size(p, ec);
    if (ec || total > maxBytes)
        return false;
    std::ifstream in(p, std::ios::binary);
    if (!in)
        return false;

    // FNV-1a over the first and last 64 KB and the size: cheap on a long WAV, and enough to tell a moved bounce
    // from another bounce of the same song.
    uint64_t hash = 1469598103934665603ull;
    auto mix = [&hash](unsigned char byte) {
        hash ^= byte;
        hash *= 1099511628211ull;
    };
    std::vector<char> buffer(static_cast<size_t>(kPrintBytes));
    auto readSpan = [&](uintmax_t offset, uintmax_t length) -> bool {
        in.clear();
        in.seekg(static_cast<std::streamoff>(offset));
        in.read(buffer.data(), static_cast<std::streamsize>(length));
        if (static_cast<uintmax_t>(in.gcount()) != length)
            return false;
        for (uintmax_t i = 0; i < length; ++i)
            mix(static_cast<unsigned char>(buffer[static_cast<size_t>(i)]));
        return true;
    };
    const uintmax_t head = std::min<uintmax_t>(total, kPrintBytes);
    if (!readSpan(0, head))
        return false;
    if (total > kPrintBytes && !readSpan(total - kPrintBytes, kPrintBytes))
        return false;
    for (int i = 0; i < 8; ++i)
        mix(static_cast<unsigned char>((total >> (8 * i)) & 0xFF));
    // A file that changed size while it was read: its two ends may belong to different versions of it.
    const uintmax_t after = fs::file_size(p, ec);
    if (ec || after != total)
        return false;

    static const char* const kHex = "0123456789abcdef";
    std::string out(16, '0');
    uint64_t v = hash;
    for (int i = 15; i >= 0; --i) {
        out[static_cast<size_t>(i)] = kHex[v & 0xF];
        v >>= 4;
    }
    size = static_cast<uint64_t>(total);
    print = out;
    return true;
}

namespace {

/// Sets @p link's id and version ids from the project at @p aes: the one identity rule for linking and relinking.
void takeIdentity(const fs::path& aes, const ProjectLink& previous, ProjectLink& link) {
    link.projectId = ProjectIdentity::read(aes.u8string());
    link.versions = projectVersionIds(aes.u8string());
    // Proven to be the same project, but its Versions folder did not come with it: its version ids are still its own.
    // A Versions folder that is there and holds only the main version is taken as it is.
    if (link.versions.empty() && !isDir(takesDirOf(aes)) && ProjectIdentity::isValid(link.projectId) &&
        link.projectId == previous.projectId)
        link.versions = previous.versions;
}

/// Whether the project at @p aes has one of the versions @p wanted, reading its manifest only as far as
/// @p maxBytes. A manifest that grew past that, or changed while it was read, sets @p changed.
bool sharesVersion(const std::set<std::string>& wanted, const fs::path& aes, std::optional<uintmax_t> counted,
                   bool& changed) {
    if (wanted.empty())
        return false;
    for (const auto& id : manifestTakeIds(aes, counted, &changed))
        if (id != "main" && wanted.count(id) > 0)
            return true;
    return false;
}

} // namespace

std::string sha256Hex(const std::string& bytes) {
    Sha256 sha;
    sha.update(reinterpret_cast<const unsigned char*>(bytes.data()), bytes.size());
    return sha.hex();
}

bool fileHash(const std::string& path, std::string& hash, uintmax_t maxBytes) {
    const fs::path p = pathOf(path);
    if (!isFile(p))
        return false;
    std::error_code ec;
    const uintmax_t total = fs::file_size(p, ec);
    if (ec || total > maxBytes)
        return false; // larger than was counted: not read past what the caller allowed
    std::ifstream in(p, std::ios::binary);
    if (!in)
        return false;
    Sha256 sha;
    std::vector<char> buffer(1 << 20);
    uintmax_t left = total;
    while (left > 0) {
        const uintmax_t want = std::min<uintmax_t>(left, buffer.size());
        in.read(buffer.data(), static_cast<std::streamsize>(want));
        const std::streamsize got = in.gcount();
        if (got <= 0)
            break;
        sha.update(reinterpret_cast<const unsigned char*>(buffer.data()), static_cast<size_t>(got));
        left -= static_cast<uintmax_t>(got);
    }
    // Short of the size measured (a read error, or it shrank), or not the same size afterwards (it grew, or was
    // rewritten): the hash is not of the file that was measured.
    if (left != 0 || in.bad())
        return false;
    const uintmax_t after = fs::file_size(p, ec);
    if (ec || after != total)
        return false;
    hash = sha.hex();
    return true;
}

std::vector<std::string> projectVersionIds(const std::string& aesPath) {
    bool changed = false;
    return projectVersionIds(aesPath, kManifestBytes, changed);
}

std::vector<std::string> projectVersionIds(const std::string& aesPath, std::optional<uintmax_t> counted,
                                           bool& changed) {
    std::vector<std::string> ids;
    for (const auto& id : manifestTakeIds(pathOf(aesPath), counted, &changed))
        if (id != "main")
            ids.push_back(id);
    return ids;
}

bool linkFile(const std::string& albumFolder, const std::string& filePath, FileLink& link) {
    FileLink fresh;
    fresh.raw = link.raw;
    if (!fingerprint(filePath, fresh.size, fresh.print) || !fileHash(filePath, fresh.hash))
        return false;
    fillPathLink(albumFolder, pathOf(filePath), fresh);
    link = fresh;
    return true;
}

bool linkProject(const std::string& albumFolder, const std::string& aesPath, ProjectLink& link) {
    const fs::path aes = pathOf(aesPath);
    if (!isFile(aes) || inProjectSidecar(aes))
        return false; // a version snapshot carries its project's id, but it is not the project
    ProjectLink fresh;
    fresh.raw = link.raw;
    fillPathLink(albumFolder, aes, fresh);
    takeIdentity(aes, link, fresh);
    link = fresh;
    return true;
}

namespace {

/// searchRoots, and the roots it could not look at (no permission to reach them, a drive that fails): a missing root
/// or one that is not a folder is only skipped, but one that could not be checked may hold a match.
std::vector<std::string> rootsOf(const std::string& albumFolder, const PathLink& link,
                                 const std::vector<std::string>& extraRoots, std::vector<std::string>* unreadable) {
    std::vector<fs::path> wanted;
    wanted.push_back(pathOf(albumFolder));
    for (const auto& place : storedPlaces(albumFolder, link)) {
        const fs::path folder = place.parent_path();
        wanted.push_back(folder);
        wanted.push_back(folder.parent_path());
    }
    for (const auto& extra : extraRoots)
        wanted.push_back(pathOf(extra));

    std::vector<std::string> roots;
    std::set<std::string> seen;
    for (const auto& folder : wanted) {
        if (folder.empty())
            continue;
        std::error_code ec;
        const fs::file_status status = fs::status(folder, ec);
        if (status.type() == fs::file_type::not_found)
            continue;
        if (ec) {
            if (unreadable)
                unreadable->push_back(folder.u8string());
            continue;
        }
        if (!fs::is_directory(status))
            continue;
        // As the system reaches it: "Album/link/.." can be the top of the drive, whatever its spelling says.
        const fs::path abs = physicalOf(folder);
        if (abs == abs.root_path())
            continue; // never walk a whole drive
        if (seen.insert(keyOf(abs)).second)
            roots.push_back(abs.u8string());
    }
    return roots;
}

} // namespace

std::vector<std::string> searchRoots(const std::string& albumFolder, const PathLink& link,
                                     const std::vector<std::string>& extraRoots) {
    return rootsOf(albumFolder, link, extraRoots, nullptr);
}

namespace {

Resolution findFile(const std::string& albumFolder, const FileLink& link, const std::vector<std::string>& extraRoots,
                    uint64_t proofBytes) {
    Resolution r;
    ProofBudget budget{proofBytes};
    // Where it was. A file there with other content was re-exported in place: it is still this song's file. Size and
    // fingerprint tell most re-exports; where the link has a hash, it is checked too, since a re-export can change
    // only the middle of a file. One too large for what is left to read is taken on its fingerprint, marked unverified.
    fs::path changedAt;
    for (const auto& place : storedPlaces(albumFolder, link)) {
        if (!isFile(place))
            continue;
        if (link.print.empty() && link.hash.empty()) {
            r.state = LinkState::Found; // nothing to tell it by but its place
            r.path = place.u8string();
            return r;
        }
        uint64_t size = 0;
        std::string print;
        if (!fingerprint(place.u8string(), size, print)) {
            noteUnreadable(r, {place.u8string()});
            continue;
        }
        // A link with a hash and no fingerprint is told by its hash alone.
        bool same = link.print.empty() || (size == link.size && print == link.print);
        bool unverified = false;
        if (same && !link.hash.empty()) {
            if (budget.take(size)) {
                std::string hash;
                if (!fileHash(place.u8string(), hash, size)) {
                    noteUnreadable(r, {place.u8string()});
                    continue;
                }
                same = hash == link.hash;
            } else {
                unverified = true; // taken on its fingerprint, and said so
            }
        }
        if (same) {
            r.state = LinkState::Found;
            r.path = place.u8string();
            r.unverified = unverified;
            return r;
        }
        if (changedAt.empty())
            changedAt = place;
    }
    if (!changedAt.empty()) {
        r.state = LinkState::Found;
        r.path = changedAt.u8string();
        r.changed = true;
        return r;
    }

    // Size and fingerprint find the candidates cheaply; only the whole-file hash proves one is this file. A link
    // made without a hash can only offer what its fingerprint finds.
    std::vector<std::string> unreadableRoots;
    const Walk walk = walkFiles(rootsOf(albumFolder, link, extraRoots, &unreadableRoots), false);
    noteWalk(walk, r);
    noteUnreadable(r, unreadableRoots);
    std::vector<fs::path> proven, clues, sameName;
    budget = ProofBudget{proofBytes}; // the search has its own allowance
    for (const auto& file : walk.files) {
        std::error_code ec;
        const uintmax_t size = fs::file_size(file, ec);
        if (ec) {
            if (ec != std::errc::no_such_file_or_directory)
                noteUnreadable(r, {file.u8string()}); // it may be a match; one gone since it was listed is not
        } else if (!link.print.empty() && size == link.size) {
            // fingerprint() reads kPrintBytes from each end, the overlap twice on a file shorter than both.
            const uintmax_t printRead = std::min<uintmax_t>(size, kPrintBytes) + (size > kPrintBytes ? kPrintBytes : 0);
            if (!budget.take(printRead))
                break;
            uint64_t s = 0;
            std::string print, hash;
            // A same-size file that cannot be read may be this one: the search then did not prove it is the only one.
            // Read only as far as was counted: a file that grew past it since it was listed, or changed while it was
            // read, is not proven here, and the search says it did not look at it.
            if (!fingerprint(file.u8string(), s, print, size)) {
                noteUnreadable(r, {file.u8string()});
                continue;
            }
            if (s == link.size && print == link.print) {
                if (link.hash.empty()) {
                    clues.push_back(file);
                    continue;
                }
                if (!budget.take(size))
                    break;
                if (!fileHash(file.u8string(), hash, size)) {
                    noteUnreadable(r, {file.u8string()});
                    continue;
                }
                if (hash == link.hash) {
                    proven.push_back(file);
                    continue;
                }
            }
        }
        if (!link.name.empty() && file.filename().u8string() == link.name)
            sameName.push_back(file);
    }
    r.truncated = r.truncated || budget.spent;
    if (proven.size() == 1 && !r.truncated && r.unreadable.empty()) {
        r.state = LinkState::Moved;
        r.path = proven.front().u8string();
    } else if (!proven.empty()) {
        r.state = LinkState::Ambiguous; // several proven, or one in a search that did not finish
        r.candidates = utf8(proven);
    } else if (!clues.empty()) {
        r.state = LinkState::Ambiguous;
        r.unproven = true;
        r.candidates = utf8(clues);
    } else if (!sameName.empty()) {
        r.state = LinkState::Ambiguous;
        r.nameOnly = true;
        r.candidates = utf8(sameName);
    }
    return r;
}

Resolution findProject(const std::string& albumFolder, const ProjectLink& link,
                       const std::vector<std::string>& extraRoots, uint64_t proofBytes) {
    Resolution r;
    const bool hasId = ProjectIdentity::isValid(link.projectId);
    auto mixesGone = [&](const fs::path& aes) { return versionsMissing(link, aes.u8string()); };

    // Where it was. The file there is this project if its id says so, or if the link has no id to ask with. Any
    // other file there is not taken as it: this project is looked for first. A file that names another project is
    // only reported as changed; one with no id (saved by an older Aestra, or another older project) is only offered.
    fs::path replacedAt, idlessAt;
    for (const auto& place : storedPlaces(albumFolder, link)) {
        if (!isFile(place) || inProjectSidecar(place))
            continue;
        std::string id;
        if (hasId && ProjectIdentity::readId(place.u8string(), id) == ProjectIdentity::ReadResult::Unreadable) {
            noteUnreadable(r, {place.u8string()}); // it may still be this project: looked for, and then offered
            continue;
        }
        if (!hasId || id == link.projectId) {
            r.state = LinkState::Found;
            r.path = place.u8string();
            r.mixesMissing = mixesGone(place);
            return r;
        }
        fs::path& slot = ProjectIdentity::isValid(id) ? replacedAt : idlessAt;
        if (slot.empty())
            slot = place;
    }

    const std::set<std::string> wanted(link.versions.begin(), link.versions.end());
    std::vector<std::string> unreadableRoots;
    const Walk walk = walkFiles(rootsOf(albumFolder, link, extraRoots, &unreadableRoots), true);
    noteWalk(walk, r);
    noteUnreadable(r, unreadableRoots);
    std::vector<fs::path> proven, clues, sameName;
    ProofBudget budget{proofBytes};
    for (const auto& file : walk.files) {
        if (!hasAesExtension(file) || inProjectSidecar(file))
            continue; // a snapshot carries its project's id, but it is not the project
        std::error_code ec;
        const uintmax_t size = fs::file_size(file, ec);
        if (ec) {
            // Gone since the walk listed it: nothing to prove. Otherwise it may be this project, unchecked.
            if (ec != std::errc::no_such_file_or_directory)
                noteUnreadable(r, {file.u8string()});
            continue;
        }
        // A file too large for the id reader is not read, so it costs nothing; it can still be a clue below. Nor is
        // one read when the link has no id to compare it with: only its versions and name can say anything then.
        const bool readable = hasId && size <= ProjectIdentity::kMaxReadBytes;
        if (!budget.take(readable ? size : 0))
            break;
        // A file cut off mid-write gives no id (the loader would refuse it) and so is a clue at most; one that cannot
        // be read may be this project, so the search did not prove a match is the only one. The reader reads no more
        // than the size counted above, so a file that grows meanwhile cannot spend past the budget.
        std::string id;
        if (readable && ProjectIdentity::readId(file.u8string(), id, size) == ProjectIdentity::ReadResult::Unreadable) {
            noteUnreadable(r, {file.u8string()});
            continue;
        }
        if (hasId && ProjectIdentity::isValid(id)) {
            if (id == link.projectId)
                proven.push_back(file);
            continue; // another project: never offered, whatever it is called or whichever versions it shares
        }
        // No id on one side: what is left are clues, never proof.
        const std::optional<uintmax_t> manifestSize = wanted.empty() ? std::nullopt : manifestBytes(file);
        if (!wanted.empty() && !budget.take(manifestSize.value_or(0)))
            break;
        bool manifestChanged = false;
        if (sharesVersion(wanted, file, manifestSize, manifestChanged))
            clues.push_back(file);
        else if (manifestChanged)
            noteUnreadable(r, {file.u8string()}); // its versions changed while looked at: not checked
        else if (!link.name.empty() && file.filename().u8string() == link.name)
            sameName.push_back(file);
    }

    r.truncated = r.truncated || budget.spent;
    // The file without an id at its old place is offered first, with any clues found elsewhere.
    if (!idlessAt.empty() && std::find(clues.begin(), clues.end(), idlessAt) == clues.end())
        clues.insert(clues.begin(), idlessAt);

    const std::vector<fs::path>* chosen = nullptr;
    if (proven.size() == 1 && !r.truncated && r.unreadable.empty()) {
        r.state = LinkState::Moved;
        r.path = proven.front().u8string();
        r.mixesMissing = mixesGone(proven.front());
        return r;
    }
    if (!proven.empty()) {
        chosen = &proven; // several proven, or one in a search that did not finish
    } else if (!clues.empty()) {
        chosen = &clues;
        r.unproven = true;
    } else if (!sameName.empty()) {
        chosen = &sameName;
        r.nameOnly = true;
    }
    if (chosen) {
        r.state = LinkState::Ambiguous;
        r.candidates = utf8(*chosen);
        for (const auto& file : *chosen)
            r.mixesMissing = r.mixesMissing || mixesGone(file);
        return r;
    }
    if (!replacedAt.empty()) {
        r.state = LinkState::Found;
        r.path = replacedAt.u8string();
        r.changed = true; // the file at its place says it is another project: the screen asks before using it
    }
    return r;
}

} // namespace

Resolution resolveFile(const std::string& albumFolder, const FileLink& link, const std::vector<std::string>& extraRoots,
                       uint64_t proofBytes) {
    return sortUnreadable(findFile(albumFolder, link, extraRoots, proofBytes));
}

Resolution resolveProject(const std::string& albumFolder, const ProjectLink& link,
                          const std::vector<std::string>& extraRoots, uint64_t proofBytes) {
    return sortUnreadable(findProject(albumFolder, link, extraRoots, proofBytes));
}

bool relinkFile(const std::string& albumFolder, FileLink& link, const std::string& newPath) {
    return linkFile(albumFolder, newPath, link);
}

bool versionsMissing(const ProjectLink& link, const std::string& aesPath) {
    return !link.versions.empty() && !isDir(takesDirOf(pathOf(aesPath)));
}

bool relinkProject(const std::string& albumFolder, ProjectLink& link, const std::string& newPath) {
    return linkProject(albumFolder, newPath, link);
}

std::string inAlbum(const std::string& albumFolder, const std::string& rel) {
    return (pathOf(albumFolder) / pathOf(rel)).lexically_normal().u8string();
}

} // namespace Albums
} // namespace Aestra

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AlbumLinks.h"

#include "AestraJSON.h"
#include "ProjectIdentity.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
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

/// The Versions manifest's take ids, read as TakeManager writes them ({"version": n, "takes": [{"id": ...}]}).
std::vector<std::string> manifestTakeIds(const fs::path& aes) {
    std::vector<std::string> ids;
    const fs::path manifest = takesDirOf(aes) / "manifest.json";
    std::error_code ec;
    if (!fs::is_regular_file(manifest, ec) || ec)
        return ids;
    const uintmax_t size = fs::file_size(manifest, ec);
    if (ec || size > 16u * 1024 * 1024)
        return ids;
    std::ifstream in(manifest, std::ios::binary);
    if (!in)
        return ids;
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const JSON root = JSON::parse(text);
    if (!root.isObject() || !root.has("version") || !root["version"].isNumber() || root["version"].asNumber() < 1.0 ||
        !root.has("takes") || !root["takes"].isArray())
        return ids;
    const JSON& takes = root["takes"];
    for (size_t i = 0; i < takes.size(); ++i) {
        const JSON& take = takes[i];
        if (!take.isObject() || !take.has("id") || !take["id"].isString())
            continue;
        const std::string id = take["id"].asString();
        if (!id.empty() && id.size() <= 128)
            ids.push_back(id);
    }
    return ids;
}

fs::path absoluteOf(const fs::path& p) {
    std::error_code ec;
    fs::path a = fs::absolute(p, ec);
    return (ec ? p : a).lexically_normal();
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
    const fs::path abs = absoluteOf(target);
    const fs::path album = absoluteOf(pathOf(albumFolder));
    link.abs = abs.generic_u8string();
    link.name = abs.filename().u8string();
    const fs::path rel = abs.lexically_relative(album); // empty across drives: then only abs is kept
    link.rel = rel.empty() ? std::string() : rel.generic_u8string();
}

/// The stored places of a link, in the order they are tried.
std::vector<fs::path> storedPlaces(const std::string& albumFolder, const PathLink& link) {
    std::vector<fs::path> places;
    if (!link.rel.empty())
        places.push_back((pathOf(albumFolder) / pathOf(link.rel)).lexically_normal());
    if (!link.abs.empty())
        places.push_back(pathOf(link.abs).lexically_normal());
    return places;
}

bool hasAesExtension(const fs::path& p) {
    std::string ext = p.extension().u8string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return std::tolower(c); });
    return ext == ".aes";
}

/// Versions and history folders hold snapshots of a project, not projects.
bool isProjectSidecar(const fs::path& dir) {
    const std::string ext = dir.extension().u8string();
    return ext == ".takes" || ext == ".history";
}

/// What a search walked: the files, and what it could not look at.
struct Walk {
    std::vector<fs::path> files;         ///< Every regular file, each once, in a stable order.
    std::vector<std::string> unreadable; ///< Folders it could not open, or stopped reading partway.
    bool truncated = false;              ///< It hit kSearchEntries.
};

/**
 * @brief Every regular file under the roots, bounded by depth and count.
 *
 * Each folder is opened on its own, so one that cannot be read (no permission, a disconnected drive, a folder that
 * vanished mid-search) is noted and skipped and the search goes on with the rest. Folder links are not followed, so
 * a link loop cannot trap it.
 */
Walk walkFiles(const std::vector<std::string>& roots, bool skipProjectSidecars) {
    Walk walk;
    std::set<std::string> seenFiles, unreadable;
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
                std::error_code typeEc;
                if (entry.is_symlink(typeEc) && entry.is_directory(typeEc))
                    continue; // never follow a folder link
                if (entry.is_directory(typeEc)) {
                    if (depth + 1 < kSearchDepth && !(skipProjectSidecars && isProjectSidecar(entry.path())))
                        subfolders.push_back(entry.path());
                } else if (entry.is_regular_file(typeEc)) {
                    if (seenFiles.insert(keyOf(entry.path())).second)
                        walk.files.push_back(entry.path());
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

void noteWalk(const Walk& walk, Resolution& r) {
    r.unreadable = walk.unreadable;
    r.truncated = walk.truncated;
}

std::vector<std::string> utf8(const std::vector<fs::path>& paths) {
    std::vector<std::string> out;
    for (const auto& p : paths)
        out.push_back(p.u8string());
    return out;
}

} // namespace

bool fingerprint(const std::string& path, uint64_t& size, std::string& print) {
    const fs::path p = pathOf(path);
    std::error_code ec;
    if (!isFile(p))
        return false;
    const uintmax_t total = fs::file_size(p, ec);
    if (ec)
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

/// SHA-256 (FIPS 180-4), kept here so linking needs no crypto library.
class Sha256 {
public:
    void update(const unsigned char* data, size_t length) {
        for (size_t i = 0; i < length; ++i) {
            m_block[m_used++] = data[i];
            if (m_used == 64) {
                compress();
                m_used = 0;
            }
        }
        m_bits += static_cast<uint64_t>(length) * 8;
    }

    std::string hex() {
        const uint64_t bits = m_bits;
        const unsigned char pad = 0x80;
        update(&pad, 1);
        const unsigned char zero = 0;
        while (m_used != 56)
            update(&zero, 1);
        unsigned char length[8];
        for (int i = 0; i < 8; ++i)
            length[i] = static_cast<unsigned char>(bits >> (56 - 8 * i));
        update(length, 8);
        static const char* const kHex = "0123456789abcdef";
        std::string out;
        for (uint32_t word : m_state)
            for (int shift = 28; shift >= 0; shift -= 4)
                out += kHex[(word >> shift) & 0xF];
        return out;
    }

private:
    static uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

    void compress() {
        static const uint32_t k[64] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
            0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
            0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
            0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
            0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
            0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
            0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
            0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
        uint32_t w[64];
        for (size_t i = 0; i < 16; ++i)
            w[i] = (uint32_t(m_block[4 * i]) << 24) | (uint32_t(m_block[4 * i + 1]) << 16) |
                   (uint32_t(m_block[4 * i + 2]) << 8) | uint32_t(m_block[4 * i + 3]);
        for (int i = 16; i < 64; ++i) {
            const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = m_state[0], b = m_state[1], c = m_state[2], d = m_state[3];
        uint32_t e = m_state[4], f = m_state[5], g = m_state[6], h = m_state[7];
        for (int i = 0; i < 64; ++i) {
            const uint32_t t1 = h + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + k[i] + w[i];
            const uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
            h = g;
            g = f;
            f = e;
            e = d + t1;
            d = c;
            c = b;
            b = a;
            a = t1 + t2;
        }
        m_state[0] += a;
        m_state[1] += b;
        m_state[2] += c;
        m_state[3] += d;
        m_state[4] += e;
        m_state[5] += f;
        m_state[6] += g;
        m_state[7] += h;
    }

    std::array<uint32_t, 8> m_state{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                    0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::array<unsigned char, 64> m_block{};
    size_t m_used = 0;
    uint64_t m_bits = 0;
};

/// Sets @p link's id and version ids from the project at @p aes: the one identity rule for linking and relinking.
void takeIdentity(const fs::path& aes, const ProjectLink& previous, ProjectLink& link) {
    link.projectId = ProjectIdentity::read(aes.u8string());
    link.versions = projectVersionIds(aes.u8string());
    // Proven to be the same project, but its Versions folder did not come with it: its version ids are still its own.
    if (link.versions.empty() && ProjectIdentity::isValid(link.projectId) && link.projectId == previous.projectId)
        link.versions = previous.versions;
}

bool sharesVersion(const std::set<std::string>& wanted, const fs::path& aes) {
    if (wanted.empty())
        return false;
    for (const auto& id : projectVersionIds(aes.u8string()))
        if (wanted.count(id) > 0)
            return true;
    return false;
}

} // namespace

std::string sha256Hex(const std::string& bytes) {
    Sha256 sha;
    sha.update(reinterpret_cast<const unsigned char*>(bytes.data()), bytes.size());
    return sha.hex();
}

bool fileHash(const std::string& path, std::string& hash) {
    const fs::path p = pathOf(path);
    if (!isFile(p))
        return false;
    std::ifstream in(p, std::ios::binary);
    if (!in)
        return false;
    Sha256 sha;
    std::vector<char> buffer(1 << 20);
    while (in) {
        in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const std::streamsize got = in.gcount();
        if (got > 0)
            sha.update(reinterpret_cast<const unsigned char*>(buffer.data()), static_cast<size_t>(got));
    }
    if (!in.eof())
        return false; // a read error, not the end of the file
    hash = sha.hex();
    return true;
}

std::vector<std::string> projectVersionIds(const std::string& aesPath) {
    std::vector<std::string> ids;
    for (const auto& id : manifestTakeIds(pathOf(aesPath)))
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
    if (!isFile(aes))
        return false;
    ProjectLink fresh;
    fresh.raw = link.raw;
    fillPathLink(albumFolder, aes, fresh);
    takeIdentity(aes, link, fresh);
    link = fresh;
    return true;
}

std::vector<std::string> searchRoots(const std::string& albumFolder, const PathLink& link,
                                     const std::vector<std::string>& extraRoots) {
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
        if (folder.empty() || !isDir(folder))
            continue;
        const fs::path abs = absoluteOf(folder);
        if (abs == abs.root_path())
            continue; // never walk a whole drive
        if (seen.insert(keyOf(abs)).second)
            roots.push_back(abs.u8string());
    }
    return roots;
}

Resolution resolveFile(const std::string& albumFolder, const FileLink& link,
                       const std::vector<std::string>& extraRoots) {
    Resolution r;
    // Where it was. A file there with other content was re-exported in place: it is still this song's file.
    fs::path changedAt;
    for (const auto& place : storedPlaces(albumFolder, link)) {
        if (!isFile(place))
            continue;
        uint64_t size = 0;
        std::string print;
        const bool same = fingerprint(place.u8string(), size, print) && size == link.size && print == link.print;
        if (same || link.print.empty()) {
            r.state = LinkState::Found;
            r.path = place.u8string();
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
    const Walk walk = walkFiles(searchRoots(albumFolder, link, extraRoots), false);
    noteWalk(walk, r);
    std::vector<fs::path> proven, clues, sameName;
    for (const auto& file : walk.files) {
        std::error_code ec;
        const uintmax_t size = fs::file_size(file, ec);
        if (!ec && !link.print.empty() && size == link.size) {
            uint64_t s = 0;
            std::string print, hash;
            if (fingerprint(file.u8string(), s, print) && print == link.print) {
                if (link.hash.empty()) {
                    clues.push_back(file);
                    continue;
                }
                if (fileHash(file.u8string(), hash) && hash == link.hash) {
                    proven.push_back(file);
                    continue;
                }
            }
        }
        if (!link.name.empty() && file.filename().u8string() == link.name)
            sameName.push_back(file);
    }
    if (proven.size() == 1) {
        r.state = LinkState::Moved;
        r.path = proven.front().u8string();
    } else if (proven.size() > 1) {
        r.state = LinkState::Ambiguous;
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

Resolution resolveProject(const std::string& albumFolder, const ProjectLink& link,
                          const std::vector<std::string>& extraRoots) {
    Resolution r;
    const bool hasId = ProjectIdentity::isValid(link.projectId);
    // A project's id says who it is; a file without one (an older project) cannot say it is someone else.
    auto otherProject = [&](const fs::path& aes) {
        if (!hasId)
            return false;
        const std::string id = ProjectIdentity::read(aes.u8string());
        return ProjectIdentity::isValid(id) && id != link.projectId;
    };
    auto mixesGone = [&](const fs::path& aes) { return !link.versions.empty() && !isDir(takesDirOf(aes)); };

    // Where it was. Another project saved over that place is not this one: look for this one first.
    fs::path replacedAt;
    for (const auto& place : storedPlaces(albumFolder, link)) {
        if (!isFile(place))
            continue;
        if (!otherProject(place)) {
            r.state = LinkState::Found;
            r.path = place.u8string();
            return r;
        }
        if (replacedAt.empty())
            replacedAt = place;
    }

    const std::set<std::string> wanted(link.versions.begin(), link.versions.end());
    const Walk walk = walkFiles(searchRoots(albumFolder, link, extraRoots), true);
    noteWalk(walk, r);
    std::vector<fs::path> proven, clues, sameName;
    for (const auto& file : walk.files) {
        if (!hasAesExtension(file))
            continue;
        const std::string id = ProjectIdentity::read(file.u8string());
        if (hasId && ProjectIdentity::isValid(id)) {
            if (id == link.projectId)
                proven.push_back(file);
            continue; // another project: never offered, whatever it is called or whichever versions it shares
        }
        // No id on one side: what is left are clues, never proof.
        if (sharesVersion(wanted, file))
            clues.push_back(file);
        else if (!link.name.empty() && file.filename().u8string() == link.name)
            sameName.push_back(file);
    }

    const std::vector<fs::path>* chosen = nullptr;
    if (proven.size() == 1) {
        r.state = LinkState::Moved;
        r.path = proven.front().u8string();
        r.mixesMissing = mixesGone(proven.front());
        return r;
    }
    if (proven.size() > 1) {
        chosen = &proven;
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

bool relinkFile(const std::string& albumFolder, FileLink& link, const std::string& newPath) {
    return linkFile(albumFolder, newPath, link);
}

bool relinkProject(const std::string& albumFolder, ProjectLink& link, const std::string& newPath) {
    return linkProject(albumFolder, newPath, link);
}

std::string inAlbum(const std::string& albumFolder, const std::string& rel) {
    return (pathOf(albumFolder) / pathOf(rel)).lexically_normal().u8string();
}

} // namespace Albums
} // namespace Aestra

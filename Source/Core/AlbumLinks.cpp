// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AlbumLinks.h"

#include "TakeManager.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <set>

namespace Aestra {
namespace Albums {

namespace fs = std::filesystem;

namespace {

fs::path pathOf(const std::string& utf8) {
    return fs::u8path(utf8);
}

/// The narrow path TakeManager takes, as the rest of the app passes project paths to it.
std::string projectPathArg(const fs::path& p) {
    return p.string();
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

/// Every regular file under the roots, bounded by depth and count, each once, in a stable order.
std::vector<fs::path> listFiles(const std::vector<std::string>& roots, bool skipProjectSidecars) {
    std::vector<fs::path> files;
    std::set<std::string> seen;
    size_t visited = 0;
    for (const auto& root : roots) {
        std::error_code ec;
        fs::recursive_directory_iterator it(pathOf(root), fs::directory_options::skip_permission_denied, ec);
        const fs::recursive_directory_iterator end;
        while (!ec && it != end) {
            if (++visited > kSearchEntries)
                break;
            const fs::directory_entry& entry = *it;
            std::error_code typeEc;
            if (entry.is_directory(typeEc)) {
                if (it.depth() + 1 >= kSearchDepth || (skipProjectSidecars && isProjectSidecar(entry.path())))
                    it.disable_recursion_pending();
            } else if (entry.is_regular_file(typeEc)) {
                if (seen.insert(keyOf(entry.path())).second)
                    files.push_back(entry.path());
            }
            it.increment(ec);
        }
        if (visited > kSearchEntries)
            break;
    }
    std::sort(files.begin(), files.end());
    return files;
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

std::vector<std::string> projectVersionIds(const std::string& aesPath) {
    std::vector<std::string> ids;
    const TakeManager::Manifest manifest = TakeManager::loadManifest(projectPathArg(pathOf(aesPath)));
    if (!manifest.ok)
        return ids;
    for (const auto& take : manifest.takes)
        if (!take.id.empty() && take.id != "main")
            ids.push_back(take.id);
    return ids;
}

bool linkFile(const std::string& albumFolder, const std::string& filePath, FileLink& link) {
    FileLink fresh;
    fresh.raw = link.raw;
    if (!fingerprint(filePath, fresh.size, fresh.print))
        return false;
    fillPathLink(albumFolder, pathOf(filePath), fresh);
    link = fresh;
    return true;
}

bool linkProject(const std::string& albumFolder, const std::string& aesPath, ProjectLink& link) {
    if (!isFile(pathOf(aesPath)))
        return false;
    ProjectLink fresh;
    fresh.raw = link.raw;
    fillPathLink(albumFolder, pathOf(aesPath), fresh);
    fresh.versions = projectVersionIds(aesPath);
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

    std::vector<fs::path> exact, sameName;
    for (const auto& file : listFiles(searchRoots(albumFolder, link, extraRoots), false)) {
        std::error_code ec;
        const uintmax_t size = fs::file_size(file, ec);
        if (!ec && !link.print.empty() && size == link.size) {
            uint64_t s = 0;
            std::string print;
            if (fingerprint(file.u8string(), s, print) && print == link.print) {
                exact.push_back(file);
                continue;
            }
        }
        if (!link.name.empty() && file.filename().u8string() == link.name)
            sameName.push_back(file);
    }
    if (exact.size() == 1) {
        r.state = LinkState::Moved;
        r.path = exact.front().u8string();
    } else if (exact.size() > 1) {
        r.state = LinkState::Ambiguous;
        r.candidates = utf8(exact);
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
    for (const auto& place : storedPlaces(albumFolder, link)) {
        if (isFile(place)) {
            r.state = LinkState::Found;
            r.path = place.u8string();
            return r;
        }
    }

    const std::set<std::string> wanted(link.versions.begin(), link.versions.end());
    std::vector<fs::path> strong, sameName;
    for (const auto& file : listFiles(searchRoots(albumFolder, link, extraRoots), true)) {
        if (!hasAesExtension(file))
            continue;
        bool shares = false;
        if (!wanted.empty())
            for (const auto& id : projectVersionIds(file.u8string()))
                shares = shares || wanted.count(id) > 0;
        if (shares)
            strong.push_back(file);
        else if (!link.name.empty() && file.filename().u8string() == link.name)
            sameName.push_back(file);
    }
    if (strong.size() == 1) {
        r.state = LinkState::Moved;
        r.path = strong.front().u8string();
    } else if (strong.size() > 1) {
        r.state = LinkState::Ambiguous;
        r.candidates = utf8(strong);
    } else if (!sameName.empty()) {
        r.state = LinkState::Ambiguous;
        r.nameOnly = true;
        r.candidates = utf8(sameName);
        if (!wanted.empty())
            for (const auto& file : sameName)
                r.mixesMissing = r.mixesMissing || !isDir(pathOf(TakeManager::getTakesDirectory(projectPathArg(file))));
    }
    return r;
}

bool relinkFile(const std::string& albumFolder, FileLink& link, const std::string& newPath) {
    return linkFile(albumFolder, newPath, link);
}

bool relinkProject(const std::string& albumFolder, ProjectLink& link, const std::string& newPath) {
    const std::vector<std::string> previous = link.versions;
    if (!linkProject(albumFolder, newPath, link))
        return false;
    if (link.versions.empty())
        link.versions = previous; // a project relinked without its Versions folder is still recognisable later
    return true;
}

std::string inAlbum(const std::string& albumFolder, const std::string& rel) {
    return (pathOf(albumFolder) / pathOf(rel)).lexically_normal().u8string();
}

} // namespace Albums
} // namespace Aestra

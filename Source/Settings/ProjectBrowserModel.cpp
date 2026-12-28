// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "ProjectBrowserModel.h"

#include "../Components/FileBrowser.h"
#include "../Core/PathText.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <system_error>

namespace Aestra {
namespace {

constexpr std::size_t kMaxEntries = 5000;

std::string lowerCopy(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool containsCaseInsensitive(std::string_view haystack, std::string_view needle) {
    if (needle.empty())
        return true;
    const std::string h = lowerCopy(std::string(haystack));
    const std::string n = lowerCopy(std::string(needle));
    return h.find(n) != std::string::npos;
}

bool hasProjectExtension(const std::filesystem::path& p) {
    const std::string ext = lowerCopy(PathText::utf8(p.extension()));
    return AestraUI::FileFilter::contains(AestraUI::FileFilter::projectExtensions, ext);
}

std::filesystem::file_time_type modifiedTime(const std::filesystem::path& p) {
    std::error_code ec;
    const auto t = std::filesystem::last_write_time(p, ec);
    return ec ? std::filesystem::file_time_type{} : t;
}

bool nameLess(const ProjectBrowserRow& a, const ProjectBrowserRow& b) {
    const std::string al = lowerCopy(a.name);
    const std::string bl = lowerCopy(b.name);
    if (al != bl)
        return al < bl;
    if (a.name != b.name)
        return a.name < b.name;
    return a.path < b.path;
}

} // namespace

// --- What counts as a project, and what belongs to one.

bool isProjectFile(const std::filesystem::path& path) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec) || ec) return false;
    if (hasProjectExtension(path)) return true;
    if (!path.extension().empty()) return false;  // .json, audio, notes: never a project by content
    // Saved without an extension (it happened): a project is a JSON object that starts like one. Read the head only.
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::string head(4096, '\0');
    in.read(head.data(), static_cast<std::streamsize>(head.size()));
    head.resize(static_cast<size_t>(in.gcount()));
    const size_t first = head.find_first_not_of(" \t\r\n");
    if (first == std::string::npos || head[first] != '{') return false;
    return head.find("\"arsenal\"") != std::string::npos ||
           (head.find("\"version\"") != std::string::npos && (head.find("\"tempo\"") != std::string::npos ||
                                                              head.find("\"tracks\"") != std::string::npos));
}

bool isProjectSidecar(const std::string& fileName, bool isDirectory) {
    const std::string lower = lowerCopy(fileName);
    const auto endsWith = [&](std::string_view tail) {
        return lower.size() > tail.size() && lower.compare(lower.size() - tail.size(), tail.size(), tail) == 0;
    };
    if (isDirectory) return endsWith(".takes") || endsWith(".history");
    return endsWith(".bak") || endsWith(".autosave");
}

int countVersions(const std::filesystem::path& projectPath) {
    // The versions live beside the project in <stem>.takes (TakeManager); each one has a snapshotPath.
    auto takesName = projectPath.stem();
    takesName += ".takes";
    const auto manifest = projectPath.parent_path() / takesName / "manifest.json";
    std::ifstream in(manifest, std::ios::binary);
    if (!in) return 0;
    std::string text;
    text.resize(1 << 20);  // a manifest is small; read at most 1 MB
    in.read(text.data(), static_cast<std::streamsize>(text.size()));
    text.resize(static_cast<size_t>(in.gcount()));
    int n = 0;
    for (size_t at = text.find("\"snapshotPath\""); at != std::string::npos; at = text.find("\"snapshotPath\"", at + 1)) ++n;
    return n;
}

std::string projectDisplayName(const std::filesystem::path& projectPath) {
    // u8string(): string() narrows through the Windows ANSI code page and throws on a name it cannot map.
    return hasProjectExtension(projectPath) ? projectPath.stem().u8string() : projectPath.filename().u8string();
}

std::string locationLabel(const std::filesystem::path& folder, const std::filesystem::path& home) {
    std::error_code ec;
    std::filesystem::path shown = folder;
    bool underHome = false;
    if (!home.empty()) {
        const auto rel = std::filesystem::relative(folder, home, ec);
        // Outside home when the first element is "..". A path element compare, not a string search: native() is
        // std::wstring on Windows, and a folder named "..hidden" is still inside home.
        if (!ec && !rel.empty() && *rel.begin() != std::filesystem::path("..")) {
            shown = rel;
            underHome = true;
        }
    }
    const std::filesystem::path root = shown.root_directory(); // "/" here, "\\" on Windows
    std::string out;
    for (const auto& part : shown) {
        const std::string piece = part.u8string(); // UTF-8 on every platform; string() can throw on Windows
        if (piece.empty() || piece == "." || (!root.empty() && part == root))
            continue;
        out += (out.empty() ? "" : " \xE2\x80\xBA ") + piece;
    }
    if (!out.empty())
        return out;
    // Nothing left to show: home itself reads Home; a filesystem root outside home ("/") reads as itself.
    return underHome ? std::string("Home") : folder.u8string();
}

namespace {
ProjectBrowserRow projectRow(const std::filesystem::path& p, const std::filesystem::path& home) {
    ProjectBrowserRow row{projectDisplayName(p), PathText::nativeOrUtf8(p), false, modifiedTime(p)};
    row.fsPath = p;
    row.versions = countVersions(p);
    row.where = locationLabel(p.parent_path(), home);
    return row;
}

/// Projects directly inside @p folder (bounded), without listing anything else.
int countProjectsIn(const std::filesystem::path& folder) {
    std::error_code ec;
    std::filesystem::directory_iterator it(folder, ec), end;
    int n = 0, seen = 0;
    for (; !ec && it != end && seen < 2000; it.increment(ec), ++seen) {
        const std::string name = PathText::utf8(it->path().filename());
        if (name.empty() || name.front() == '.' || isProjectSidecar(name, false)) continue;
        if (isProjectFile(it->path())) ++n;
    }
    return n;
}
} // namespace

std::vector<ProjectBrowserRow> listProjectFolder(const std::filesystem::path& folder, std::string& error,
                                                 const std::filesystem::path& home) {
    error.clear();
    std::vector<ProjectBrowserRow> folders;
    std::vector<ProjectBrowserRow> projects;

    std::error_code ec;
    if (folder.empty() || !std::filesystem::exists(folder, ec) || ec) {
        error = "Can't read this folder";
        return {};
    }
    if (!std::filesystem::is_directory(folder, ec) || ec) {
        error = "Can't read this folder";
        return {};
    }

    std::filesystem::directory_iterator it(folder, ec);
    if (ec) {
        error = "Can't read this folder";
        return {};
    }
    const std::filesystem::directory_iterator end;

    while (it != end && (folders.size() + projects.size()) < kMaxEntries) {
        const auto entry = *it;
        it.increment(ec);
        if (ec) {
            error = "Can't read this folder";
            return {};
        }

        const std::filesystem::path p = entry.path();
        const std::string fileName = PathText::utf8(p.filename());
        if (fileName.empty() || fileName.front() == '.')
            continue; // hidden dot-entries

        std::error_code typeEc;
        if (entry.is_directory(typeEc)) {
            if (typeEc || isProjectSidecar(fileName, true))
                continue; // a project's versions and history are part of it, not a place to browse
            const int count = countProjectsIn(p);
            if (count == 0)
                continue; // only folders that hold projects
            ProjectBrowserRow row{fileName, PathText::nativeOrUtf8(p), true, modifiedTime(p)};
            row.fsPath = p;
            row.projectCount = count;
            folders.push_back(std::move(row));
            continue;
        }
        if (isProjectSidecar(fileName, false) || !isProjectFile(p))
            continue;
        projects.push_back(projectRow(p, home));
    }

    std::sort(folders.begin(), folders.end(), nameLess);
    std::sort(projects.begin(), projects.end(), nameLess);

    std::vector<ProjectBrowserRow> out;
    out.reserve(folders.size() + projects.size());
    out.insert(out.end(), folders.begin(), folders.end());
    out.insert(out.end(), projects.begin(), projects.end());
    return out;
}

std::vector<ProjectBrowserRow> filterRows(const std::vector<ProjectBrowserRow>& rows, std::string_view query) {
    if (query.empty())
        return rows;
    std::vector<ProjectBrowserRow> out;
    for (const auto& row : rows)
        if (containsCaseInsensitive(row.name, query))
            out.push_back(row);
    return out;
}

std::vector<ProjectBrowserRow> recentRows(const std::vector<std::string>& recentPaths, const std::filesystem::path& home) {
    std::vector<ProjectBrowserRow> out;
    for (const auto& path : recentPaths) {
        if (path.empty())
            continue;
        std::error_code ec;
        if (!std::filesystem::exists(path, ec) || ec)
            continue;
        out.push_back(projectRow(std::filesystem::path(path), home));
    }
    return out;
}

std::vector<ProjectPlace> discoverPlaces(const std::filesystem::path& aestraRoot, const std::filesystem::path& home,
                                         const std::vector<std::string>& recentPaths) {
    std::vector<ProjectPlace> places;
    places.push_back({"Recent", {}, static_cast<int>(recentRows(recentPaths, home).size()), true});
    std::vector<std::filesystem::path> seen;
    const auto add = [&](const std::filesystem::path& folder, bool keepEmpty) {
        std::error_code ec;
        const auto canonical = std::filesystem::weakly_canonical(folder, ec);
        const auto key = ec ? folder : canonical;
        if (std::find(seen.begin(), seen.end(), key) != seen.end()) return;
        const int count = countProjectsIn(key);
        if (count == 0 && !keepEmpty) return;
        seen.push_back(key);
        places.push_back({locationLabel(key, home), key, count, false});
    };
    if (!aestraRoot.empty()) {
        add(aestraRoot, true);
        // Its subfolders that hold projects, two levels down; sidecars and dot-folders are not places.
        std::error_code ec;
        std::filesystem::directory_iterator it(aestraRoot, ec), end;
        for (int seenDirs = 0; !ec && it != end && seenDirs < 400; it.increment(ec), ++seenDirs) {
            std::error_code t;
            const std::string name = PathText::utf8(it->path().filename());
            if (!it->is_directory(t) || t || name.empty() || name.front() == '.' || isProjectSidecar(name, true)) continue;
            add(it->path(), false);
            std::error_code ec2;
            std::filesystem::directory_iterator it2(it->path(), ec2);
            for (int n2 = 0; !ec2 && it2 != end && n2 < 200; it2.increment(ec2), ++n2) {
                std::error_code t2;
                const std::string name2 = PathText::utf8(it2->path().filename());
                if (!it2->is_directory(t2) || t2 || name2.empty() || name2.front() == '.' || isProjectSidecar(name2, true)) continue;
                add(it2->path(), false);
            }
        }
    }
    for (const auto& path : recentPaths) {
        if (path.empty()) continue;
        std::error_code ec;
        if (!std::filesystem::exists(path, ec) || ec) continue;
        add(std::filesystem::path(path).parent_path(), false);
    }
    return places;
}

} // namespace Aestra

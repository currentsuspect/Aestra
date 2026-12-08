// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "ProjectBrowserModel.h"

#include "../Components/FileBrowser.h"

#include <algorithm>
#include <cctype>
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
    const std::string ext = lowerCopy(p.extension().string());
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

std::vector<ProjectBrowserRow> listProjectFolder(const std::filesystem::path& folder, std::string& error) {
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
        const std::string fileName = p.filename().string();

        std::error_code typeEc;
        if (entry.is_directory(typeEc)) {
            if (typeEc) {
                typeEc.clear();
                continue;
            }
            if (!fileName.empty() && fileName.front() == '.')
                continue; // hidden dot-folders
            folders.push_back(ProjectBrowserRow{fileName, p.string(), true, modifiedTime(p)});
            continue;
        }
        typeEc.clear();
        if (!entry.is_regular_file(typeEc) || typeEc)
            continue;
        if (!hasProjectExtension(p))
            continue;
        projects.push_back(ProjectBrowserRow{p.stem().string(), p.string(), false, modifiedTime(p)});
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

std::vector<ProjectBrowserRow> recentRows(const std::vector<std::string>& recentPaths) {
    std::vector<ProjectBrowserRow> out;
    for (const auto& path : recentPaths) {
        if (path.empty())
            continue;
        std::error_code ec;
        if (!std::filesystem::exists(path, ec) || ec)
            continue;
        const std::filesystem::path p(path);
        out.push_back(ProjectBrowserRow{p.stem().string(), p.string(), false, modifiedTime(p)});
    }
    return out;
}

} // namespace Aestra

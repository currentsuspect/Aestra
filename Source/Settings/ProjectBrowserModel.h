// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace Aestra {

/// One row in the project browser: a folder, a project file, or (Recent) an opened project.
struct ProjectBrowserRow {
    std::string name, path;
    bool isFolder{false};
    std::filesystem::file_time_type modified{};
};

/// Folders first, then project files; both sorted case-insensitively by name.
/// `folder` is listed one level deep. `error` is cleared, then set when the folder
/// can't be read; hidden dot-folders are skipped; only project extensions are listed.
/// Returns empty (with `error` set) when `folder` is missing or unreadable; never throws.
std::vector<ProjectBrowserRow> listProjectFolder(const std::filesystem::path& folder, std::string& error);

/// Rows whose name contains `query`, case-insensitive. Empty query returns all.
std::vector<ProjectBrowserRow> filterRows(const std::vector<ProjectBrowserRow>& rows, std::string_view query);

/// Recent project paths that still exist, newest first order preserved; non-existent and empty dropped.
std::vector<ProjectBrowserRow> recentRows(const std::vector<std::string>& recentPaths);

} // namespace Aestra

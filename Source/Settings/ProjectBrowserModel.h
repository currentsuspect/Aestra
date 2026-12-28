// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// What the Open Project dialog shows (owner, 13 Dec 2026: "a person just wants the projects and where they are"):
// one row per project, never the things kept beside it. A project's versions (X.takes), history (X.history) and
// backups (X.bak, X.before-*.bak) are part of that project, not rows of their own. Projects are recognised by their
// extension or, for files saved without one, by their content. Folders only show when they hold projects.

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace Aestra {

/// One row in the project browser: a folder that holds projects, or a project.
struct ProjectBrowserRow {
    std::string name;       ///< UTF-8, as shown
    std::string path;       ///< the app's string form of fsPath (PathText::nativeOrUtf8); for display and comparing rows
    bool isFolder{false};
    std::filesystem::file_time_type modified{};
    int versions{0};        ///< projects: saved versions in X.takes/manifest.json (0 when it has none)
    int projectCount{0};    ///< folders: projects directly inside
    std::string where;      ///< projects: the folder it lives in, as a person reads it ("Documents › Aestra")
    std::filesystem::path fsPath; ///< the file or folder itself: what to open or enter (never round-tripped through a string)

    /// Where this row is: fsPath, or (a row built from a string alone) that string read back as a path.
    std::filesystem::path location() const { return fsPath.empty() ? std::filesystem::path(path) : fsPath; }
};

/// A place the dialog lists on its left: Recent, or a folder that holds projects.
struct ProjectPlace {
    std::string name;                 ///< "Documents › Aestra"
    std::filesystem::path folder;     ///< empty for Recent
    int count{0};                     ///< projects directly inside (Recent: recent projects that still exist)
    bool recent{false};
};

/// A project file: a project extension, or no extension and content that starts like a project (saved without one).
bool isProjectFile(const std::filesystem::path& path);

/// Kept beside a project and part of it, never a row: X.takes and X.history folders, X.bak and X.before-*.bak files.
bool isProjectSidecar(const std::string& fileName, bool isDirectory);

/// Saved versions of the project at @p projectPath (its X.takes/manifest.json); 0 when it has none.
int countVersions(const std::filesystem::path& projectPath);

/// The project's name as a person reads it: the file name without a project extension.
std::string projectDisplayName(const std::filesystem::path& projectPath);

/// @p folder as a person reads it, relative to @p home where it can be: "Documents › Aestra".
std::string locationLabel(const std::filesystem::path& folder, const std::filesystem::path& home);

/// Folders that hold projects (with their count), then projects; both sorted case-insensitively by name.
/// `folder` is read one level deep; sidecars and hidden dot-entries are skipped. `error` is cleared, then set when
/// the folder can't be read. Never throws.
std::vector<ProjectBrowserRow> listProjectFolder(const std::filesystem::path& folder, std::string& error,
                                                 const std::filesystem::path& home = {});

/// Rows whose name contains `query`, case-insensitive. Empty query returns all.
std::vector<ProjectBrowserRow> filterRows(const std::vector<ProjectBrowserRow>& rows, std::string_view query);

/// Recent project paths that still exist, in the order given; non-existent and empty dropped.
std::vector<ProjectBrowserRow> recentRows(const std::vector<std::string>& recentPaths, const std::filesystem::path& home = {});

/// Where the projects are, found by looking: Recent, the Aestra folder, its subfolders (two levels) that hold
/// projects, and the folders recent projects live in. Places with no projects are left out (the Aestra folder stays).
std::vector<ProjectPlace> discoverPlaces(const std::filesystem::path& aestraRoot, const std::filesystem::path& home,
                                         const std::vector<std::string>& recentPaths);

} // namespace Aestra

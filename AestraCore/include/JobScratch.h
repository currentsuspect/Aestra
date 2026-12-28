// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// JobScratch — where long jobs (Denoise, Bounce in Place) keep their audio files while they run.
//
//   $XDG_CACHE_HOME/Aestra/jobs/<pid>-<n>/       (fallback ~/.cache/Aestra/jobs; ~/Library/Caches and %LOCALAPPDATA%)
//
// Never the system temp folder: on Linux that is often tmpfs, which is RAM, and a bounce or a minutes-long clip written
// there fails exactly when memory is tight (measured by QA: "cannot write output file: /tmp/..."). Each job gets its
// own private folder, removed when the job object goes away; folders a crashed run left behind are swept at startup.

#include <chrono>
#include <filesystem>
#include <string>

namespace Aestra {

/// The folder all job folders live in (not created).
std::filesystem::path jobScratchRoot();

/// Remove job folders older than @p maxAge (default one day). Returns how many were removed. Never throws.
size_t sweepStaleJobDirectories(std::chrono::seconds maxAge = std::chrono::hours(24),
                                const std::filesystem::path& root = {});

/// A private job folder, deleted with this object.
class JobDirectory {
public:
    JobDirectory() = default;
    ~JobDirectory();
    JobDirectory(const JobDirectory&) = delete;
    JobDirectory& operator=(const JobDirectory&) = delete;

    /// Make a fresh folder under @p root (default jobScratchRoot()), mode 0700. False when it cannot be made.
    bool create(const std::filesystem::path& root = {});

    const std::filesystem::path& path() const { return m_path; }
    bool valid() const { return !m_path.empty(); }

private:
    std::filesystem::path m_path;
};

} // namespace Aestra

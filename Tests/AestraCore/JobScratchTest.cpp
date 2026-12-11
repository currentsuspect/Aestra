// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// JobScratch: job files live under the disk cache folder (never the system temp folder, often tmpfs), each job gets a
// private folder that goes with its object, and stale folders are swept.

#include "JobScratch.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;
using namespace Aestra;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "PASS: " : "FAIL: ") << what << "\n";
    if (!ok)
        ++g_failures;
}
} // namespace

int main() {
#ifdef _WIN32
    std::cout << "SKIP\n";
    return 0;
#else
    const fs::path base = fs::temp_directory_path() / ("aestra-jobscratch-test-" + std::to_string(::getpid()));
    fs::remove_all(base);
    fs::create_directories(base);
    setenv("XDG_CACHE_HOME", (base / "cache").c_str(), 1);
    setenv("TMPDIR", "/nonexistent-tmpfs", 1);

    check(jobScratchRoot() == base / "cache" / "Aestra" / "jobs", "the root is $XDG_CACHE_HOME/Aestra/jobs");
    fs::path made;
    {
        JobDirectory a, b;
        check(a.create() && b.create(), "two jobs get folders");
        check(a.path() != b.path() && a.path().parent_path() == jobScratchRoot(), "...different ones, under the root");
        check(a.path().filename().string().find(std::to_string(::getpid()) + "-") == 0, "named <pid>-<n>");
        struct stat st{};
        ::stat(a.path().c_str(), &st);
        check((st.st_mode & 0777) == 0700, "private (0700)");
        std::ofstream(a.path() / "x.wav") << "x";
        made = a.path();
        check(fs::exists(made / "x.wav"), "files can be written");
    }
    check(!fs::exists(made), "the folder and its files go with the object");

    // Sweep: an old folder goes, a fresh one stays, a stray file is left alone.
    fs::create_directories(jobScratchRoot() / "111-0");
    fs::create_directories(jobScratchRoot() / "222-0");
    std::ofstream(jobScratchRoot() / "note.txt") << "keep";
    fs::last_write_time(jobScratchRoot() / "111-0", fs::file_time_type::clock::now() - std::chrono::hours(30));
    check(sweepStaleJobDirectories() == 1, "one stale folder swept");
    check(!fs::exists(jobScratchRoot() / "111-0") && fs::exists(jobScratchRoot() / "222-0"),
          "the day-old one is gone, the fresh one stays");
    check(fs::exists(jobScratchRoot() / "note.txt"), "files that are not job folders are never touched");
    check(sweepStaleJobDirectories(std::chrono::hours(24), base / "nothing-here") == 0, "a missing root is fine");

    fs::remove_all(base);
    std::cout << (g_failures == 0 ? "ALL PASSED\n" : "FAILED\n");
    return g_failures == 0 ? 0 : 1;
#endif
}

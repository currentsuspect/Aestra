// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "JobScratch.h"

#include <atomic>
#include <cstdlib>

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace Aestra {

namespace fs = std::filesystem;

fs::path jobScratchRoot() {
    fs::path base;
#ifdef _WIN32
    if (const char* local = std::getenv("LOCALAPPDATA"); local && *local)
        base = local;
#else
    if (const char* xdg = std::getenv("XDG_CACHE_HOME"); xdg && *xdg) {
        base = xdg;
    } else if (const char* home = std::getenv("HOME"); home && *home) {
#ifdef __APPLE__
        base = fs::path(home) / "Library" / "Caches";
#else
        base = fs::path(home) / ".cache";
#endif
    }
#endif
    if (base.empty()) {
        std::error_code ec;
        base = fs::temp_directory_path(ec); // no home at all: the only place left
    }
    return base / "Aestra" / "jobs";
}

size_t sweepStaleJobDirectories(std::chrono::seconds maxAge, const fs::path& rootIn) {
    size_t removed = 0;
    try {
        const fs::path root = rootIn.empty() ? jobScratchRoot() : rootIn;
        std::error_code ec;
        if (!fs::is_directory(root, ec))
            return 0;
        const auto now = fs::file_time_type::clock::now();
        for (const auto& entry : fs::directory_iterator(root, ec)) {
            std::error_code e2;
            if (!entry.is_directory(e2))
                continue;
            const auto written = fs::last_write_time(entry.path(), e2);
            if (e2 || now - written < maxAge)
                continue;
            fs::remove_all(entry.path(), e2);
            if (!e2)
                ++removed;
        }
    } catch (...) {}
    return removed;
}

JobDirectory::~JobDirectory() {
    if (!m_path.empty()) {
        std::error_code ec;
        fs::remove_all(m_path, ec);
    }
}

bool JobDirectory::create(const fs::path& rootIn) {
    static std::atomic<unsigned> counter{0};
    const fs::path root = rootIn.empty() ? jobScratchRoot() : rootIn;
    std::error_code ec;
    fs::create_directories(root, ec);
    if (ec)
        return false;
#ifndef _WIN32
    const long pid = static_cast<long>(::getpid());
#else
    const long pid = 0;
#endif
    const fs::path dir = root / (std::to_string(pid) + "-" + std::to_string(counter.fetch_add(1)));
    fs::remove_all(dir, ec);
    if (!fs::create_directory(dir, ec))
        return false;
#ifndef _WIN32
    ::chmod(dir.c_str(), 0700); // the clip is the owner's recording
#endif
    m_path = dir;
    return true;
}

} // namespace Aestra

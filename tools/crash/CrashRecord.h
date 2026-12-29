// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The small text file a crash leaves beside the run's log, and how to read it back. Written by a dying process (or by
// AestraCrashHelper on Windows), so it is lines of plain text and any part of it may be missing.
//
//   aestra-crash 1
//   version: 0.9.0-beta.2.2         the Aestra that crashed; the one that reads this may be newer
//   reason: SIGSEGV
//   message: vector::_M_range_check
//   frame: Aestra.exe+0x1a2b3        a place in a program file (Windows, already worked out)
//   address: 0x55d0c1a2b3f0          a place in memory (Linux): `map:` lines say which file was there
//   map: 55d0c0000000-55d0c0400000 r--p 00000000 08:02 1234 /opt/aestra/Aestra
//
// Only file names leave the computer: folders can have the user's name in them.
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <istream>
#include <map>
#include <string>
#include <vector>

namespace Aestra {

struct CrashRecord {
    bool valid = false;
    std::string version, reason, message;
    std::vector<std::string> frames; ///< "Aestra+0x1a2b3", innermost first
};

namespace CrashText {

inline std::string fileName(const std::string& path) {
    const size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

inline std::string place(const std::string& file, uint64_t offset) {
    char hex[32];
    std::snprintf(hex, sizeof(hex), "+0x%llx", static_cast<unsigned long long>(offset));
    return fileName(file) + hex;
}

} // namespace CrashText

inline CrashRecord readCrashRecord(std::istream& in) {
    struct Mapping { uint64_t start, end; std::string path; };
    CrashRecord record;
    std::vector<uint64_t> addresses;
    std::vector<Mapping> mappings;
    std::map<std::string, uint64_t> bases; // where each file starts in memory
    std::string line;
    if (!std::getline(in, line) || line.rfind("aestra-crash 1", 0) != 0) return record;
    record.valid = true;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t colon = line.find(": ");
        if (colon == std::string::npos) continue;
        const std::string name = line.substr(0, colon), value = line.substr(colon + 2);
        if (name == "version") record.version = value;
        else if (name == "reason") record.reason = value;
        else if (name == "message") record.message = value;
        else if (name == "frame") record.frames.push_back(CrashText::fileName(value));
        else if (name == "address") addresses.push_back(std::strtoull(value.c_str(), nullptr, 16));
        else if (name == "map") {
            unsigned long long start = 0, end = 0, offset = 0;
            int pathAt = 0;
            if (std::sscanf(value.c_str(), "%llx-%llx %*s %llx %*s %*s %n", &start, &end, &offset, &pathAt) != 3 || pathAt <= 0) continue;
            const std::string path = value.substr(static_cast<size_t>(pathAt));
            if (path.empty()) continue;
            mappings.push_back({start, end, path});
            if (offset == 0) bases.emplace(path, start);
        }
    }
    for (const uint64_t address : addresses) {
        std::string found = "unknown";
        for (const Mapping& m : mappings) {
            if (address < m.start || address >= m.end) continue;
            const auto base = bases.find(m.path);
            found = CrashText::place(m.path, address - (base == bases.end() ? m.start : base->second));
            break;
        }
        record.frames.push_back(found);
    }
    return record;
}

/// The first place in Aestra's own program, which says more than the C library's abort(); else the first place at all.
inline std::string whereItCrashed(const CrashRecord& record) {
    for (const std::string& frame : record.frames)
        if (frame.rfind("Aestra", 0) == 0) return frame;
    return record.frames.empty() ? std::string() : record.frames.front();
}

} // namespace Aestra

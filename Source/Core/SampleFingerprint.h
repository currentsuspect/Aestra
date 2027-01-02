// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// A quick fingerprint of a sample file, so a project can tell when the file behind a clip was replaced since it was
// saved (#264). The project stores a path; before this, a different sound saved under the same name loaded silently
// as the song's audio.
//
// Version 1: SHA-256 over a tag, the version, the file size, and the file's first and last 64 KiB, each range
// preceded by its offset and length. A file of 128 KiB or less is hashed whole. Reading 128 KiB per sample keeps
// opening and saving fast with hundreds of samples on a low-end laptop, where reading every sample in full would not.
//
// What it guarantees, and what it does not: a different file, a file of another size, or any change to its first or
// last 64 KiB is caught. An edit in the middle of a larger file that keeps its size and both ends is NOT caught. That
// is the trade-off chosen for speed (owner decision on #264, 2026-12-31); SampleFingerprintTest pins it.
//
// A file that cannot be read is never "the same": check() answers Unreadable, and the loader reports it as changed.

#include "Models/ClipSource.h"
#include "Sha256.h"

#include "../../AestraCore/include/AestraJSON.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_set>
#include <vector>

namespace Aestra {
namespace SampleFingerprint {

constexpr uint32_t kVersion = 1;
constexpr uint64_t kEdgeBytes = 64 * 1024;

struct Read {
    bool ok = false;
    Audio::ClipContentFingerprint fingerprint;
};

namespace detail {
inline void putU64(Albums::Sha256& sha, uint64_t v) {
    unsigned char b[8];
    for (int i = 0; i < 8; ++i)
        b[i] = static_cast<unsigned char>(v >> (8 * i)); // little-endian, so the input is the same on every platform
    sha.update(b, sizeof(b));
}

inline bool hashRange(std::ifstream& in, Albums::Sha256& sha, uint64_t offset, uint64_t length) {
    putU64(sha, offset);
    putU64(sha, length);
    in.seekg(static_cast<std::streamoff>(offset));
    std::array<char, 16384> buf{};
    while (length > 0) {
        const auto want = static_cast<std::streamsize>(std::min<uint64_t>(length, buf.size()));
        in.read(buf.data(), want);
        if (in.gcount() != want)
            return false; // a short read is a failure, never a smaller fingerprint
        sha.update(reinterpret_cast<const unsigned char*>(buf.data()), static_cast<size_t>(want));
        length -= static_cast<uint64_t>(want);
    }
    return true;
}
} // namespace detail

/// The version 1 fingerprint of @p file, or ok == false when it cannot be read whole where it needs to be.
inline Read ofFile(const std::filesystem::path& file) {
    Read out;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(file, ec) || ec)
        return out;
    const uint64_t size = std::filesystem::file_size(file, ec);
    if (ec)
        return out;
    std::ifstream in(file, std::ios::binary);
    if (!in)
        return out;
    Albums::Sha256 sha;
    static const char kTag[] = "AestraSampleFingerprint";
    sha.update(reinterpret_cast<const unsigned char*>(kTag), sizeof(kTag)); // the terminating zero included
    detail::putU64(sha, kVersion);
    detail::putU64(sha, size);
    const bool whole = size <= 2 * kEdgeBytes;
    if (whole ? !detail::hashRange(in, sha, 0, size)
              : !(detail::hashRange(in, sha, 0, kEdgeBytes) && detail::hashRange(in, sha, size - kEdgeBytes, kEdgeBytes)))
        return out;
    out.ok = true;
    out.fingerprint.version = kVersion;
    out.fingerprint.sizeBytes = size;
    out.fingerprint.sha256 = sha.hex();
    return out;
}

enum class Check {
    Same,       ///< the file matches what the project recorded
    Changed,    ///< another size or another hash
    Unreadable, ///< it exists but could not be read where the fingerprint looks: never taken as the same
    Unchecked,  ///< nothing recorded, or a version from a newer Aestra this one cannot compute
};

/// What a load reports: a file that no longer matches, or that could not be read to tell.
inline bool isDifferent(Check c) { return c == Check::Changed || c == Check::Unreadable; }

inline Check check(const Audio::ClipContentFingerprint& recorded, const std::filesystem::path& file) {
    if (recorded.version != kVersion)
        return Check::Unchecked;
    const Read now = ofFile(file);
    if (!now.ok)
        return Check::Unreadable;
    return now.fingerprint.sizeBytes == recorded.sizeBytes && now.fingerprint.sha256 == recorded.sha256 ? Check::Same
                                                                                                        : Check::Changed;
}

/// The "fingerprint" object a source carries in a project file. An unknown version is written back exactly as read.
inline JSON toJson(const Audio::ClipContentFingerprint& fp) {
    if (!fp.unknownJson.empty())
        return JSON::parse(fp.unknownJson);
    JSON o = JSON::object();
    o.set("version", JSON(static_cast<double>(fp.version)));
    o.set("size", JSON(static_cast<double>(fp.sizeBytes))); // exact as a double up to 2^53 bytes (8 PiB)
    o.set("sha256", JSON(fp.sha256));
    return o;
}

/// Reads a "fingerprint" object. A malformed one reads as nothing recorded; one from a newer version is kept whole.
inline Audio::ClipContentFingerprint fromJson(const JSON& o) {
    Audio::ClipContentFingerprint fp;
    if (!o.isObject() || !o.has("version") || !o["version"].isNumber())
        return fp;
    const double version = o["version"].asNumber();
    if (version != static_cast<double>(kVersion)) {
        if (version > static_cast<double>(kVersion))
            fp.unknownJson = o.toString();
        return fp;
    }
    if (!o.has("size") || !o["size"].isNumber() || !o.has("sha256") || !o["sha256"].isString())
        return fp;
    const double size = o["size"].asNumber();
    const std::string hash = o["sha256"].asString();
    const bool hex = hash.size() == 64 && hash.find_first_not_of("0123456789abcdef") == std::string::npos;
    if (!(size >= 0.0 && size <= 9007199254740992.0) || size != static_cast<double>(static_cast<uint64_t>(size)) || !hex)
        return fp;
    fp.version = kVersion;
    fp.sizeBytes = static_cast<uint64_t>(size);
    fp.sha256 = hash;
    return fp;
}

/// What a save writes for @p source: the recorded fingerprint, or, for a source with none (a sample added since the
/// project was opened, or just relinked), one read now from its file. That one is recorded on @p source too, so a later
/// save writes the same and a file replaced while the song is open is not quietly accepted. Empty when there is
/// neither, and the save then writes none.
inline Audio::ClipContentFingerprint forSave(Audio::ClipSource& source) {
    if (!source.getRecordedFingerprint().empty())
        return source.getRecordedFingerprint();
    const std::filesystem::path path(source.getFilePath());
    if (path.is_absolute()) // a relative path is the project's to resolve; a load records those
        if (const Read now = ofFile(path); now.ok) {
            source.setRecordedFingerprint(now.fingerprint);
            return now.fingerprint;
        }
    return {};
}

/// The sources whose fingerprint one load took from the file itself, because their entry carried none.
using LoadBaselines = std::unordered_set<const Audio::ClipSource*>;

/// On load: records what the file says on @p source and answers whether the file still matches it. A source saved
/// without a fingerprint (an older project) records the file as it is now, so its next save carries one.
///
/// A project file can list one source twice (a hand edit or a merge). A saved fingerprint from any of its entries is
/// what the file is judged against, whatever their order: it replaces one that an earlier entry took from the file in
/// this load (@p baselines), and otherwise the first saved one wins. Each source is judged once.
inline Check restore(const JSON& sourceJson, Audio::ClipSource& source, const std::filesystem::path& file,
                     LoadBaselines& baselines) {
    Audio::ClipContentFingerprint recorded = sourceJson.has("fingerprint") ? fromJson(sourceJson["fingerprint"])
                                                                         : Audio::ClipContentFingerprint{};
    if (!source.getRecordedFingerprint().empty()) {
        if (recorded.empty() || baselines.erase(&source) == 0)
            return Check::Unchecked; // an earlier entry already recorded what was saved and judged the file
    }
    std::error_code ec;
    if (!std::filesystem::is_regular_file(file, ec)) { // missing: the loader says so; keep the record for its return
        source.setRecordedFingerprint(std::move(recorded));
        return Check::Unchecked;
    }
    if (recorded.empty()) {
        if (const Read now = ofFile(file); now.ok) {
            source.setRecordedFingerprint(now.fingerprint);
            baselines.insert(&source);
        }
        return Check::Unchecked;
    }
    const Check result = check(recorded, file);
    source.setRecordedFingerprint(std::move(recorded)); // kept as saved, matched or not: a changed file is not accepted
    return result;
}

/// Whether a relink to the file read as @p picked may go ahead without asking: it is the file the project was saved
/// with, or there is nothing this build can compare it to. Any other file waits for the user's "Use anyway" (#264).
inline bool relinkMatches(const Audio::ClipContentFingerprint& recorded, const Read& picked) {
    if (recorded.version != kVersion)
        return true; // nothing recorded, or a newer kind of fingerprint this build cannot compute
    return picked.ok && picked.fingerprint.sizeBytes == recorded.sizeBytes && picked.fingerprint.sha256 == recorded.sha256;
}

/// What a source records once relinked: the file it now plays, which either matched or the user took knowingly. If
/// that file could not be read, nothing: the old record was for another file, and the next save records this one.
inline Audio::ClipContentFingerprint afterRelink(const Read& picked) {
    return picked.ok ? picked.fingerprint : Audio::ClipContentFingerprint{};
}

/// One entry per changed file, sorted, and none for a file that is missing (or failed to decode): missing says more.
inline void settle(std::vector<std::string>& changed, const std::vector<std::string>& missing) {
    std::sort(changed.begin(), changed.end());
    changed.erase(std::unique(changed.begin(), changed.end()), changed.end());
    changed.erase(std::remove_if(changed.begin(), changed.end(),
                                 [&missing](const std::string& p) {
                                     return std::find(missing.begin(), missing.end(), p) != missing.end();
                                 }),
                  changed.end());
}

} // namespace SampleFingerprint
} // namespace Aestra

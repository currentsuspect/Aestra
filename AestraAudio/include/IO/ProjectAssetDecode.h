// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// Decoding a project's audio files before (or while) the project loads. Opening a project used to decode
// every source one after another on the UI thread, and that was nearly all of the load time (an 18-file
// project: ~2.4 s of ~2.4 s). decodeProjectAssets() decodes them in parallel on worker threads and packs
// 16/24-bit audio there too (AudioBufferData::tryCompact), so the main thread only attaches finished
// buffers. It is pure work on files: no project state is touched, so the app can run it on a background
// thread while the UI keeps drawing, and ProjectSerializer::load runs it for whatever is still left.

#include "Models/ClipSource.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Aestra {
namespace Audio {

/// One decoded file, with the file's size and write time at the moment it was read.
struct DecodedProjectAsset {
    std::shared_ptr<AudioBufferData> buffer;
    uintmax_t fileSize{0};
    std::filesystem::file_time_type writeTime{};
};

/// Decoded files keyed by the path they were read from (as given to decodeProjectAssets).
class DecodedProjectAssets {
public:
    void put(const std::string& path, DecodedProjectAsset asset) { m_assets[path] = std::move(asset); }
    /// The decoded file, only if the file on disk still has the size and write time it had when decoded.
    const DecodedProjectAsset* findFresh(const std::string& path) const;
    /// The decoded file as it was read, whatever the file on disk holds now.
    const DecodedProjectAsset* find(const std::string& path) const {
        const auto it = m_assets.find(path);
        return it != m_assets.end() && it->second.buffer ? &it->second : nullptr;
    }
    size_t size() const { return m_assets.size(); }

private:
    std::unordered_map<std::string, DecodedProjectAsset> m_assets;
};

/// Shared with the thread that shows progress. Byte counts move the bar evenly when file sizes differ.
struct ProjectAssetDecodeProgress {
    std::atomic<size_t> filesTotal{0};
    std::atomic<size_t> filesDone{0};
    std::atomic<uintmax_t> bytesTotal{0};
    std::atomic<uintmax_t> bytesDone{0};
    std::atomic<bool> cancel{false}; ///< Set to stop before the next file; files already done are kept.

    /// 0..1, by bytes when known, else by files.
    float fraction() const;
};

/// Decode @p paths (duplicates are decoded once) with up to @p maxWorkers threads (0: one per core, at
/// most 8). A file that fails to decode is simply absent from the result. Mono and stereo buffers come
/// back compacted when that is lossless and compaction is on (clipSourceCompactionEnabled()).
DecodedProjectAssets decodeProjectAssets(const std::vector<std::string>& paths,
                                         ProjectAssetDecodeProgress* progress = nullptr, unsigned maxWorkers = 0);

} // namespace Audio
} // namespace Aestra

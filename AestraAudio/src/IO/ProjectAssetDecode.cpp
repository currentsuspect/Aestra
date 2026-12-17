// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.

#include "IO/ProjectAssetDecode.h"

#include "IO/MiniAudioDecoder.h"

#include <algorithm>
#include <mutex>
#include <system_error>
#include <thread>

#if defined(_WIN32)
#include <objbase.h>
#endif

namespace Aestra {
namespace Audio {

namespace {
struct FileStamp {
    bool ok{false};
    uintmax_t size{0};
    std::filesystem::file_time_type writeTime{};
};

FileStamp stampOf(const std::string& path) {
    FileStamp stamp;
    std::error_code ec;
    stamp.size = std::filesystem::file_size(path, ec);
    if (ec)
        return stamp;
    stamp.writeTime = std::filesystem::last_write_time(path, ec);
    stamp.ok = !ec;
    return stamp;
}

std::shared_ptr<AudioBufferData> decodeOne(const std::string& path) {
    std::vector<float> samples;
    uint32_t sampleRate = 0;
    uint32_t numChannels = 0;
    if (!decodeAudioFile(path, samples, sampleRate, numChannels, nullptr))
        return nullptr;
    auto buffer = std::make_shared<AudioBufferData>();
    buffer->interleavedData = std::move(samples);
    buffer->sampleRate = sampleRate;
    buffer->numChannels = numChannels == 0 ? 1 : numChannels; // a file reporting 0 channels plays as mono
    buffer->numFrames = buffer->interleavedData.size() / buffer->numChannels;
    if (buffer->numChannels <= 2 && clipSourceCompactionEnabled())
        buffer->tryCompact(); // not published yet, so packing it here is safe; setBuffer then finds it done
    return buffer;
}
} // namespace

const DecodedProjectAsset* DecodedProjectAssets::findFresh(const std::string& path) const {
    const auto it = m_assets.find(path);
    if (it == m_assets.end() || !it->second.buffer)
        return nullptr;
    const FileStamp now = stampOf(path);
    if (!now.ok || now.size != it->second.fileSize || now.writeTime != it->second.writeTime)
        return nullptr; // changed (or gone) since it was decoded: the loader decodes it again
    return &it->second;
}

float ProjectAssetDecodeProgress::fraction() const {
    const uintmax_t bytes = bytesTotal.load();
    if (bytes > 0)
        return static_cast<float>(std::min<double>(1.0, static_cast<double>(bytesDone.load()) / bytes));
    const size_t files = filesTotal.load();
    return files > 0 ? std::min(1.0f, static_cast<float>(filesDone.load()) / static_cast<float>(files)) : 0.0f;
}

DecodedProjectAssets decodeProjectAssets(const std::vector<std::string>& paths, ProjectAssetDecodeProgress* progress,
                                         unsigned maxWorkers) {
    std::vector<std::string> unique = paths;
    std::sort(unique.begin(), unique.end());
    unique.erase(std::unique(unique.begin(), unique.end()), unique.end());

    std::vector<FileStamp> stamps(unique.size());
    uintmax_t totalBytes = 0;
    for (size_t i = 0; i < unique.size(); ++i) {
        stamps[i] = stampOf(unique[i]);
        totalBytes += stamps[i].size;
    }
    if (progress) {
        progress->filesTotal = unique.size();
        progress->bytesTotal = totalBytes;
    }

    DecodedProjectAssets result;
    if (unique.empty())
        return result;

    // Largest first, so one long file does not start last and keep the others waiting.
    std::vector<size_t> order(unique.size());
    for (size_t i = 0; i < order.size(); ++i)
        order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return stamps[a].size > stamps[b].size; });

    unsigned workers = maxWorkers != 0 ? maxWorkers : std::max(1u, std::thread::hardware_concurrency());
    workers = std::min<unsigned>({workers, 8u, static_cast<unsigned>(unique.size())});

    std::atomic<size_t> next{0};
    std::mutex resultMutex;
    const auto work = [&]() {
#if defined(_WIN32)
        // AAC/M4A go through Media Foundation, which wants COM on the decoding thread. Undo only an
        // initialization this call made; a thread already in another apartment (the UI thread) keeps it.
        const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        struct ComScope {
            bool owned;
            ~ComScope() {
                if (owned)
                    CoUninitialize();
            }
        } comScope{SUCCEEDED(comResult)};
#endif
        for (;;) {
            if (progress && progress->cancel.load())
                return;
            const size_t slot = next.fetch_add(1);
            if (slot >= order.size())
                return;
            const size_t i = order[slot];
            // Nothing may leave a worker thread: a file that throws is left out, and the load reports it missing.
            try {
                auto buffer = decodeOne(unique[i]);
                if (buffer && stamps[i].ok) {
                    std::lock_guard<std::mutex> lock(resultMutex);
                    result.put(unique[i], DecodedProjectAsset{std::move(buffer), stamps[i].size, stamps[i].writeTime});
                }
            } catch (...) {
            }
            if (progress) {
                progress->bytesDone += stamps[i].size;
                ++progress->filesDone;
            }
        }
    };

    std::vector<std::thread> pool;
    pool.reserve(workers);
    for (unsigned w = 1; w < workers; ++w) {
        try {
            pool.emplace_back(work);
        } catch (...) {
            break; // no more threads to be had: the ones already running, and this one, share the work
        }
    }
    work(); // the calling thread is one of the workers
    for (auto& t : pool)
        t.join();
    return result;
}

} // namespace Audio
} // namespace Aestra

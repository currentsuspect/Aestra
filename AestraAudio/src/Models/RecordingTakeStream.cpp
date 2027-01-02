// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "Models/RecordingTakeStream.h"

#include "AestraFile.h"
#include "AestraLog.h"

#include <algorithm>
#include <array>
#include <vector>
#include <cmath>
#include <cstring>
#include <filesystem>

namespace Aestra::Audio {

namespace {

// Mono or stereo 32-bit float WAV with the plain 44-byte header: the data chunk starts at
// a fixed offset, so the two size fields can be rewritten in place each drain.
constexpr size_t kHeaderBytes = 44;
constexpr std::streamoff kRiffSizeOffset = 4;
constexpr std::streamoff kDataSizeOffset = 40;
constexpr uint16_t kFormatIeeeFloat = 3;
constexpr uint16_t kBitsPerSample = 32;
constexpr uint16_t blockAlign(uint32_t channels) {
    return static_cast<uint16_t>(channels * (kBitsPerSample / 8));
}
// A WAV's size fields are 32-bit; past this the take stays in memory only.
constexpr uint64_t kMaxDataBytes = 0xFFFFFFFFull - kHeaderBytes;
constexpr auto kSyncInterval = std::chrono::seconds(1);

void putU16(std::array<char, kHeaderBytes>& h, size_t at, uint16_t v) {
    std::memcpy(h.data() + at, &v, 2);
}
void putU32(std::array<char, kHeaderBytes>& h, size_t at, uint32_t v) {
    std::memcpy(h.data() + at, &v, 4);
}

std::array<char, kHeaderBytes> makeHeader(uint32_t sampleRate, uint32_t channels, uint32_t dataBytes) {
    std::array<char, kHeaderBytes> h{};
    std::memcpy(h.data(), "RIFF", 4);
    putU32(h, 4, static_cast<uint32_t>(36u + dataBytes));
    std::memcpy(h.data() + 8, "WAVEfmt ", 8);
    putU32(h, 16, 16);
    putU16(h, 20, kFormatIeeeFloat);
    putU16(h, 22, static_cast<uint16_t>(channels));
    putU32(h, 24, sampleRate);
    putU32(h, 28, sampleRate * blockAlign(channels));
    putU16(h, 32, blockAlign(channels));
    putU16(h, 34, kBitsPerSample);
    std::memcpy(h.data() + 36, "data", 4);
    putU32(h, 40, dataBytes);
    return h;
}

} // namespace

RecordingTakeStream::RecordingTakeStream(std::string partialPath, uint32_t sampleRate, uint32_t channels,
                                         uint64_t longestFrames)
    : m_partialPath(std::move(partialPath)), m_sampleRate(std::max<uint32_t>(1, sampleRate)),
      m_channels(std::clamp<uint32_t>(channels, 1, 2)), m_longestFrames(longestFrames) {
    openFile();
}

RecordingTakeStream::~RecordingTakeStream() {
    if (m_file.is_open()) {
        // Left on disk on purpose: a take that was never committed is exactly
        // what recovery is for. discardPartialFile() is the only delete.
        m_file.flush();
        m_file.close();
    }
}

void RecordingTakeStream::openFile() {
    if (m_partialPath.empty()) {
        return;
    }
    std::error_code ec;
    const std::filesystem::path path(m_partialPath);
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    m_file.open(m_partialPath, std::ios::binary | std::ios::trunc);
    if (!m_file.is_open()) {
        Log::warning("[Recording] Cannot open in-progress take file; this take is held in memory only: " +
                     m_partialPath);
        return;
    }
    const auto header = makeHeader(m_sampleRate, m_channels, 0);
    m_file.write(header.data(), static_cast<std::streamsize>(header.size()));
    m_fileHealthy = static_cast<bool>(m_file);
    m_lastSync = std::chrono::steady_clock::now();
}

void RecordingTakeStream::drain(const std::atomic<float>* ring, size_t capacity,
                                const std::atomic<uint64_t>& published) {
    if (!ring || capacity == 0) {
        return;
    }
    const uint64_t written = published.load(std::memory_order_acquire);
    const uint64_t end = std::min(written, m_longestFrames); // the take is full there, whoever is late to stop it
    if (end <= m_drainedFrames) {
        return;
    }

    const size_t before = m_samples.size();
    uint64_t from = m_drainedFrames;
    // Frames older than one ring length have already been overwritten.
    if (written - from > capacity) {
        const uint64_t lost = std::min(end, written - capacity) - from;
        m_samples.resize(m_samples.size() + lost * m_channels, 0.0f);
        m_lostFrames += lost;
        from += lost;
    }
    for (uint64_t f = from; f < end; ++f) {
        for (uint32_t c = 0; c < m_channels; ++c)
            m_samples.push_back(ring[(f % capacity) * m_channels + c].load(std::memory_order_relaxed));
    }

    // The audio thread kept writing while we copied. Anything it has wrapped
    // past since may have been torn mid-copy: silence it rather than keep a
    // mix of two moments.
    const uint64_t after = published.load(std::memory_order_acquire);
    if (after > capacity && after - capacity > from) {
        const uint64_t tornEnd = std::min(end, after - capacity);
        const size_t first = before + static_cast<size_t>(from - m_drainedFrames) * m_channels;
        const size_t count = static_cast<size_t>(tornEnd - from);
        std::fill_n(m_samples.begin() + static_cast<std::ptrdiff_t>(first), count * m_channels, 0.0f);
        m_lostFrames += count;
    }
    m_drainedFrames = end;
    appendToFile(m_samples.data() + before, m_samples.size() - before);
}

void RecordingTakeStream::appendToFile(const float* data, size_t count) {
    if (!partialFileHealthy() || count == 0) {
        return;
    }
    if (static_cast<uint64_t>(m_samples.size()) * sizeof(float) > kMaxDataBytes) {
        Log::warning("[Recording] Take passed the WAV size limit; the rest stays in memory only: " + m_partialPath);
        m_fileHealthy = false;
        return;
    }
    m_file.seekp(0, std::ios::end);
    m_file.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(count * sizeof(float)));
    rewriteHeader();
    m_file.flush();
    if (!m_file) {
        Log::warning("[Recording] Writing the in-progress take failed; it is held in memory only: " + m_partialPath);
        m_fileHealthy = false;
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    if (now - m_lastSync >= kSyncInterval) {
        if (!Aestra::syncOfstream(m_file, m_partialPath)) {
            Log::warning("[Recording] Syncing the in-progress take failed: " + m_partialPath);
        }
        m_lastSync = now;
    }
}

void RecordingTakeStream::rewriteHeader() {
    const auto dataBytes = static_cast<uint32_t>(m_samples.size() * sizeof(float));
    const uint32_t riffBytes = 36u + dataBytes;
    m_file.seekp(kRiffSizeOffset);
    m_file.write(reinterpret_cast<const char*>(&riffBytes), sizeof(riffBytes));
    m_file.seekp(kDataSizeOffset);
    m_file.write(reinterpret_cast<const char*>(&dataBytes), sizeof(dataBytes));
    m_file.seekp(0, std::ios::end);
}

void RecordingTakeStream::discardPartialFile() {
    if (m_file.is_open()) {
        m_file.close();
    }
    m_fileHealthy = false;
    if (!m_partialPath.empty()) {
        std::error_code ec;
        std::filesystem::remove(m_partialPath, ec);
    }
}

namespace {

/// The fields of a partial take's header that decide whether its payload can be read as we wrote it.
struct PartialHeader {
    uint32_t sampleRate = 0;
    uint32_t channels = 0;
    uint32_t dataBytes = 0;
};

uint16_t u16At(const std::array<char, kHeaderBytes>& h, size_t at) {
    uint16_t v = 0;
    std::memcpy(&v, h.data() + at, 2);
    return v;
}

/// Reads and VALIDATES the header. A WAV with the same chunk tags but another sample format is not one of ours:
/// reading a PCM16 payload four bytes at a time as float would turn a truncated recording into a waveform
/// of noise, and a frame count that means nothing. The truncation case still passes — the field is declared
/// size, not the bytes that made it to disk.
bool parsePartialHeader(const std::string& path, PartialHeader& out) {
    std::ifstream in(path, std::ios::binary);
    std::array<char, kHeaderBytes> h{};
    if (!in.read(h.data(), static_cast<std::streamsize>(h.size()))) return false;
    if (std::memcmp(h.data(), "RIFF", 4) != 0 || std::memcmp(h.data() + 8, "WAVEfmt ", 8) != 0 ||
        std::memcmp(h.data() + 36, "data", 4) != 0) {
        return false;
    }
    out.channels = u16At(h, 22);
    if (u16At(h, 20) != kFormatIeeeFloat || out.channels < 1 || out.channels > 2 || u16At(h, 34) != kBitsPerSample ||
        u16At(h, 32) != blockAlign(out.channels)) {
        return false;
    }
    std::memcpy(&out.sampleRate, h.data() + 24, 4);
    std::memcpy(&out.dataBytes, h.data() + 40, 4);
    return out.sampleRate > 0;
}

} // namespace

int64_t RecordingTakeStream::readPartialFrameCount(const std::string& path) {
    PartialHeader header;
    if (!parsePartialHeader(path, header)) return -1;
    return static_cast<int64_t>(header.dataBytes / blockAlign(header.channels));
}

uint32_t RecordingTakeStream::readPartialChannels(const std::string& path) {
    PartialHeader header;
    return parsePartialHeader(path, header) ? header.channels : 0;
}

uint32_t RecordingTakeStream::readPartialSampleRate(const std::string& path) {
    PartialHeader header;
    return parsePartialHeader(path, header) ? header.sampleRate : 0;
}

std::vector<float> RecordingTakeStream::readPartialPeaks(const std::string& path, size_t bins) {
    // Bins are cut over samples, not frames: a stereo take keeps both sides of each moment in the same bin.
    const int64_t total = readPartialFrameCount(path) * readPartialChannels(path);
    if (total <= 0 || bins == 0)
        return {};
    std::ifstream in(path, std::ios::binary);
    if (!in.seekg(static_cast<std::streamoff>(kHeaderBytes)))
        return {};
    std::vector<float> peaks(bins, 0.0f);
    std::vector<float> chunk(16384);
    int64_t done = 0;
    while (done < total && in) {
        const size_t want = static_cast<size_t>(std::min<int64_t>(static_cast<int64_t>(chunk.size()), total - done));
        in.read(reinterpret_cast<char*>(chunk.data()), static_cast<std::streamsize>(want * sizeof(float)));
        const size_t got = static_cast<size_t>(in.gcount()) / sizeof(float);
        for (size_t i = 0; i < got; ++i) {
            const size_t bin = static_cast<size_t>((done + static_cast<int64_t>(i)) * static_cast<int64_t>(bins) / total);
            const float v = std::fabs(chunk[i]);
            if (bin < bins && std::isfinite(v) && v > peaks[bin]) peaks[bin] = std::min(1.0f, v);
        }
        if (got == 0) break;  // the header claimed more than was written (a crash mid-block): keep what is there
        done += static_cast<int64_t>(got);
    }
    return peaks;
}

} // namespace Aestra::Audio

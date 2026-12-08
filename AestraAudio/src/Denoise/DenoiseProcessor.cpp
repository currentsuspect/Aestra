// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "Denoise/DenoiseProcessor.h"

#include "AestraLog.h"
#include "ChildProcess.h"
#include "DSP/SampleRateConverter.h"
#include "IO/MiniAudioDecoder.h"
#include "Models/ClipRenderService.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <locale>
#include <sstream>
#include <vector>

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace Aestra {
namespace Audio {

namespace fs = std::filesystem;

namespace {

bool isExecutableFile(const fs::path& p) {
    std::error_code ec;
    if (!fs::is_regular_file(p, ec))
        return false;
#ifndef _WIN32
    return ::access(p.c_str(), X_OK) == 0;
#else
    return true;
#endif
}

DenoiseOutcome fail(std::string why) {
    DenoiseOutcome o;
    o.error = std::move(why);
    return o;
}

// A private folder for the helper's input and output; removed on every exit path.
struct TempDir {
    fs::path path;
    ~TempDir() {
        if (!path.empty()) {
            std::error_code ec;
            fs::remove_all(path, ec);
        }
    }
    bool create() {
        static std::atomic<unsigned> counter{0};
        std::error_code ec;
        const fs::path base = fs::temp_directory_path(ec);
        if (ec)
            return false;
#ifndef _WIN32
        const long pid = static_cast<long>(::getpid());
#else
        const long pid = 0;
#endif
        path = base / ("aestra-denoise-" + std::to_string(pid) + "-" + std::to_string(counter.fetch_add(1)));
        fs::remove_all(path, ec);
        if (!fs::create_directories(path, ec))
            return false;
#ifndef _WIN32
        ::chmod(path.c_str(), 0700); // the clip is the owner's recording
#endif
        return true;
    }
};

std::string attenuationText(float db) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::clamp(std::isfinite(db) ? db : kDefaultDenoiseAttenuationDb, 0.0f, 100.0f);
    return out.str();
}

} // namespace

std::vector<float> resampleInterleaved(const std::vector<float>& in, uint32_t channels, uint32_t srcRate,
                                       uint32_t dstRate) {
    if (channels == 0 || srcRate == 0 || dstRate == 0)
        return {};
    if (srcRate == dstRate)
        return in;
    const uint64_t inFrames = in.size() / channels;
    const uint64_t outFrames =
        static_cast<uint64_t>(std::llround(static_cast<double>(inFrames) * dstRate / static_cast<double>(srcRate)));
    SampleRateConverter converter;
    converter.configure(srcRate, dstRate, channels, SRCQuality::Sinc64);
    const uint32_t latency = converter.getLatency();

    // The input, then enough silence to push the last real frame through the filter.
    const uint64_t flushIn =
        static_cast<uint64_t>(std::ceil(static_cast<double>(latency + 8u) * srcRate / dstRate)) + 8u;
    std::vector<float> padded(in);
    padded.resize(static_cast<size_t>((inFrames + flushIn) * channels), 0.0f);

    std::vector<float> produced;
    produced.reserve(static_cast<size_t>((outFrames + latency + flushIn + 64u) * channels));
    constexpr uint32_t kChunk = 4096;
    std::vector<float> chunkOut(static_cast<size_t>((kChunk * 2u + 64u) * channels) +
                                static_cast<size_t>(kChunk) * channels * dstRate / srcRate);
    const uint32_t outCap = static_cast<uint32_t>(chunkOut.size() / channels);
    const uint64_t totalIn = inFrames + flushIn;
    for (uint64_t at = 0; at < totalIn; at += kChunk) {
        const uint32_t n = static_cast<uint32_t>(std::min<uint64_t>(kChunk, totalIn - at));
        const uint32_t wrote = converter.process(padded.data() + at * channels, n, chunkOut.data(), outCap);
        produced.insert(produced.end(), chunkOut.begin(), chunkOut.begin() + static_cast<size_t>(wrote) * channels);
    }

    // Measured (DenoiseTest): this converter's output is already time-aligned with its input (getLatency() describes
    // its filter length, not a delay), so frame 0 stays frame 0 and only the length needs fixing.
    std::vector<float> out(static_cast<size_t>(outFrames * channels), 0.0f);
    const size_t avail = std::min(out.size(), produced.size());
    std::copy(produced.begin(), produced.begin() + static_cast<std::ptrdiff_t>(avail), out.begin());
    return out;
}

std::string denoiseHelperStoragePath() {
    fs::path base;
#ifdef _WIN32
    if (const char* local = std::getenv("LOCALAPPDATA"); local && *local)
        base = local;
    const char* leaf = "deep-filter-0.5.6.exe";
#else
    if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg) {
        base = xdg;
    } else if (const char* home = std::getenv("HOME"); home && *home) {
#ifdef __APPLE__
        base = fs::path(home) / "Library" / "Application Support";
#else
        base = fs::path(home) / ".local" / "share";
#endif
    }
    const char* leaf = "deep-filter-0.5.6";
#endif
    if (base.empty())
        return {};
    return (base / "Aestra" / "tools" / leaf).string();
}

std::string denoiseInstalledHelperPath() {
    if (const char* env = std::getenv("AESTRA_DEEPFILTER_PATH"); env && *env)
        return isExecutableFile(env) ? std::string(env) : std::string();
    const std::string stored = denoiseHelperStoragePath();
    return !stored.empty() && isExecutableFile(stored) ? stored : std::string();
}

double estimateDenoiseSeconds(double audioSeconds) {
    return 0.4 + 0.025 * std::max(0.0, audioSeconds);
}

DenoiseOutcome denoiseBuffer(const AudioBufferData& region, const DenoiseOptions& options) {
    if (!region.isValid() || region.numFrames == 0)
        return fail("There is no audio in this clip to clean up.");
    if (region.numChannels > 8)
        return fail("Denoise handles clips of up to 8 channels.");
    if (!ChildProcess::supported())
        return fail("Denoise is not available on this system yet.");
    if (options.helperPath.empty() || !isExecutableFile(options.helperPath))
        return fail("Denoise's helper is not installed.");

    // 1. Region -> 48 kHz float.
    const uint32_t channels = region.numChannels;
    std::vector<float> samples(static_cast<size_t>(region.numFrames) * channels);
    region.copyFloats(0, samples.size(), samples.data());
    std::vector<float> at48 = resampleInterleaved(samples, channels, region.sampleRate, kDenoiseModelRate);
    if (at48.empty())
        return fail("Denoise could not prepare this clip.");

    TempDir dir;
    if (!dir.create())
        return fail("Denoise could not make a temporary folder.");
    const fs::path inFile = dir.path / "in.wav";
    const fs::path outDir = dir.path / "out";
    std::error_code ec;
    fs::create_directories(outDir, ec);

    AudioBufferData wavData;
    wavData.sampleRate = kDenoiseModelRate;
    wavData.numChannels = channels;
    wavData.numFrames = at48.size() / channels;
    wavData.interleavedData = std::move(at48);
    if (!ClipRenderService::writeFloatWav(inFile.string(), wavData))
        return fail("Denoise could not write its working file (is the disk full?).");
    const uint64_t modelFrames = wavData.numFrames;
    wavData.interleavedData.clear();
    wavData.interleavedData.shrink_to_fit();

    // 2. Run the helper.
    ChildProcessRun run;
    run.argv = {options.helperPath, "-D",           "-a", attenuationText(options.attenuationDb), "-o",
                outDir.string(),    inFile.string()};
    run.timeout = options.timeout;
    run.stop = options.stop;
    const ChildProcessResult ran = runChildProcess(run);
    if (ran.stopped)
        return fail("Denoise was stopped.");
    if (!ran.started)
        return fail("Denoise could not start its helper.");
    if (ran.timedOut)
        return fail("Denoise took too long and was stopped.");
    if (!ran.ok()) {
        std::string tail =
            ran.stderrText.size() > 400 ? ran.stderrText.substr(ran.stderrText.size() - 400) : ran.stderrText;
        Log::warning("[Denoise] helper failed (exit " + std::to_string(ran.exitStatus) + ", signal " +
                     std::to_string(ran.signal) + "): " + tail);
        return fail("Denoise could not clean this clip.");
    }

    // 3. Read the result (the helper names it after the input).
    const fs::path outFile = outDir / "in.wav";
    std::vector<float> cleaned;
    uint32_t cleanedRate = 0;
    uint32_t cleanedChannels = 0;
    if (!decodeAudioFile(outFile.string(), cleaned, cleanedRate, cleanedChannels) || cleaned.empty())
        return fail("Denoise finished but its result could not be read.");
    // The decoder hands mono files back as two identical channels: take one.
    if (channels == 1 && cleanedChannels == 2) {
        std::vector<float> mono(cleaned.size() / 2);
        for (size_t i = 0; i < mono.size(); ++i)
            mono[i] = cleaned[i * 2];
        cleaned = std::move(mono);
        cleanedChannels = 1;
    }
    if (cleanedChannels != channels || cleanedRate != kDenoiseModelRate)
        return fail("Denoise finished with audio in an unexpected format.");

    // 4. -D shortens the tail by the model delay: pad (or trim) to the length that went in.
    cleaned.resize(static_cast<size_t>(modelFrames) * channels, 0.0f);

    // 5. Back to the clip's rate, and exactly the clip's length.
    std::vector<float> back = resampleInterleaved(cleaned, channels, kDenoiseModelRate, region.sampleRate);
    back.resize(static_cast<size_t>(region.numFrames) * channels, 0.0f);
    for (float& v : back)
        if (!std::isfinite(v))
            v = 0.0f;

    auto result = std::make_shared<AudioBufferData>();
    result->sampleRate = region.sampleRate;
    result->numChannels = channels;
    result->numFrames = region.numFrames;
    result->interleavedData = std::move(back);

    DenoiseOutcome ok;
    ok.ok = true;
    ok.buffer = std::move(result);
    return ok;
}

} // namespace Audio
} // namespace Aestra

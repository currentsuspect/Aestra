// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "Denoise/DenoiseProcessor.h"

#include "AestraLog.h"
#include "ChildProcess.h"
#include "DSP/SampleRateConverter.h"
#include "IO/MiniAudioDecoder.h"
#include "JobScratch.h"
#include "Models/ClipRenderService.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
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

std::chrono::milliseconds denoiseTimeoutFor(double audioSeconds) {
    return std::chrono::milliseconds(static_cast<long long>((60.0 + 6.0 * std::max(0.0, audioSeconds)) * 1000.0));
}

namespace {

struct Chunk {
    uint64_t coreStart = 0, coreEnd = 0; ///< the part of the clip this chunk is responsible for
    uint64_t start = 0, end = 0;         ///< what was actually written (core plus overlap each side)
};

std::vector<Chunk> planChunks(uint64_t frames, double chunkSeconds, double overlapSeconds) {
    const uint64_t chunkFrames = static_cast<uint64_t>(std::max(0.0, chunkSeconds) * kDenoiseModelRate);
    const uint64_t overlap = static_cast<uint64_t>(std::max(0.0, overlapSeconds) * kDenoiseModelRate);
    std::vector<Chunk> chunks;
    if (chunkFrames == 0 || frames <= chunkFrames + chunkFrames / 2) {
        chunks.push_back({0, frames, 0, frames});
        return chunks;
    }
    const uint64_t count = std::max<uint64_t>(1, frames / chunkFrames);
    const uint64_t core = (frames + count - 1) / count;
    for (uint64_t k = 0; k < count; ++k) {
        Chunk c;
        c.coreStart = k * core;
        c.coreEnd = std::min(frames, (k + 1) * core);
        if (c.coreStart >= c.coreEnd)
            break;
        c.start = c.coreStart > overlap ? c.coreStart - overlap : 0;
        c.end = std::min(frames, c.coreEnd + overlap);
        chunks.push_back(c);
    }
    return chunks;
}

// Gains for the crossfade, t in [0,1). The two denoised copies of the same audio are highly correlated, so the gains
// sum to 1 (equal gain): equal-POWER gains would lift a correlated pair by up to 3 dB in the middle of every seam.
// DenoiseTest measures both.
float fadeIn(float t) {
    return t;
}

} // namespace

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
    samples = {};
    if (at48.empty())
        return fail("Denoise could not prepare this clip.");
    const uint64_t modelFrames = at48.size() / channels;

    // 2. Numbered chunk files in a private job folder on disk.
    JobDirectory job;
    if (!job.create(options.scratchRoot.empty() ? fs::path() : fs::path(options.scratchRoot)))
        return fail("Denoise could not make a working folder.");
    const fs::path inDir = job.path() / "in";
    const fs::path outDir = job.path() / "out";
    std::error_code ec;
    fs::create_directories(inDir, ec);
    fs::create_directories(outDir, ec);

    const std::vector<Chunk> chunks = planChunks(modelFrames, options.chunkSeconds, options.overlapSeconds);
    std::vector<std::string> names;
    std::vector<uint64_t> expectedBytes;
    for (size_t k = 0; k < chunks.size(); ++k) {
        char name[32];
        std::snprintf(name, sizeof(name), "chunk%03zu.wav", k);
        names.push_back(name);
        AudioBufferData wav;
        wav.sampleRate = kDenoiseModelRate;
        wav.numChannels = channels;
        wav.numFrames = chunks[k].end - chunks[k].start;
        wav.interleavedData.assign(at48.begin() + static_cast<std::ptrdiff_t>(chunks[k].start * channels),
                                   at48.begin() + static_cast<std::ptrdiff_t>(chunks[k].end * channels));
        if (!ClipRenderService::writeFloatWav((inDir / name).string(), wav))
            return fail("Denoise could not write its working files (is the disk full?).");
        // 16-bit WAV, 44-byte header, -D drops the model delay from the end.
        expectedBytes.push_back(44 + (wav.numFrames > 1440 ? (wav.numFrames - 1440) : 0) * channels * 2);
    }
    // The 48 kHz copy is only needed as the thing to cut chunks from; the result is rebuilt from the helper's output.
    at48 = {};

    // 3. One helper run over every chunk (the model loads once), at low priority; progress from the files it finishes.
    ChildProcessRun run;
    run.argv = {options.helperPath, "-D", "-a", attenuationText(options.attenuationDb), "-o", outDir.string()};
    for (const auto& n : names)
        run.argv.push_back((inDir / n).string());
    run.timeout = options.timeout.count() > 0
                      ? options.timeout
                      : denoiseTimeoutFor(static_cast<double>(region.numFrames) / region.sampleRate);
    run.stop = options.stop;
    run.niceness = options.niceness;
    float lastReported = -1.0f;
    const auto finishedChunks = [&]() {
        size_t finished = 0;
        for (size_t k = 0; k < names.size(); ++k) {
            std::error_code e;
            const fs::path out = outDir / names[k];
            const bool laterStarted = k + 1 < names.size() && fs::exists(outDir / names[k + 1], e);
            if (laterStarted || (fs::exists(out, e) && fs::file_size(out, e) >= expectedBytes[k]))
                ++finished;
        }
        return finished;
    };
    const auto report = [&](float f) {
        if (options.progress && f != lastReported) {
            lastReported = f;
            options.progress(f);
        }
    };
    if (options.progress) {
        report(0.0f);
        run.onTick = [&]() { report(static_cast<float>(finishedChunks()) / static_cast<float>(names.size())); };
    }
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
    report(1.0f);

    // 4. Read each result, pad the -D shortening, and join: chunk k is responsible for its core, and the join is a
    // crossfade centred on the seam, a quarter of the overlap either side (the outer quarters of an overlap sit next to
    // a chunk edge, where the model has the least context).
    const uint64_t half = static_cast<uint64_t>(std::max(0.0, options.overlapSeconds) * kDenoiseModelRate / 2.0);
    std::vector<float> joined(static_cast<size_t>(modelFrames) * channels, 0.0f);
    for (size_t k = 0; k < chunks.size(); ++k) {
        const Chunk& c = chunks[k];
        std::vector<float> cleaned;
        uint32_t cleanedRate = 0, cleanedChannels = 0;
        if (!decodeAudioFile((outDir / names[k]).string(), cleaned, cleanedRate, cleanedChannels) || cleaned.empty())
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
        cleaned.resize(static_cast<size_t>(c.end - c.start) * channels, 0.0f); // -D shortened the tail

        // The frames of this chunk that count, and the weight of each.
        const bool first = k == 0, last = k + 1 == chunks.size();
        const uint64_t from = first ? c.start : std::max(c.start, c.coreStart > half ? c.coreStart - half : 0);
        const uint64_t to = last ? c.end : std::min(c.end, c.coreEnd + half);
        for (uint64_t i = from; i < to; ++i) {
            float w = 1.0f;
            if (!first && i < c.coreStart + half)
                w *= fadeIn(static_cast<float>(i - (c.coreStart - half)) / static_cast<float>(2 * half));
            if (!last && i >= c.coreEnd - half)
                w *= fadeIn(1.0f - static_cast<float>(i - (c.coreEnd - half)) / static_cast<float>(2 * half));
            const size_t src = static_cast<size_t>(i - c.start) * channels;
            const size_t dst = static_cast<size_t>(i) * channels;
            for (uint32_t ch = 0; ch < channels; ++ch)
                joined[dst + ch] += cleaned[src + ch] * w;
        }
    }

    // 5. Back to the clip's rate, and exactly the clip's length.
    std::vector<float> back = resampleInterleaved(joined, channels, kDenoiseModelRate, region.sampleRate);
    joined = {};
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

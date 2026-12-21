// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// A version's bounce is heard when its play button is pressed, in every view, for its whole length.
//
// The Versions dock's play button used to hand the bounce to the Audition engine, which the audio callback only runs
// in the Audition view's exclusive mode: on the Timeline the button turned to pause and nothing came out. The bounce
// now plays on the shared preview voice, which the callback mixes in every view. A browser preview stops at 60
// seconds, so the bounce plays whole; and it decodes on the engine's worker, so a long bounce never holds up the
// screen while it loads.
//
// This drives the real chain the app uses: the bounce written by VersionBounce::writeWav16, started by
// VersionBounce::playForPreview (PreviewEngine::playWhole at the gain the app uses), and pulled block by block the
// way the audio callback pulls it.
#include "../../Source/Core/VersionBouncePreview.h"

#include "Playback/PreviewEngine.h"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {
int g_failures = 0;

void check(bool condition, const char* label) {
    if (!condition) {
        std::cerr << "FAIL: " << label << "\n";
        ++g_failures;
    }
}

float blockPeak(const std::vector<float>& block) {
    float peak = 0.0f;
    for (const float s : block) peak = std::max(peak, std::fabs(s));
    return peak;
}
} // namespace

int main() {
    const auto dir = fs::temp_directory_path() / "aestra-version-bounce-preview";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    const auto wav = (dir / "main.bounce.wav").string();

    // A 70-second stereo bounce at the rate the bounce renders (44.1 kHz): longer than the preview's 60-second cap.
    constexpr uint32_t kRate = 44100, kChannels = 2;
    constexpr double kSeconds = 70.0;
    std::vector<float> mix(static_cast<size_t>(kSeconds * kRate) * kChannels);
    for (size_t frame = 0; frame < mix.size() / kChannels; ++frame) {
        const float s = 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265358979 * 220.0 * frame / kRate));
        mix[frame * 2] = s;
        mix[frame * 2 + 1] = s;
    }
    if (!Aestra::VersionBounce::writeWav16(wav, mix, kChannels, kRate)) {
        std::cerr << "FAIL: could not write the bounce\n";
        return 1;
    }

    // Pull it the way the audio callback does, at the device rate.
    constexpr uint32_t kOutRate = 48000, kBlock = 512;
    Aestra::Audio::PreviewEngine engine;
    engine.setOutputSampleRate(kOutRate);
    check(Aestra::VersionBounce::playForPreview(engine, "") == Aestra::Audio::PreviewResult::Failed,
          "an empty path plays nothing");
    const auto started = Aestra::VersionBounce::playForPreview(engine, wav);
    check(started == Aestra::Audio::PreviewResult::Pending,
          "the bounce is handed to the decode worker, not read on the spot");
    check(engine.isPlaying(), "the preview voice reports it playing while it loads");
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (!engine.isBufferReady() && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    check(engine.isBufferReady(), "the worker finishes loading the bounce");
    check(std::fabs(engine.getDuration() - kSeconds) < 0.01, "it loads the whole bounce, not 60 seconds of it");

    std::vector<float> block(kBlock * kChannels);
    float firstSecondPeak = 0.0f, pastCapPeak = 0.0f;
    bool playingPastCap = false;
    const uint64_t totalBlocks = static_cast<uint64_t>(66.0 * kOutRate / kBlock);
    for (uint64_t b = 0; b < totalBlocks; ++b) {
        std::fill(block.begin(), block.end(), 0.0f);
        engine.processRealtime(block.data(), kBlock, kChannels);
        const double at = static_cast<double>(b * kBlock) / kOutRate;
        if (at < 1.0) firstSecondPeak = std::max(firstSecondPeak, blockPeak(block));
        if (at > 62.0) {
            pastCapPeak = std::max(pastCapPeak, blockPeak(block));
            playingPastCap = playingPastCap || engine.isPlaying();
        }
    }
    // 0.5 full scale at 0 dB, less the fade-in at the very start: well above silence.
    check(firstSecondPeak > 0.3f, "the bounce is heard from the start");
    check(pastCapPeak > 0.3f, "the bounce is still heard past the 60-second preview cap");
    check(playingPastCap, "the voice is still playing past the cap");

    fs::remove_all(dir, ec);
    if (g_failures > 0) {
        std::cerr << "VersionBouncePreviewTest: " << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "VersionBouncePreviewTest: all checks passed\n";
    return 0;
}

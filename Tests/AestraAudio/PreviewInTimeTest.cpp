// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// PreviewInTimeTest: a loop previewed beside a playing song comes in on the next bar and its hits land on the song's
// beats. Pulled block by block, with the song's position published first, the way the audio callback does it.
#include "../../Source/Core/VersionBouncePreview.h"

#include "Playback/PreviewEngine.h"
#include "Plugin/HostTransport.h"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using namespace Aestra::Audio;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "PASS: " : "FAIL: ") << what << std::endl;
    if (!ok) ++g_failures;
}
constexpr uint32_t kRate = 48000, kBlock = 512;

// Play for @p seconds of a song that starts @p startBeat in, and return the frames (song time) where a hit begins.
std::vector<double> hitBeats(const std::string& wav, double songBpm, double startBeat, double stretch, bool playing,
                             double seconds) {
    PreviewEngine preview;
    preview.setOutputSampleRate(kRate);
    preview.playInTime(wav, 0.0f, 30.0, stretch);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (!preview.isBufferReady() && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    const int64_t first = std::llround(startBeat * 60.0 / songBpm * kRate);
    std::vector<double> hits;
    std::vector<float> block(kBlock * 2);
    int64_t quietUntil = -1;
    for (int64_t at = 0; at < static_cast<int64_t>(seconds * kRate); at += kBlock) {
        HostTransportClock::publish(HostTransport::at(playing ? first + at : first, kRate, songBpm, 4, playing, false, 0, 0));
        std::fill(block.begin(), block.end(), 0.0f);
        preview.processRealtime(block.data(), kBlock, 2);
        for (uint32_t f = 0; f < kBlock; ++f)
            if (std::fabs(block[f * 2]) > 0.2f && at + f > quietUntil) {
                hits.push_back(static_cast<double>(first + at + f) / kRate * songBpm / 60.0);
                quietUntil = at + f + kRate / 5;
            }
    }
    HostTransportClock::reset();
    return hits;
}
} // namespace

int main() {
    const auto dir = fs::temp_directory_path() / "aestra-preview-in-time";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    const auto wav = (dir / "loop_100bpm.wav").string();
    // Eight beats at 100 BPM with a hit on each.
    const size_t beat = kRate * 6 / 10;
    std::vector<float> loop(beat * 8 * 2, 0.0f);
    for (size_t f = 0; f < loop.size() / 2; ++f) {
        const double in = static_cast<double>(f % beat);
        if (in < 2400)
            loop[f * 2] = loop[f * 2 + 1] =
                0.8f * static_cast<float>(std::exp(-in / 400.0) * std::cos(2.0 * 3.14159265358979 * 700.0 * in / kRate));
    }
    check(Aestra::VersionBounce::writeWav16(wav, loop, 2, kRate), "the loop is written");

    // The song is at 125 and 1.3 beats into its bar: the loop must wait for beat 4.
    const auto hits = hitBeats(wav, 125.0, 1.3, 1.25, true, 6.5);
    check(hits.size() == 8, "all eight hits are heard");
    double worst = 0.0;
    for (size_t i = 0; i < hits.size(); ++i) worst = std::max(worst, std::fabs(hits[i] - (4.0 + static_cast<double>(i))));
    std::cout << "  furthest hit is " << worst * 480.0 << " ms from its beat" << std::endl;
    check(!hits.empty() && worst * 480.0 < 8.0, "it comes in on the next bar and every hit is on the song's beat");

    const auto onBar = hitBeats(wav, 125.0, 8.0, 1.25, true, 1.0);
    check(!onBar.empty() && std::fabs(onBar.front() - 8.0) < 0.02, "started exactly on a bar, it does not wait another one");

    const auto stopped = hitBeats(wav, 125.0, 1.3, 1.25, false, 0.4);
    check(!stopped.empty() && std::fabs(stopped.front() - 1.3) < 0.02, "with the song stopped it starts at once");

    fs::remove_all(dir, ec);
    std::cout << (g_failures ? "PreviewInTimeTest FAILED" : "PreviewInTimeTest passed") << std::endl;
    return g_failures ? 1 : 0;
}

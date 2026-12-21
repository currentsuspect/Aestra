// A preview stopped while its file is still decoding makes no sound afterwards (PR #1604 review): the decode used
// to finish, publish its buffer and play its first 50 ms under the stop's fade, after the file picker had closed.
// The second part forces the tightest case: the stop lands after the decode's last check, just before it publishes.
// The cancelled decode also lets go of its buffer.
// The third stops the voice at the instant it becomes playable: a stop made while isBufferReady() still said no
// must leave no sound, and one made after it said yes may fade a voice that was already playable.
#include "Playback/PreviewEngine.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

void put32(std::ofstream& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.put(static_cast<char>((v >> (8 * i)) & 0xFF));
}
void put16(std::ofstream& out, uint16_t v) {
    out.put(static_cast<char>(v & 0xFF));
    out.put(static_cast<char>((v >> 8) & 0xFF));
}

// A loud 30-second stereo file: long enough that its decode is still running when stop() follows play().
bool writeLongWav(const fs::path& path) {
    constexpr uint32_t rate = 48000, frames = rate * 30;
    constexpr uint16_t channels = 2, bits = 16;
    const uint32_t dataSize = frames * channels * (bits / 8);
    std::ofstream wav(path, std::ios::binary);
    wav.write("RIFF", 4);
    put32(wav, 4 + 24 + 8 + dataSize);
    wav.write("WAVEfmt ", 8);
    put32(wav, 16);
    put16(wav, 1);
    put16(wav, channels);
    put32(wav, rate);
    put32(wav, rate * channels * (bits / 8));
    put16(wav, channels * (bits / 8));
    put16(wav, bits);
    wav.write("data", 4);
    put32(wav, dataSize);
    std::vector<char> block(static_cast<size_t>(dataSize));
    for (size_t i = 0; i + 1 < block.size(); i += 2) {
        block[i] = static_cast<char>(0x00);
        block[i + 1] = static_cast<char>(0x40);  // 0x4000: a quarter of full scale
    }
    wav.write(block.data(), static_cast<std::streamsize>(block.size()));
    return static_cast<bool>(wav);
}

} // namespace

int main() {
    const auto dir = fs::temp_directory_path() / "aestra-preview-stop-during-decode";
    std::error_code ec;
    fs::create_directories(dir, ec);
    const auto file = dir / "long.wav";
    if (!writeLongWav(file)) {
        std::cerr << "[FAIL] could not write the test file\n";
        return 1;
    }

    Aestra::Audio::PreviewEngine engine;
    engine.setOutputSampleRate(48000.0);
    bool tested = false;
    for (int attempt = 0; attempt < 5 && !tested; ++attempt) {
        engine.play(file.string(), 0.0f, 30.0);
        engine.stop();
        if (engine.isBufferReady()) {  // the decode beat the stop: that sound fades out, so try again
            std::vector<float> drain(512 * 2);
            for (int i = 0; i < 20; ++i) engine.process(drain.data(), 512);
            continue;
        }
        tested = true;

        // The dropped decode ends the voice by itself, with no audio callback needed to run a fade.
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (engine.isPlaying() && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        if (engine.isPlaying()) {
            std::cerr << "[FAIL] a preview stopped while decoding is still playing\n";
            return 1;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(200));  // time for a late decode to publish, if it could
        std::vector<float> out(512 * 2);
        float peak = 0.0f;
        for (int i = 0; i < 20; ++i) {
            std::fill(out.begin(), out.end(), 0.0f);
            engine.process(out.data(), 512);
            for (float s : out) peak = std::max(peak, std::fabs(s));
        }
        if (peak != 0.0f || engine.isBufferReady()) {
            std::cerr << "[FAIL] a preview stopped while decoding still made sound (peak " << peak << ")\n";
            return 1;
        }
    }

    // The tight race: the decode has passed its last generation check and is about to publish when the stop lands.
    {
        // Declared before the engine, so the engine's destructor joins the worker before these go away.
        std::atomic<bool> hookRan{false};
        std::atomic<bool> settled{false};
        Aestra::Audio::PreviewEngine raced;
        raced.setOutputSampleRate(48000.0);
        raced.setBeforePublishHookForTesting([&]() {
            hookRan = true;
            raced.stop();
        });
        raced.setAfterPublishAttemptHookForTesting([&](bool) { settled = true; });
        raced.play(file.string(), 0.0f, 30.0);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (!settled && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        if (!hookRan || !settled) {
            std::cerr << "[FAIL] the decode never reached its publish step\n";
            return 1;
        }
        std::vector<float> out(512 * 2);
        float peak = 0.0f;
        for (int i = 0; i < 20; ++i) {
            std::fill(out.begin(), out.end(), 0.0f);
            raced.process(out.data(), 512);
            for (float s : out) peak = std::max(peak, std::fabs(s));
        }
        if (raced.isPlaying() || raced.isBufferReady() || peak != 0.0f) {
            std::cerr << "[FAIL] a stop just before the decode published still let it play (peak " << peak << ")\n";
            return 1;
        }
        if (raced.activeVoiceHoldsBufferForTesting()) {
            std::cerr << "[FAIL] a decode the stop cancelled still holds its buffer\n";
            return 1;
        }
        raced.setBeforePublishHookForTesting({});
        raced.setAfterPublishAttemptHookForTesting({});
    }

    // The stop lands right after the decode settles the voice: it must see the sound as ready, or cancel it.
    {
        // Declared before the engine, so the engine's destructor joins the worker before these go away.
        std::atomic<bool> settled{false};
        std::atomic<bool> published{false};
        std::atomic<bool> readyAtStop{false};
        Aestra::Audio::PreviewEngine edge;
        edge.setOutputSampleRate(48000.0);
        edge.setAfterPublishAttemptHookForTesting([&](bool didPublish) {
            published = didPublish;
            readyAtStop = edge.isBufferReady();
            edge.stop();
            settled = true;
        });
        edge.play(file.string(), 0.0f, 30.0);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (!settled && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        if (!settled || !published) {
            std::cerr << "[FAIL] the decode never reached the point where its sound becomes playable\n";
            return 1;
        }
        std::vector<float> out(512 * 2);
        float peak = 0.0f;
        for (int i = 0; i < 20; ++i) {
            std::fill(out.begin(), out.end(), 0.0f);
            edge.process(out.data(), 512);
            for (float s : out) peak = std::max(peak, std::fabs(s));
        }
        if (!readyAtStop && peak != 0.0f) {
            std::cerr << "[FAIL] a stop made before the sound was ready still let it play (peak " << peak << ")\n";
            return 1;
        }
        if (!readyAtStop) {
            std::cerr << "[FAIL] the sound was not ready at the moment the decode settled it\n";
            return 1;
        }
        if (edge.isPlaying()) {
            std::cerr << "[FAIL] a stopped preview did not end after its fade\n";
            return 1;
        }
        edge.setAfterPublishAttemptHookForTesting({});
    }

    fs::remove_all(dir, ec);
    if (!tested) {
        std::cerr << "[FAIL] every decode finished before the stop; the case was never reached\n";
        return 1;
    }
    std::cout << "[PASS] PreviewStopDuringDecodeTest\n";
    return 0;
}

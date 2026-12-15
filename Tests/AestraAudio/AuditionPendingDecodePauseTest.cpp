// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// AuditionPendingDecodePauseTest — a pause issued while a track is still decoding must survive the decode.
//
// play() queues an async decode with startPlayback set. If another surface takes the preview voice (the
// PreviewOwnership takeover callback pauses Audition) before the decode finishes, the decode worker used to
// set m_isPlaying back to true on completion: Audition reported playing while the new owner held the preview.
// The decoded source and position are kept; only the pending start is cancelled.

#include "Playback/AuditionEngine.h"

#include <cassert>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>

namespace fs = std::filesystem;

namespace {

void writeUint32(std::ofstream& out, uint32_t value) {
    out.put(static_cast<char>(value & 0xFF));
    out.put(static_cast<char>((value >> 8) & 0xFF));
    out.put(static_cast<char>((value >> 16) & 0xFF));
    out.put(static_cast<char>((value >> 24) & 0xFF));
}

void writeUint16(std::ofstream& out, uint16_t value) {
    out.put(static_cast<char>(value & 0xFF));
    out.put(static_cast<char>((value >> 8) & 0xFF));
}

// A long file on purpose: decoding it takes tens of milliseconds, so a pause issued immediately after play()
// reliably lands while the decode is still pending (a 512-frame file could finish first and hide the bug).
bool writeLongWav(const fs::path& path) {
    std::ofstream wav(path, std::ios::binary);
    if (!wav)
        return false;
    constexpr uint32_t kFrames = 48000 * 20;
    constexpr uint16_t channels = 1;
    constexpr uint16_t bitsPerSample = 16;
    const uint32_t dataChunkSize = kFrames * channels * (bitsPerSample / 8);
    wav.write("RIFF", 4);
    writeUint32(wav, 4 + (8 + 16) + (8 + dataChunkSize));
    wav.write("WAVE", 4);
    wav.write("fmt ", 4);
    writeUint32(wav, 16);
    writeUint16(wav, 1);
    writeUint16(wav, channels);
    writeUint32(wav, 48000);
    writeUint32(wav, 48000 * channels * (bitsPerSample / 8));
    writeUint16(wav, channels * (bitsPerSample / 8));
    writeUint16(wav, bitsPerSample);
    wav.write("data", 4);
    writeUint32(wav, dataChunkSize);
    for (uint32_t i = 0; i < kFrames; ++i)
        writeUint16(wav, 4096);
    return static_cast<bool>(wav);
}

template <typename Predicate>
bool waitUntil(Predicate&& predicate) {
    for (int i = 0; i < 400; ++i) {
        if (predicate())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}

} // namespace

int main() {
    const fs::path path = fs::temp_directory_path() / "Aestra_audition_pending_decode_pause.wav";
    assert(writeLongWav(path));

    // Control: an undisturbed pending decode starts playback when it lands.
    {
        Aestra::Audio::AuditionEngine engine;
        engine.setSampleRate(48000.0);
        engine.addToQueue(path.string());
        engine.play();
        assert(waitUntil([&engine] { return engine.getCurrentSource() != nullptr; }));
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        if (!engine.isPlaying()) {
            std::cerr << "FAIL: undisturbed pending decode must start playback\n";
            return 1;
        }
        engine.pause();
    }

    // The bug: pause during the pending decode, as a preview takeover does.
    {
        Aestra::Audio::AuditionEngine engine;
        engine.setSampleRate(48000.0);
        engine.addToQueue(path.string());
        engine.play();
        engine.pause(); // lands while the decode is pending
        if (!waitUntil([&engine] { return engine.getCurrentSource() != nullptr; })) {
            std::cerr << "FAIL: decode never landed (source must be kept)\n";
            return 1;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100)); // completion callbacks have run by now
        if (engine.isPlaying()) {
            std::cerr << "FAIL: pending decode resumed playback after pause()\n";
            return 1;
        }
    }

    std::error_code ec;
    fs::remove(path, ec);
    std::cout << "AuditionPendingDecodePauseTest: PASS\n";
    return 0;
}

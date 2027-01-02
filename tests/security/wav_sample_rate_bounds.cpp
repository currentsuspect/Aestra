// © 2026 Aestra Studios — All Rights Reserved.
// A WAV header is untrusted input. A sample rate far above anything a card can
// produce (or one whose byteRate only matches after a 32-bit wrap) must be
// refused by the decoder rather than handed to callers that size buffers from
// sampleRate (time-stretch allocates a window and spectra proportional to it).

#include "IO/MiniAudioDecoder.h"

#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

using namespace Aestra::Audio;

namespace {

void put16(std::string& s, uint16_t v) {
    s.push_back(static_cast<char>(v & 0xFF));
    s.push_back(static_cast<char>((v >> 8) & 0xFF));
}

void put32(std::string& s, uint32_t v) {
    for (int i = 0; i < 4; ++i)
        s.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
}

std::string wavBytes(uint32_t sampleRate, uint16_t channels, uint16_t bits, uint32_t frames) {
    const uint16_t blockAlign = static_cast<uint16_t>(channels * (bits / 8));
    // The byteRate field is a uint32 on disk; a crafted header can let it wrap.
    const uint32_t byteRate = static_cast<uint32_t>(static_cast<uint64_t>(sampleRate) * blockAlign);
    const uint32_t dataSize = frames * blockAlign;
    std::string w;
    w += "RIFF";
    put32(w, 36u + dataSize);
    w += "WAVEfmt ";
    put32(w, 16);
    put16(w, 1); // PCM
    put16(w, channels);
    put32(w, sampleRate);
    put32(w, byteRate);
    put16(w, blockAlign);
    put16(w, bits);
    w += "data";
    put32(w, dataSize);
    w.append(static_cast<size_t>(dataSize), '\0');
    return w;
}

bool writeFile(const std::filesystem::path& path, const std::string& bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out)
        return false;
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    return static_cast<bool>(out);
}

bool expectRejected(const std::filesystem::path& path, const char* label) {
    std::vector<float> data;
    uint32_t rate = 0, channels = 0;
    if (decodeAudioFile(path.string(), data, rate, channels)) {
        std::cerr << "  [FAIL] " << label << " was accepted (rate=" << rate << ", channels=" << channels << ")\n";
        return false;
    }
    std::cout << "  [PASS] " << label << " rejected\n";
    return true;
}

bool expectPreviewRejected(const std::filesystem::path& path, const char* label) {
    std::vector<float> data;
    uint32_t rate = 0, channels = 0;
    if (decodeAudioPreview(path.string(), data, rate, channels, 2.0)) {
        std::cerr << "  [FAIL] preview " << label << " was accepted (rate=" << rate << ")\n";
        return false;
    }
    std::cout << "  [PASS] preview " << label << " rejected\n";
    return true;
}

bool expectAccepted(const std::filesystem::path& path, uint32_t wantRate, uint32_t wantChannels,
                    size_t wantSamples, const char* label) {
    std::vector<float> data;
    uint32_t rate = 0, channels = 0;
    if (!decodeAudioFile(path.string(), data, rate, channels)) {
        std::cerr << "  [FAIL] " << label << " was rejected\n";
        return false;
    }
    if (rate != wantRate || channels != wantChannels || data.size() != wantSamples) {
        std::cerr << "  [FAIL] " << label << " decoded rate=" << rate << " channels=" << channels
                  << " samples=" << data.size() << " (expected rate=" << wantRate << " channels=" << wantChannels
                  << " samples=" << wantSamples << ")\n";
        return false;
    }
    std::cout << "  [PASS] " << label << " decoded\n";
    return true;
}

} // namespace

int main() {
    std::cout << "=== WAV sample rate bounds ===\n";
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir =
        std::filesystem::temp_directory_path() / ("aestra_wav_sample_rate_bounds_" + std::to_string(stamp));
    std::filesystem::create_directories(dir);

    bool ok = true;

    // 0.4 GHz: byteRate fits in 32 bits without wrapping, so nothing but a cap rejects it.
    const auto huge = dir / "400mhz.wav";
    ok &= writeFile(huge, wavBytes(400000000u, 1, 16, 100));
    ok &= expectRejected(huge, "400 MHz PCM16 mono WAV");

    // 4 GHz, 16-bit mono: byteRate (8e9) wraps to 3705032704 and matches the wrapped expectation.
    const auto wrapped = dir / "4ghz.wav";
    ok &= writeFile(wrapped, wavBytes(4000000000u, 1, 16, 100));
    ok &= expectRejected(wrapped, "4 GHz PCM16 mono WAV with wrapped byteRate");

    // One Hz past the decoder cap.
    const auto pastCap = dir / "past_cap.wav";
    ok &= writeFile(pastCap, wavBytes(1536001u, 2, 16, 100));
    ok &= expectRejected(pastCap, "1536001 Hz WAV (past the cap)");

    // Preview decoding sizes its read from outputSampleRate too.
    ok &= expectPreviewRejected(huge, "400 MHz WAV");
    ok &= expectPreviewRejected(wrapped, "4 GHz WAV");

    // Positive controls: the cap boundary and an ordinary file still decode.
    const auto atCap = dir / "at_cap.wav";
    ok &= writeFile(atCap, wavBytes(1536000u, 2, 16, 100));
    ok &= expectAccepted(atCap, 1536000u, 2u, 200u, "1536000 Hz WAV (at the cap)");

    const auto normal = dir / "48k.wav";
    ok &= writeFile(normal, wavBytes(48000u, 2, 16, 100));
    ok &= expectAccepted(normal, 48000u, 2u, 200u, "48 kHz stereo PCM16 WAV");

    std::filesystem::remove_all(dir);
    if (!ok) {
        std::cerr << "FAILED\n";
        return 1;
    }
    std::cout << "PASSED\n";
    return 0;
}

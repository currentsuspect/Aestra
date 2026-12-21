// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// QA campaign finding QA-004 (Dec 2026): decodeAudioFile on a path whose last character is '.' (a file named
// "kick.", or the directory ".") reaches miniaudio's ma_path_extension (vendored 0.11.23), which steps past the
// string's terminating NUL and reads heap memory beyond the path. Found by MuseStateFuzzTest (add_clip
// --file "."); the same decoder runs for add_clip, load_sample and project asset loading.
//
// The out-of-bounds read is only visible under AddressSanitizer (the Sanitizers CI lane). In other builds this
// test still checks the functional contract: a valid WAV named "kick." decodes, and "." is refused.

#include "../Support/TestTempDirectory.h"
#include "IO/MiniAudioDecoder.h"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

void writeWav(const fs::path& p, int frames) {
    std::ofstream out(p, std::ios::binary);
    auto u32 = [&](uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
    out.write("RIFF", 4);
    u32(36u + static_cast<uint32_t>(frames) * 2u);
    out.write("WAVEfmt ", 8);
    u32(16);
    u16(1);
    u16(1);
    u32(48000);
    u32(96000);
    u16(2);
    u16(16);
    out.write("data", 4);
    u32(static_cast<uint32_t>(frames) * 2u);
    for (int i = 0; i < frames; ++i) {
        const auto s = static_cast<int16_t>(std::lround(8000.0 * std::sin(i * 0.0576)));
        u16(static_cast<uint16_t>(s));
    }
}

} // namespace

int main() {
    const Aestra::Tests::ScopedTempDirectory tmp{"QaTrailingDot"};
    const fs::path dotted = tmp.path() / "kick.";
    writeWav(dotted, 4800);
    int failures = 0;

    std::vector<float> data;
    uint32_t rate = 0, channels = 0;
    const bool decoded = Aestra::Audio::decodeAudioFile(dotted.string(), data, rate, channels);
    // decodeAudioFile always returns stereo (forceStereo), so the 4800 mono frames come back as 9600 samples.
    const bool decodedOk = decoded && channels == 2 && data.size() == 9600;
    std::cout << (decodedOk ? "  ok   " : "  FAIL ") << "a valid WAV named 'kick.' decodes (" << data.size()
              << " samples, " << channels << " channels)\n";
    failures += !decodedOk;

    data.clear();
    const bool dirDecoded = Aestra::Audio::decodeAudioFile((tmp.path() / ".").string(), data, rate, channels);
    std::cout << (!dirDecoded ? "  ok   " : "  FAIL ") << "the directory '.' is refused\n";
    failures += dirDecoded;

    std::cout << (failures ? "FAILED" : "PASSED") << "\n";
    return failures ? 1 : 0;
}

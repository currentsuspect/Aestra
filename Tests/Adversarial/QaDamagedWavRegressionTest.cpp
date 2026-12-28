// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// A 46-byte WAV claiming 65281 channels crashed the app (Dec 2026): the vendored decoder cleaned up after itself, and
// its caller then cleaned up the same decoder again. Any claim a header can make is read or refused, never fatal.

#include "IO/MiniAudioDecoder.h"
#include "../Support/TestTempDirectory.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

int main() {
    const Aestra::Tests::ScopedTempDirectory tmp{"QaDamagedWav"};
    int failures = 0;
    const auto check = [&](bool ok, const std::string& what) {
        std::cout << (ok ? "  ok   " : "  FAIL ") << what << "\n";
        failures += !ok;
    };
    // Every way in: by extension, by trial (a name that says nothing), and as another format's name.
    for (const char* name : {"take.wav", "take", "take.mp3"}) {
        for (const int channels : {1, 0, 255, 65281, 65535}) {
            const auto file = tmp.path() / name;
            {
                std::ofstream out(file, std::ios::binary | std::ios::trunc);
                const auto u32 = [&](uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
                const auto u16 = [&](uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
                out.write("RIFF", 4);
                u32(38);
                out.write("WAVEfmt ", 8);
                u32(16);
                u16(1);
                u16(static_cast<uint16_t>(channels));
                u32(48000);
                u32(96000);
                u16(2);
                u16(16);
                out.write("data", 4);
                u32(2);
                u16(0);
            }
            std::vector<float> data;
            uint32_t rate = 0, heard = 0;
            const bool decoded = Aestra::Audio::decodeAudioFile(file.string(), data, rate, heard);
            if (channels != 255) // unusual, and either answer is fine
                check(decoded == (channels == 1), std::string(name) + " claiming " + std::to_string(channels) + " channels");
        }
    }
    std::cout << (failures ? "FAILED" : "PASSED") << "\n";
    return failures ? 1 : 0;
}

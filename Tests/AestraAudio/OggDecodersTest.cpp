// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// OggDecodersTest — .ogg and .opus files were in the file browser but did not open on Linux. Each fixture is one second
// of A4 (440 Hz). It must open whole and in preview, and damaged copies must never crash or hang.

#include "IO/MiniAudioDecoder.h"
#include "IO/StreamingDecoder.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using namespace Aestra::Audio;

namespace {

int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok) ++g_failures;
}

struct Sound {
    bool ok = false;
    std::vector<float> data;
    uint32_t rate = 0, channels = 0;
    size_t frames() const { return channels ? data.size() / channels : 0; }
    double hz() const { // rising zero crossings of the left side
        size_t rises = 0;
        for (size_t i = 1; i < frames(); ++i) rises += data[(i - 1) * channels] < 0.0f && data[i * channels] >= 0.0f;
        return frames() ? static_cast<double>(rises) * rate / static_cast<double>(frames()) : 0.0;
    }
    float peak() const {
        float most = 0.0f;
        for (float s : data) most = std::max(most, std::abs(s));
        return most;
    }
};

Sound whole(const fs::path& path) {
    Sound s;
    s.ok = decodeAudioFile(path.string(), s.data, s.rate, s.channels);
    return s;
}

std::vector<char> bytesOf(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
void write(const fs::path& path, const std::vector<char>& bytes) {
    std::ofstream(path, std::ios::binary | std::ios::trunc).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

void testOpens(const fs::path& path, uint32_t rate) {
    const std::string name = path.filename().string();
    const Sound s = whole(path);
    check(s.ok && s.rate == rate && s.channels == 2, name + " opens, " + std::to_string(s.rate) + " Hz");
    check(std::abs(static_cast<double>(s.frames()) - rate) < rate * 0.02, name + " is one second long (" + std::to_string(s.frames()) + ")");
    check(std::abs(s.hz() - 440.0) < 5.0 && s.peak() > 0.3f && s.peak() <= 1.2f,
          name + " holds the note that went in (" + std::to_string(s.hz()) + " Hz, peak " + std::to_string(s.peak()) + ")");

    Sound p;
    p.ok = decodeAudioPreview(path.string(), p.data, p.rate, p.channels, 0.25);
    check(p.ok && p.channels == 2 && p.frames() > 0 && p.frames() <= rate / 3, name + " opens in preview");

    StreamingDecoder stream;
    const bool started = stream.start(path.string(), 0.2, 5.0);
    const auto give = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (started && stream.getState() != StreamingDecoder::State::Complete && stream.getState() != StreamingDecoder::State::Error &&
           std::chrono::steady_clock::now() < give)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    check(started && stream.getState() == StreamingDecoder::State::Complete, name + " streams to its end");
    stream.stop();
}

/// Gives every page its right checksum again: without this most damage is thrown away before the decoders see it.
void repairChecksums(std::vector<char>& b) {
    for (size_t at = 0; at + 27 < b.size(); ++at) {
        if (std::string(b.data() + at, 4) != "OggS") continue;
        size_t end = at + 27 + static_cast<unsigned char>(b[at + 26]);
        for (size_t lace = at + 27, last = end; lace < last && lace < b.size(); ++lace) end += static_cast<unsigned char>(b[lace]);
        if (end > b.size()) continue;
        std::fill_n(b.begin() + static_cast<std::ptrdiff_t>(at) + 22, 4, '\0');
        uint32_t crc = 0;
        for (size_t i = at; i < end; ++i) {
            crc ^= static_cast<uint32_t>(static_cast<unsigned char>(b[i])) << 24;
            for (int bit = 0; bit < 8; ++bit) crc = (crc << 1) ^ (crc & 0x80000000u ? 0x04c11db7u : 0u);
        }
        for (int i = 0; i < 4; ++i) b[at + 22 + static_cast<size_t>(i)] = static_cast<char>(crc >> (8 * i));
    }
}

void testDamage(const fs::path& path, const fs::path& scratch) {
    const std::vector<char> good = bytesOf(path);
    const fs::path bad = scratch / ("bad" + path.extension().string());
    std::mt19937 random(11);
    int opened = 0;
    for (int round = 0; round < 120; ++round) {
        std::vector<char> bytes = good;
        if (round % 3 == 0) bytes.resize(random() % good.size());
        for (int n = 0; n < 1 + round % 9 && !bytes.empty(); ++n) bytes[random() % bytes.size()] = static_cast<char>(random());
        if (round % 2) repairChecksums(bytes);
        write(bad, bytes);
        const Sound s = whole(bad);
        opened += s.ok;
        if (s.ok && (s.channels != 2 || s.rate == 0)) check(false, "a damaged file that opens has a shape");
    }
    check(true, path.filename().string() + ": 120 damaged copies, " + std::to_string(opened) + " still open, none crashes");
}

} // namespace

int main() {
    const fs::path fixtures = AESTRA_OGG_FIXTURES;
    const fs::path scratch = fs::temp_directory_path() / ("aestra-ogg-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(scratch);
    testOpens(fixtures / "stereo-44100.ogg", 44100);
    testOpens(fixtures / "mono.opus", 48000);
    testOpens(fixtures / "opus-inside.ogg", 48000); // Discord and WhatsApp name Opus files .ogg

    fs::copy_file(fixtures / "mono.opus", scratch / "LOUD.OPUS");
    check(whole(scratch / "LOUD.OPUS").ok, "the ending in capitals opens too");
    write(scratch / "empty.ogg", {});
    check(!whole(scratch / "empty.ogg").ok, "an empty file is refused");
    write(scratch / "words.ogg", {'n', 'o', 't', ' ', 'm', 'u', 's', 'i', 'c'});
    check(!whole(scratch / "words.ogg").ok, "a file that is not music is refused");
    testDamage(fixtures / "stereo-44100.ogg", scratch);
    testDamage(fixtures / "mono.opus", scratch);
    std::error_code ec;
    fs::remove_all(scratch, ec);
    return g_failures == 0 ? 0 : 1;
}

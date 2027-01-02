// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// RecordingStopMemoryTest — pressing Stop must not need several times the take in memory.
//
// Regression: Stop copied the whole take twice before it built the sound the clip plays, so an 87-minute take on
// one input, 1 GB while it recorded, needed 4.9 GB for a moment. A small laptop can run out there, with the
// performance over and the take not yet in the song.
//
// This binary replaces operator new to count the bytes it holds.

#include "../Support/TestTempDirectory.h"
#include "Core/InputSelection.h"
#include "Core/MixerChannel.h"
#include "Models/TrackManager.h"

#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <new>
#include <string>
#include <vector>

namespace {

std::atomic<size_t> g_held{0};
std::atomic<size_t> g_most{0};
constexpr size_t kSizeRoom = alignof(std::max_align_t) > sizeof(size_t) ? alignof(std::max_align_t) : sizeof(size_t);

} // namespace

void* operator new(std::size_t size) {
    void* block = std::malloc(size + kSizeRoom);
    if (!block)
        throw std::bad_alloc();
    *static_cast<size_t*>(block) = size;
    const size_t held = g_held.fetch_add(size) + size;
    size_t most = g_most.load();
    while (held > most && !g_most.compare_exchange_weak(most, held)) {}
    return static_cast<char*>(block) + kSizeRoom;
}
void* operator new[](std::size_t size) {
    return ::operator new(size);
}

void operator delete(void* p) noexcept {
    if (!p)
        return;
    void* block = static_cast<char*>(p) - kSizeRoom;
    g_held.fetch_sub(*static_cast<size_t*>(block));
    std::free(block);
}
void operator delete[](void* p) noexcept {
    ::operator delete(p);
}
void operator delete(void* p, std::size_t) noexcept {
    ::operator delete(p);
}
void operator delete[](void* p, std::size_t) noexcept {
    ::operator delete(p);
}

using namespace Aestra::Audio;

namespace {

constexpr uint32_t kRate = 48000;
constexpr uint32_t kFrames = 30 * kRate;
int g_failures = 0;

void check(bool condition, const std::string& label) {
    std::cout << (condition ? "  PASS: " : "  FAIL: ") << label << "\n";
    if (!condition)
        ++g_failures;
}

/** What input @p side hears at @p frame. A 24-bit interface gives whole steps of 1/2^23; others give any value. */
float heard(uint32_t frame, int side, bool is24Bit) {
    const double v = 0.4 * std::sin(0.0576 * (side + 1) * frame);
    return static_cast<float>(is24Bit ? std::floor(v * 8388608.0) / 8388608.0 : v);
}

/** Record a take, press Stop, and hold what Stop needed against @p limit (in sizes of the take itself). */
void stopATake(const std::string& name, int input, bool is24Bit, double limit, const std::string& folder) {
    std::cout << name << "\n";
    auto tm = std::make_shared<TrackManager>();
    tm->setOutputSampleRate(kRate);
    tm->setInputChannelCount(2);
    tm->setRecordingProjectPath(folder);
    const PlaylistLaneID lane = tm->getPlaylistModel().createLane(name);
    MixerChannel* channel = tm->addChannel(name);
    channel->setInputChannelIndex(input);
    tm->setTrackArmed(tm->createTrack(lane, name, channel->getChannelId()), true);
    tm->record();
    tm->onTransportStateApplied(true, 0, kRate);

    constexpr uint32_t kBlock = kRate / 2;
    std::vector<float> block(static_cast<size_t>(kBlock) * 2);
    for (uint32_t from = 0; from < kFrames; from += kBlock) {
        for (uint32_t i = 0; i < kBlock; ++i) {
            block[i * 2] = heard(from + i, 0, is24Bit);
            block[i * 2 + 1] = heard(from + i, 1, is24Bit);
        }
        tm->processInput(block.data(), kBlock);
        tm->drainRecordingCaptures();
    }

    const bool stereo = InputSelection::isStereoPair(input);
    const double takeBytes = static_cast<double>(kFrames) * (stereo ? 2 : 1) * sizeof(float);
    const size_t before = g_held.load();
    g_most.store(before);
    tm->record(); // Stop
    const double needed = static_cast<double>(g_most.load() - before) / takeBytes;
    check(needed <= limit,
          "Stop needed " + std::to_string(needed) + " times the take on top of it, at most " + std::to_string(limit));

    std::shared_ptr<const AudioBufferData> sound;
    for (const ClipSourceID id : tm->getSourceManager().getAllSourceIDs())
        if (const auto* source = tm->getSourceManager().getSource(id))
            sound = source->getSharedBuffer();
    check(sound && sound->numFrames == kFrames && sound->numChannels == 2, "the take is in the song at full length");
    if (!sound)
        return;
    check(sound->isCompact() == is24Bit, is24Bit ? "24-bit input is kept as 24-bit" : "other input is kept as float");
    bool same = true;
    for (uint32_t f = 0; f < kFrames && same; ++f)
        same = sound->sampleAt(f * 2ull) == heard(f, 0, is24Bit) &&
               sound->sampleAt(f * 2ull + 1) == heard(f, stereo ? 1 : 0, is24Bit);
    check(same, "every sample is what was played, on its own side");
}

} // namespace

int main() {
    const auto folder = Aestra::Tests::makeUniqueTempDirectory("recording_stop_memory");
    // One input becomes two sides, so the clip's sound is twice the take; a pair is the clip's sound already.
    // Packing 24-bit sound needs another three quarters of it, once the take's own memory is gone.
    stopATake("One input", 0, false, 2.1, folder.string());
    stopATake("One input, 24-bit", 0, true, 2.6, folder.string());
    const int pair = InputSelection::stereoPair(0);
    stopATake("A stereo pair", pair, false, 0.1, folder.string());
    stopATake("A stereo pair, 24-bit", pair, true, 0.85, folder.string());
    std::error_code ec;
    std::filesystem::remove_all(folder, ec);
    std::cout << (g_failures ? "FAILED\n" : "PASSED\n");
    return g_failures ? 1 : 0;
}

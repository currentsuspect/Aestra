// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "../Core/InputSelection.h"
#include "RecordingTakeStream.h"

#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace Aestra::Audio {

/** One armed track's take while it records: a ring the audio thread writes and the take stream carries to disk.
 *  Sizes and positions count frames; a stereo take keeps two samples a frame, left then right. */
struct RecordingCapture {
    std::unique_ptr<std::atomic<float>[]> samples;
    size_t capacity{0};
    uint32_t channels{1};
    std::atomic<size_t> headIndex{0};
    std::atomic<size_t> size{0};
    std::atomic<double> startBeat{0.0};
    std::atomic<uint64_t> totalCapturedFrames{0};
    std::atomic<bool> hasStarted{false};
    int inputIndex{InputSelection::kNone};
    uint64_t trackId{0};
    /** Off the audio thread: carries the take to memory and a .partial file as it records. */
    std::unique_ptr<RecordingTakeStream> stream;

    /** Control thread, before the take starts. */
    void allocate(int selection, size_t frames) {
        inputIndex = selection;
        channels = InputSelection::isStereoPair(selection) ? 2 : 1;
        samples = std::make_unique<std::atomic<float>[]>(frames * channels);
        capacity = frames;
    }

    /** Audio thread. Adds frames [@p from, @p to) of an interleaved hardware block; a non-finite sample becomes silence.
     *  The caller publishes totalCapturedFrames afterwards. */
    void append(const float* input, uint32_t from, uint32_t to, int inputs) noexcept {
        size_t head = headIndex.load(std::memory_order_relaxed);
        size_t held = size.load(std::memory_order_relaxed);
        const auto clean = [](float v) { return std::isfinite(v) ? v : 0.0f; };
        for (uint32_t f = from; f < to; ++f) {
            const auto heard = InputSelection::read(input + static_cast<size_t>(f) * static_cast<size_t>(inputs), inputIndex, inputs);
            const size_t at = ((head + held) % capacity) * channels;
            samples[at].store(clean(heard.left), std::memory_order_relaxed);
            if (channels == 2) samples[at + 1].store(clean(heard.right), std::memory_order_relaxed);
            // Wrapping is normal: the take stream has already drained these frames to memory and disk.
            if (held < capacity) ++held;
            else head = (head + 1) % capacity;
        }
        headIndex.store(head, std::memory_order_release);
        size.store(held, std::memory_order_release);
    }

    /** What the ring holds now, oldest first, interleaved when the take is stereo. */
    std::vector<float> copy() const {
        const size_t head = headIndex.load(std::memory_order_acquire);
        const size_t held = samples ? size.load(std::memory_order_acquire) : 0;
        std::vector<float> out(held * channels);
        for (size_t f = 0; f < held; ++f)
            for (uint32_t c = 0; c < channels; ++c)
                out[f * channels + c] = samples[((head + f) % capacity) * channels + c].load(std::memory_order_relaxed);
        return out;
    }
};

} // namespace Aestra::Audio

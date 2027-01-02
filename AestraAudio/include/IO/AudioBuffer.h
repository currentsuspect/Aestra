// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Aestra {
namespace Audio {

/// Decoded sound held in memory: what a preview voice plays, and what an audio graph snapshot keeps alive.
struct AudioBuffer {
    std::vector<float> data;
    uint32_t channels{0};
    uint32_t sampleRate{0};
    uint64_t numFrames{0};

    std::shared_ptr<void> source;

    std::atomic<bool> ready{false};
    std::string sourcePath;
};

} // namespace Audio
} // namespace Aestra

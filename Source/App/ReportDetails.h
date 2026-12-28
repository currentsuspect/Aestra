// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// What a bug report needs to know about the computer, as text: in every run's log, and Help > Copy details for a bug
// report. People paste it in public, so there is nothing personal in it: no paths, no user, no names of sound devices
// ("Dylan's AirPods").
#pragma once

#include <cstdint>
#include <string>

namespace Aestra {

struct ReportDetails {
    std::string version;
    std::string system;     ///< "Windows 11 (build 22631)"
    int processors = 0;     ///< logical ones
    uint64_t memoryBytes = 0;
    int windowWidth = 0, windowHeight = 0;
    float scale = 1.0f;     ///< the display's: 1.25 is 125 %
    std::string graphics;   ///< card, driver and OpenGL version; empty when the renderer did not say
    std::string sound;      ///< the audio system in use; empty when there is no sound
    bool soundStarting = false; ///< too early to say
    uint32_t sampleRate = 0, bufferFrames = 0;
    int outputs = 0, inputs = 0;
};

inline std::string toText(const ReportDetails& d) {
    const auto line = [](const char* name, const std::string& value) { return std::string(name) + ": " + (value.empty() ? "unknown" : value) + "\n"; };
    const uint64_t tenthsOfGb = (d.memoryBytes * 10 + (1ull << 29)) >> 30;
    std::string text = line("Aestra", d.version) + line("System", d.system);
    text += line("Processor threads", d.processors > 0 ? std::to_string(d.processors) : "");
    text += line("Memory", d.memoryBytes ? std::to_string(tenthsOfGb / 10) + "." + std::to_string(tenthsOfGb % 10) + " GB" : "");
    text += line("Graphics", d.graphics);
    text += line("Window", std::to_string(d.windowWidth) + " x " + std::to_string(d.windowHeight) + ", display scale " +
                               std::to_string(static_cast<int>(d.scale * 100.0f + 0.5f)) + "%");
    if (d.soundStarting) return text + line("Sound", "still starting");
    text += line("Sound", d.sound.empty() ? "none" : d.sound + ", " + std::to_string(d.sampleRate) + " Hz, " + std::to_string(d.bufferFrames) + " samples");
    text += line("Sound devices", std::to_string(d.outputs) + " to play on, " + std::to_string(d.inputs) + " to record from");
    return text;
}

} // namespace Aestra

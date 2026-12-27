// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// SandboxStopEndsNotesTest — a real instrument lets go of a held note when Stop says "all notes off".
//
// Reported by the founder with Vital: a key stays on. A note is held in the real helper, then the block carries what Stop
// sends (pedal up and all notes off, every channel), and the level is measured once the release has had time to end.
// Needs a real plugin: runs only when AESTRA_STRESS_PLUGIN (a .clap or .vst3 path) and AESTRA_STRESS_PLUGIN_ID are set.
#include "Plugin/OutOfProcessPluginInstance.h"
#include "Plugin/PluginFactory.h"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

using namespace Aestra::Audio;

int main(int argc, char** argv) {
    const char* path = std::getenv("AESTRA_STRESS_PLUGIN");
    const char* id = std::getenv("AESTRA_STRESS_PLUGIN_ID");
    if (argc < 2 || !path || !id) {
        std::cout << "AESTRA_STRESS_PLUGIN / AESTRA_STRESS_PLUGIN_ID not set (or helper missing); skipping.\n";
        return 77;
    }
    PluginInfo info;
    info.id = info.name = id;
    info.format = std::string(path).find(".vst3") != std::string::npos ? PluginFormat::VST3 : PluginFormat::CLAP;
    info.type = PluginType::Instrument;
    info.path = path;
    info.numAudioOutputs = 2;
    OutOfProcessPluginFactory factory(argv[1]);
    PluginInstancePtr plugin;
    factory.createPluginAsync(info, [&](PluginInstancePtr made) { plugin = std::move(made); });
    if (!plugin || !plugin->initialize(48000.0, 256)) {
        std::cerr << "could not start " << id << "\n";
        return 1;
    }
    plugin->activate();

    std::vector<float> left(256), right(256);
    float* out[2] = {left.data(), right.data()};
    // Plays @p seconds and returns the level (dB) of its last fifth.
    const auto play = [&](const MidiBuffer* first, double seconds) {
        const int blocks = static_cast<int>(seconds * 48000.0 / 256.0);
        double energy = 0.0;
        int counted = 0;
        auto next = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b) {
            plugin->process(nullptr, out, 0, 2, 256, b == 0 ? first : nullptr, nullptr);
            if (b >= blocks * 4 / 5) {
                for (const float s : left) energy += static_cast<double>(s) * s;
                counted += 256;
            }
            std::this_thread::sleep_until(next += std::chrono::microseconds(5333));
        }
        return 10.0 * std::log10(energy / std::max(1, counted) + 1e-12);
    };
    play(nullptr, 0.5);
    MidiBuffer on, stop;
    const uint8_t noteOn[3] = {0x90, 60, 100};
    on.addEvent(0, noteOn, 3);
    for (uint8_t ch = 0; ch < 16; ++ch) {
        const uint8_t pedalUp[3] = {static_cast<uint8_t>(0xB0 | ch), 64, 0}, allOff[3] = {static_cast<uint8_t>(0xB0 | ch), 123, 0};
        stop.addEvent(0, pedalUp, 3);
        stop.addEvent(0, allOff, 3);
    }
    // First without Stop: a sound that dies away by itself would prove nothing.
    play(&on, 2.0);
    const double sustained = play(nullptr, 4.0);
    play(&stop, 4.0);
    const double held = play(&on, 2.0);
    const double after = play(&stop, 4.0);
    if (sustained < -60.0) {
        std::cout << id << ": its sound ends by itself (" << sustained << " dB); choose one that sustains. Skipping.\n";
        return 77;
    }
    std::cout << id << ": left on " << sustained << " dB, held " << held << " dB, four seconds after Stop " << after << " dB\n";
    const bool ok = held > -60.0 && after < held - 40.0 && !plugin->isCrashed();
    std::cout << (ok ? "PASS" : "FAIL") << ": the note ends at Stop\n";
    return ok ? 0 : 1;
}

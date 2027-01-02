// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// ClapSaveWhilePlayingTest — a CLAP plugin's settings are saved with its last knob change in them, and the song plays on.
//
// A knob change waits in the helper for the next block. A save in between was refused: an autosave then skipped the whole song,
// and Save kept the plugin's older settings and said nothing. With an automated knob a change is nearly always waiting.
#include "Plugin/OfflineRenderMode.h"
#include "Plugin/OutOfProcessPluginInstance.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

using namespace Aestra::Audio;
using Clock = std::chrono::steady_clock;

namespace {
int g_failures = 0;
void check(bool condition, const std::string& label) {
    std::cout << (condition ? "PASS: " : "FAIL: ") << label << std::endl;
    if (!condition) ++g_failures;
}
void setVariable(const char* name, const char* value) {
#ifdef _WIN32
    _putenv_s(name, value ? value : "");
#else
    if (value) setenv(name, value, 1);
    else unsetenv(name);
#endif
}
struct Saved {
    bool ok = false;
    double gain = -1.0;
    int overlaps = -1, strays = -1;
};
Saved save(OutOfProcessPluginInstance& plugin) {
    Saved s;
    std::vector<uint8_t> state;
    s.ok = plugin.saveStateWithResult(state);
    const std::string text(state.begin(), state.end());
    std::sscanf(text.c_str(), "%lf %d %d", &s.gain, &s.overlaps, &s.strays);
    return s;
}
struct Song { ///< blocks at the pace a sound card asks for them, on their own thread
    std::atomic<bool> stop{false};
    std::thread audio;
    explicit Song(OutOfProcessPluginInstance& plugin)
        : audio([this, &plugin] {
              std::vector<float> in(480, 0.5f), out(480), out2(480);
              const float* ins[2] = {in.data(), in.data()};
              float* outs[2] = {out.data(), out2.data()};
              auto next = Clock::now();
              while (!stop) {
                  plugin.process(ins, outs, 2, 2, 480);
                  next += std::chrono::milliseconds(10);
                  if (next < Clock::now()) next = Clock::now();
                  // Not a sleep: on Windows even a short one can last 15.6 ms, and the next two blocks then come at once.
                  while (Clock::now() < next) std::this_thread::yield();
              }
          }) {}
    ~Song() {
        stop = true;
        audio.join();
    }
};
struct Plugin {
    PluginInfo info;
    OutOfProcessPluginInstance it;
    static PluginInfo fixture() {
        PluginInfo info;
        info.id = "test.aestra.gain";
        info.name = "Gain Fixture";
        info.format = PluginFormat::CLAP;
        info.type = PluginType::Effect;
        info.path = FIXTURE_PATH;
        return info;
    }
    Plugin() : it(fixture(), HELPER_PATH) {
        check(it.load() && it.initialize(48000.0, 480), "the helper loads the fixture");
        it.activate();
    }
    ~Plugin() {
        it.deactivate();
        it.shutdown();
    }
};
} // namespace

int main() {
    {
        Plugin plugin;
        plugin.it.setParameter(7, 0.25f);
        const Saved s = save(plugin.it);
        check(s.ok && std::fabs(s.gain - 0.25) < 1e-3, "a knob moved with nothing playing is in the save (" + std::to_string(s.gain) + ")");
    }
    { // The sound card changes while a knob move waits for a plugin that restarts: it is not lost with the old worker.
        Plugin plugin;
        check(plugin.it.sendRawCommandForTest("LATER TESTHOLD 700") == "OK LATER", "premise: the plugin is held");
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        plugin.it.setParameter(7, 0.375f);
        std::this_thread::sleep_for(std::chrono::milliseconds(100)); // the worker has it, and is told to wait
        check(plugin.it.initialize(48000.0, 480), "premise: and set up again meanwhile");
        const Saved s = save(plugin.it);
        check(s.ok && std::fabs(s.gain - 0.375) < 1e-3, "a knob moved just before is still in the save (" + std::to_string(s.gain) + ")");
    }
    setVariable("AESTRA_TEST_GAIN_BLOCK_MS", "4"); // most saves meet a block
    {
        Plugin plugin;
        Song song(plugin.it);
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        const uint64_t dry = plugin.it.dryBlockCount(), wet = plugin.it.helperBlockCount();
        int saved = 0, right = 0;
        Saved last;
        constexpr int kSaves = 60;
        for (int i = 0; i < kSaves; ++i) {
            const float value = static_cast<float>(i + 1) / 100.0f;
            plugin.it.setParameter(7, value);
            const Saved s = save(plugin.it);
            saved += s.ok;
            right += s.ok && std::fabs(s.gain - value) < 1e-3;
            if (s.ok) last = s;
            std::this_thread::sleep_for(std::chrono::milliseconds(7));
        }
        const uint64_t lost = plugin.it.dryBlockCount() - dry, played = plugin.it.helperBlockCount() - wet;
        check(saved == kSaves, "every save while playing works (" + std::to_string(saved) + " of " + std::to_string(kSaves) + ")");
        check(right == kSaves, "and has the knob's newest value (" + std::to_string(right) + ")");
        check(last.overlaps == 0, "no change is brought in beside a block (" + std::to_string(last.overlaps) + ")");
        check(last.strays == 0, "and each comes on the audio thread, as CLAP asks (" + std::to_string(last.strays) + " did not)");
        check(played > 20 && lost * 10 <= played, "the song plays on (" + std::to_string(lost) + " blocks lost of " + std::to_string(lost + played) + ")");
    }
    setVariable("AESTRA_TEST_GAIN_BLOCK_MS", nullptr);
    setVariable("AESTRA_TEST_GAIN_NEEDS_BLOCK", "1");
    {
        Plugin plugin;
        plugin.it.setParameter(7, 0.75f);
        const auto start = Clock::now();
        check(!save(plugin.it).ok, "a knob that only a block may bring, with nothing playing: refused, not saved wrong");
        const double took = std::chrono::duration<double>(Clock::now() - start).count();
        check(took < 2.0, "within two seconds (" + std::to_string(took) + " s)");
        Song song(plugin.it);
        int right = 0;
        for (int i = 0; i < 20; ++i) {
            const float value = static_cast<float>(i + 1) / 50.0f;
            plugin.it.setParameter(7, value);
            const Saved s = save(plugin.it);
            right += s.ok && std::fabs(s.gain - value) < 1e-3 && s.strays == 0;
        }
        check(right == 20, "while playing it is saved too (" + std::to_string(right) + " of 20)");
    }
    std::cout << (g_failures ? "FAILED" : "clap save while playing passed") << std::endl;
    return g_failures ? 1 : 0;
}

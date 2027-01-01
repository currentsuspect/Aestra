// © 2027 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// PluginWindowEditsTest: what the user changes in another maker's plugin window marks the song changed (AUD-08). Nothing
// did, so a song whose only edit was a synth's sound closed without asking, was never autosaved, and lost it. Through the
// real helper process: the fixture does what a plugin does when its window is used (fixtures/ClapGainPlugin.cpp).

#include "Models/TrackManager.h"
#include "Plugin/EffectChain.h"
#include "Plugin/OutOfProcessPluginInstance.h"
#include "Plugin/PluginWindowEdits.h"

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <thread>

using namespace Aestra::Audio;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "  PASS: " : "  FAIL: ") << what << "\n";
    if (!ok) ++failures;
}

constexpr float kTurnsTheKnob = 0.8125f, kPicksAPreset = 0.875f, kOnlyMetersMove = 0.9375f;

struct Song {
    TrackManager tracks;
    PluginWindowEditWatch watch;
    std::shared_ptr<OutOfProcessPluginInstance> plugin;

    Song() {
        PluginInfo info;
        info.id = "test.aestra.gain";
        info.name = "Gain Fixture";
        info.format = PluginFormat::CLAP;
        info.type = PluginType::Effect;
        info.path = FIXTURE_PATH;
        plugin = std::make_shared<OutOfProcessPluginInstance>(info, HELPER_PATH);
        check(plugin->load() && plugin->initialize(48000.0, 256), "the helper loads the fixture");
        plugin->activate();
        tracks.addChannel("Synth")->getEffectChain().insertPlugin(0, plugin);
        tracks.setModified(false);
    }
    ~Song() { plugin->shutdown(); }

    /// The plugin's window does @p what, with audio running; then the app's frames go by until the song is marked or
    /// they have had @p seconds.
    bool markedAfter(float what, double seconds) {
        windowDoes(what);
        return framesMark(seconds);
    }
    /// Set it, and play until the helper has answered enough blocks to have done it (slow machines, sanitizers).
    void windowDoes(float what) {
        plugin->setParameter(7, what);
        play(0.1);
        const uint64_t answered = plugin->helperBlockCount();
        for (int i = 0; i < 200 && plugin->helperBlockCount() < answered + 10; ++i) play(0.05);
    }
    bool framesMark(double seconds) {
        for (double t = 0.0; t < seconds && !tracks.isModified(); t += 0.05) {
            play(0.02);
            watch.update(tracks, 0.05);
        }
        const bool marked = tracks.isModified();
        tracks.setModified(false); // saved
        return marked;
    }
    void play(double seconds) {
        static float in[256] = {}, left[256], right[256];
        const float* ins[2] = {in, in};
        float* outs[2] = {left, right};
        const auto until = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
        while (std::chrono::steady_clock::now() < until) {
            plugin->process(ins, outs, 2, 2, 256);
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
    }
};
} // namespace

int main() {
#ifdef _WIN32
    _putenv_s("AESTRA_TEST_GAIN_WINDOW", "1");
#else
    setenv("AESTRA_TEST_GAIN_WINDOW", "1", 1);
#endif
    Song song;
    check(!song.markedAfter(kTurnsTheKnob, 1.0), "a plugin that moves its own knob with no window open changes nothing");

    song.plugin->pretendEditorOpenedForTest();
    check(!song.framesMark(1.0), "nor does opening its window, whatever it moved before");
    check(song.markedAfter(kTurnsTheKnob, 5.0), "a knob turned in the window marks the song changed");
    check(!song.framesMark(1.0), "once: after a save the song stays saved");
    check(!song.markedAfter(kOnlyMetersMove, 1.0), "a meter that moves is not an edit");
    check(song.markedAfter(kPicksAPreset, 5.0), "a preset picked in the window marks it too (mark_dirty)");

    song.windowDoes(kTurnsTheKnob);
    song.plugin->closeEditor();
    check(song.framesMark(1.0), "a knob turned just before the window closes is not missed");

    std::cout << (failures == 0 ? "All passed\n" : std::to_string(failures) + " failed\n");
    return failures == 0 ? 0 : 1;
}

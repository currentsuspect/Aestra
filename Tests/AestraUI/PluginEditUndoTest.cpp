// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// PluginEditUndoTest — every edit in a plugin window is one undo step (owner, 22 Dec 2026: "EQ is not serialized, so
// nodes can't undo or redo"). A real EQ window over a real project: drag a node, undo, redo; scroll; then what must
// not become a step: automation moving a knob, a preset, and an undo itself. And the mixer's own bypass button.
// Also: a Verb window lists the presets the Verb kept in its own files before v0.8.3.

#include "AestraPanelWindow.h"
#include "PluginBrowserPanel.h"
#include "PluginEditRecorder.h"
#include "PluginPresetBar.h"
#include "PluginUIController.h"

#include "Commands/EffectCommands.h"
#include "Models/TrackManager.h"
#include "Plugin/AestraEQ.h"
#include "Plugin/BuiltInPlugins.h"
#include "Plugin/InternalPluginRegistry.h"
#include "Presets/LegacyPresets.h"

#include "../Support/NullRenderer.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using namespace AestraUI;
using namespace Aestra::Audio;

namespace {

int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << "  " << (ok ? "PASS " : "FAIL ") << what << "\n";
    if (!ok) ++g_failures;
}

using Values = std::vector<float>;

struct Rig {
    TrackManager tm;
    Aestra::Testing::NullRenderer renderer;
    std::shared_ptr<NUIComponent> layer = std::make_shared<NUIComponent>();
    PluginUIController controller;
    PluginInstancePtr eq;
    std::vector<uint32_t> automated;
    MixerChannel* channel = nullptr;
    std::shared_ptr<AestraPanelWindow> window;

    explicit Rig(const std::string& pluginId = BuiltInPlugins::eqInfo().id) {
        BuiltInPlugins::registerCoreBuiltIns();
        layer->setBounds(NUIRect(0, 0, 1600, 1000));
        controller.setPopupLayer(layer.get());
        channel = tm.addChannel("Bass");
        eq = InternalPluginRegistry::instance().createInstance(pluginId);
        eq->initialize(48000.0, 512);
        eq->activate();
        channel->getEffectChain().insertPlugin(0, eq);
        controller.setPresetContextProvider([this](const PluginInstancePtr&) {
            PluginUIController::PresetContext c;
            c.trackName = "Bass";
            c.record = [this](std::shared_ptr<ICommand> cmd) { history().pushExecuted(std::move(cmd)); };
            c.historyVersion = [this] { return history().mutationCount(); };
            c.automated = [this] { return automated; };
            return std::optional<PluginUIController::PresetContext>(c);
        });
        history().setOnBeforeChange([this](bool stepping) { controller.recordPendingEdits(!stepping); });
        controller.openInsertEditor(&tm, channel->getChannelId(), 0);
        for (const auto& child : layer->getChildren())
            if (auto w = std::dynamic_pointer_cast<AestraPanelWindow>(child)) window = w;
        frame();
    }
    ~Rig() { history().setOnBeforeChange({}); }

    CommandHistory& history() { return tm.getCommandHistory(); }
    size_t steps() { return history().getUndoStack().size(); }
    Values values() {
        Values v;
        for (const auto& p : eq->getParameters()) v.push_back(eq->getParameter(p.id));
        for (const float beside : std::dynamic_pointer_cast<Plugins::AestraEQ>(eq)->valuesBesideParameters())
            v.push_back(beside); // the nodes a person adds
        return v;
    }
    void frame(int n = 1) {
        for (int i = 0; i < n; ++i) {
            layer->onUpdate(1.0 / 60.0);
            layer->onRender(renderer);
        }
    }
    void mouse(NUIPoint at, bool pressed, bool released, float wheel = 0.0f) {
        NUIMouseEvent e;
        e.position = at;
        e.button = pressed || released ? NUIMouseButton::Left : NUIMouseButton::None;
        e.pressed = pressed;
        e.released = released;
        e.wheelDelta = wheel;
        NUIComponent::dispatchMouseEvent(layer.get(), e);
        if (paint) frame();
    }
    bool paint = true;
    /// Drags from @p from in several moves, so a step per move would show.
    void drag(NUIPoint from, float dx, float dy) {
        mouse(from, true, false);
        for (int i = 1; i <= 6; ++i) mouse({from.x + dx * i / 6.0f, from.y + dy * i / 6.0f}, false, false);
        mouse({from.x + dx, from.y + dy}, false, true);
        frame(3);
    }
    /// A place in the window where a drag changes the sound: the curve, where a press adds a node and the drag moves it.
    static std::optional<NUIPoint> findNode() {
        Rig scout;
        scout.paint = false; // a frame per probe takes minutes
        return scout.window ? scout.search() : std::nullopt;
    }
    std::optional<NUIPoint> search() {
        const NUIRect c = window->getContentRect();
        for (float y = c.y + 60; y < c.y + 300; y += 10)
            for (float x = c.x + 20; x < c.x + c.width - 20; x += 10) {
                const Values was = values();
                mouse({x, y}, true, false);
                mouse({x + 24, y - 30}, false, false);
                mouse({x + 24, y - 30}, false, true);
                if (values() != was) return NUIPoint(x, y);
            }
        return std::nullopt;
    }
};

/// The nodes a person adds are not parameters: they need undo of their own (22 Dec: this test found they had none).
void testAddedNode() {
    std::cout << "a node added in the EQ\n";
    Rig rig;
    auto eq = std::dynamic_pointer_cast<Plugins::AestraEQ>(rig.eq);
    const Values empty = rig.values();
    const size_t steps = rig.steps();
    const int32_t slot = eq->createDynamicBandAtGraphPoint(0.4f, 0.7f);
    rig.frame(40);
    const Values added = rig.values();
    check(slot >= 0 && added != empty && rig.steps() == steps + 1, "adding one is one step");
    auto moved = eq->dynamicBandSlotDefaults(static_cast<uint32_t>(slot));
    moved.enabled = true;
    moved.frequencyNorm = 0.8f;
    moved.gainNorm = 0.2f;
    eq->setDynamicBandSlot(static_cast<uint32_t>(slot), moved);
    rig.frame(40);
    const Values after = rig.values();
    check(rig.steps() == steps + 2, "moving it is another");
    eq->clearDynamicBandSlot(static_cast<uint32_t>(slot));
    rig.frame(40);
    check(rig.steps() == steps + 3, "deleting it is a third");
    check(rig.history().undo() && rig.values() == after, "undo brings the deleted node back as it was");
    check(rig.history().undo() && rig.values() == added, "then puts it where it was added");
    check(rig.history().undo() && rig.values() == empty && !eq->isDynamicBandSlotEnabled(static_cast<uint32_t>(slot)),
          "then takes it away");
    rig.frame(40);
    check(rig.history().redo() && rig.history().redo() && rig.values() == after, "redo adds and moves it again");
}

void testNodeDrag() {
    std::cout << "a node dragged in the EQ\n";
    Rig rig;
    check(rig.window != nullptr, "the EQ window opened");
    const Values before = rig.values();
    const size_t steps = rig.steps();
    const auto node = Rig::findNode();
    check(node.has_value(), "there is a node to drag");
    if (!node) return;
    rig.drag(*node, 24, -30);
    check(rig.values() != before, "a drag moved it");
    const Values after = rig.values();
    check(rig.steps() == steps + 1, "the whole drag is one step (" + std::to_string(rig.steps() - steps) + ")");
    check(rig.history().undo() && rig.values() == before, "undo puts the node back");
    rig.frame(40);
    check(rig.history().canRedo(), "the undo did not become an edit of its own");
    check(rig.history().redo() && rig.values() == after, "redo moves it again");
    rig.frame(40);
    check(rig.steps() == steps + 1, "nor did the redo");
}

void testScroll() {
    std::cout << "a run of small changes (scroll wheel, arrow keys)\n";
    Rig rig;
    const uint32_t id = rig.eq->getParameters()[1].id;
    const float start = rig.eq->getParameter(id);
    const size_t steps = rig.steps();
    for (int i = 1; i <= 5; ++i) {
        rig.eq->setParameter(id, start > 0.5f ? start - 0.02f * i : start + 0.02f * i);
        rig.frame(3);
    }
    check(rig.steps() == steps, "nothing recorded while it is still moving");
    rig.frame(40);
    check(rig.steps() == steps + 1, "one step once it stops");
    const float scrolled = rig.eq->getParameter(id);

    rig.eq->setParameter(id, start);
    check(rig.history().undo() && rig.eq->getParameter(id) == scrolled, "Ctrl+Z at once undoes the change just made");

    rig.frame();

    // An edit still in progress is recorded before the next thing done, so undo goes back in order.
    rig.eq->setParameter(id, start);
    rig.frame();
    rig.history().pushAndExecute(std::make_shared<SetEffectBypassCommand>(rig.tm, *rig.channel, 0, true));
    check(rig.history().undo() && !rig.channel->getEffectChain().isSlotBypassed(0) && rig.eq->getParameter(id) == start,
          "the later bypass is undone first");
    check(rig.history().undo() && rig.eq->getParameter(id) == scrolled, "then the knob");
}

// Owner, 2 Jan 2027: "you can bypass over on the plugin, but the mixer doesn't know". One switch, wherever it is clicked.
void testOneBypass() {
    std::cout << "one bypass for the mixer and the plugin's window\n";
    Rig rig;
    auto& chain = rig.channel->getEffectChain();
    const auto mixer = [&](bool off) {
        rig.history().pushAndExecute(std::make_shared<SetEffectBypassCommand>(rig.tm, *rig.channel, 0, off));
        rig.frame(40);
    };
    const size_t steps = rig.steps();
    mixer(true);
    check(rig.eq->ownBypass() == true && chain.isSlotOff(0), "off in the mixer is off in the plugin's window");
    check(rig.steps() == steps + 1, "one undo step, not a second from the open window");
    check(rig.history().undo() && rig.eq->ownBypass() == false && !chain.isSlotOff(0), "undo turns both back on");
    check(rig.history().redo() && rig.eq->ownBypass() == true, "redo turns both off");

    rig.eq->setOwnBypass(false); // the power button in the window
    rig.frame(40);
    check(!chain.isSlotOff(0), "on in the window is on in the mixer");
    rig.eq->setOwnBypass(true);
    rig.frame(40);
    check(chain.isSlotOff(0), "off in the window is off in the mixer");
    mixer(false);
    check(rig.eq->ownBypass() == false && !chain.isSlotOff(0), "and the mixer turns it back on");

    // A song from before: only the mixer's flag was set.
    chain.setSlotBypassed(0, true);
    mixer(false);
    check(!chain.isSlotOff(0), "an old song's flag is cleared by the same click");
    check(rig.history().undo() && chain.isSlotOff(0), "and undo brings it back");
    rig.eq->setOwnBypass(false);
    chain.setSlotBypassed(0, true);
    chain.handOffToOwnBypass(0);
    check(rig.eq->ownBypass() == true && !chain.isSlotBypassed(0) && chain.isSlotOff(0),
          "opening its window hands the old flag to the plugin's own bypass: still off, and the window says so");
}

void testNotEdits() {
    std::cout << "what is not an edit\n";
    Rig rig;
    const uint32_t id = rig.eq->getParameters()[1].id;
    const uint32_t other = rig.eq->getParameters()[2].id;
    rig.automated = {id};
    size_t steps = rig.steps();
    for (int i = 0; i < 30; ++i) {
        rig.eq->setParameter(id, 0.3f + 0.01f * i);
        rig.frame();
    }
    rig.frame(40);
    check(rig.steps() == steps, "automation moving a knob records nothing");

    // A knob turned while automation moves another: only the knob is recorded, though it never goes quiet.
    const float was = rig.eq->getParameter(other);
    rig.eq->setParameter(other, was > 0.5f ? 0.2f : 0.8f);
    for (int i = 0; i < 40; ++i) {
        rig.eq->setParameter(id, 0.6f - 0.01f * i);
        rig.frame();
    }
    const float automatedNow = rig.eq->getParameter(id);
    check(rig.steps() == steps + 1, "a knob turned during playback is one step");
    rig.history().undo();
    check(rig.eq->getParameter(other) == was && rig.eq->getParameter(id) == automatedNow,
          "undoing it leaves the automated knob alone");
    rig.automated.clear();

    rig.frame(40);
    steps = rig.steps();
    auto* bar = dynamic_cast<PluginPresetBar*>(rig.window->titleAccessory());
    bar->session().refresh();
    const Values before = rig.values();
    check(bar->session().step(1), "a preset loads");
    rig.frame(40);
    check(rig.steps() == steps + 1, "a preset is its own one step, not two");
    rig.history().undo();
    check(rig.values() == before, "and undoes to the sound before it");
}

void testMixerBypass() {
    std::cout << "the mixer's bypass button\n";
    Rig rig;
    auto rack = std::make_shared<EffectChainRack>();
    rack->setBounds(NUIRect(0, 0, 240, 200));
    rig.controller.bindEffectRack(rack.get(), &rig.tm, rig.channel->getChannelId());
    const auto& chain = rig.channel->getEffectChain();
    // The bypass dot sits at the left of the row; find it rather than repeat the layout.
    for (float x = 0; x < 240 && !chain.isSlotBypassed(0); x += 4) {
        NUIMouseEvent e;
        e.position = {x, 6.0f + EffectChainRack::rowHeight() * 0.5f};
        rack->onMouseEvent(e);
        e.button = NUIMouseButton::Left;
        e.pressed = true;
        rack->onMouseEvent(e);
        e.pressed = false;
        e.released = true;
        rack->onMouseEvent(e);
    }
    check(chain.isSlotBypassed(0), "a click bypasses the insert");
    check(rig.history().undo() && !chain.isSlotBypassed(0), "undo switches it back on");
    check(rig.history().redo() && chain.isSlotBypassed(0), "redo bypasses it again");
    rig.controller.unbindEffectRack(rack.get());
}

/// The import existed and was tested, but for a while nothing in the app called it, so this goes through the window.
void testOldVerbPresets() {
    std::cout << "presets the Verb saved before v0.8.3\n";
    namespace fs = std::filesystem;
    const auto setHome = [](const std::string& path) {
#ifdef _WIN32
        _putenv_s("HOME", path.c_str());
#else
        if (path.empty()) unsetenv("HOME");
        else setenv("HOME", path.c_str(), 1);
#endif
    };
    const char* was = std::getenv("HOME");
    const std::string realHome = was ? was : "";
    const fs::path home = fs::temp_directory_path() / "aestra-old-verb-presets";
    std::error_code ec;
    fs::remove_all(home, ec);
    setHome(home.string());
    // Started the way Windows starts it, from Aestra's own folder; before v0.8.3 the Verb saved there without a $HOME.
    const fs::path app = home / "Aestra";
    fs::create_directories(app);
    const fs::path wasIn = fs::current_path();
    fs::current_path(app);
    const fs::path inside = fs::path("Documents") / "Aestra" / "presets" / "AestraVerb";
    fs::create_directories(home / inside);
    fs::create_directories(app / inside);
    std::ofstream(home / inside / "Big Wash.aeverb") << R"({"name":"Big Wash","mode":2,"size":0.7,"decay":0.8})";
    std::ofstream(app / inside / "Zip Hall.aeverb") << R"({"name":"Zip Hall","mode":1,"size":0.6})";

    const auto listed = [](const std::string& name) {
        Rig rig(Presets::kVerbPluginId);
        auto* bar = rig.window ? dynamic_cast<PluginPresetBar*>(rig.window->titleAccessory()) : nullptr;
        if (!bar) return -1;
        bar->session().refresh();
        const auto& all = bar->session().presets();
        return static_cast<int>(std::count_if(all.begin(), all.end(), [&](const auto& p) { return p.name == name; }));
    };
    check(listed("Big Wash") == 1, "a preset from the old file is in the Verb's list");
    check(listed("Zip Hall") == 1, "and so is one saved in the folder Aestra was started from");
    check(listed("Big Wash") == 1, "opening the Verb again does not add it twice");
    check(fs::exists(home / inside / "Big Wash.aeverb") && fs::exists(app / inside / "Zip Hall.aeverb"),
          "the old files are still there");

    fs::current_path(wasIn);
    setHome(realHome);
    fs::remove_all(home, ec);
}

} // namespace

int main() {
    testNodeDrag();
    testAddedNode();
    testScroll();
    testOneBypass();
    testNotEdits();
    testMixerBypass();
    testOldVerbPresets();
    std::cout << (g_failures == 0 ? "PluginEditUndoTest: all passed\n" : "PluginEditUndoTest: FAILED\n");
    return g_failures == 0 ? 0 : 1;
}

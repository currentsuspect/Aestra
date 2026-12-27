// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// The routing graph draws exceptions only (V81-R1, FD-25). This checks the layout rules on their own (plain
// channels are listed, not drawn; columns follow signal depth; a bus sits level with its feeders; loops are
// found) and then the widget built from a real routing: what it draws, what it lists, and that it follows a
// routing change.

#include "MixerViewModel.h"
#include "NUITextInput.h"
#include "RoutingGraphLayout.h"
#include "UIRoutingMap.h"

#include "Support/NullRenderer.h"

#include "Core/AudioGraph.h"
#include "Core/ChannelSlotMap.h"
#include "Models/TrackManager.h"

#include <algorithm>
#include <iostream>
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <vector>

using namespace Aestra;
namespace RG = AestraUI::RoutingGraph;

namespace {

int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << "  " << (ok ? "PASS " : "FAIL ") << what << "\n";
    if (!ok)
        ++g_failures;
}

RG::Channel C(uint32_t id, uint32_t out = RG::kMaster, RG::Role role = RG::Role::Track, std::vector<RG::Send> sends = {}) {
    RG::Channel c;
    c.id = id;
    c.output = out;
    c.role = role;
    c.sends = std::move(sends);
    return c;
}

const RG::Placed* find(const RG::Plan& p, uint32_t id) {
    for (const auto& n : p.nodes)
        if (n.id == id)
            return &n;
    return nullptr;
}


// A routing map over a real project, wired the way AestraContent wires it. Every callback checks that the channel it
// names is still there.
struct Rig {
    Audio::TrackManager tm;
    MixerViewModel vm;
    std::shared_ptr<AestraUI::NUIComponent> root = std::make_shared<AestraUI::NUIComponent>();
    std::shared_ptr<AestraUI::UIRoutingMap> map = std::make_shared<AestraUI::UIRoutingMap>();
    Testing::NullRenderer renderer;
    int dead{0}, reroutes{0}, picked{0};
    std::vector<uint32_t> ids;

    bool alive(uint32_t id) { return tm.getChannelById(id) != nullptr; }
    // Between a change and the next frame the map still draws the old project, and the app's model refuses a track that
    // is gone; from the next frame on, the map may not name one.
    bool stale{false};
    void expectAlive(uint32_t id) { dead += !stale && !alive(id); }
    uint32_t add(const std::string& name) {
        ids.push_back(tm.addChannel(name)->getChannelId());
        return ids.back();
    }
    void remove(uint32_t id) {
        tm.removeChannelById(id);
        stale = true;
        ids.erase(std::remove(ids.begin(), ids.end(), id), ids.end());
    }
    void frame() {
        tm.buildAndShareSlotMap();
        vm.syncFromEngine(tm, *tm.getChannelSlotMapShared());
        map->onUpdate(0.016);
        map->onRender(renderer);
        stale = false;
    }
    /// The menu the map has open, if any.
    AestraUI::NUIContextMenu* menu() {
        for (const auto& c : root->getChildren())
            if (auto* m = dynamic_cast<AestraUI::NUIContextMenu*>(c.get()); m && m->isVisible()) return m;
        return nullptr;
    }
    Rig() {
        root->setBounds({0, 0, 1366, 768});
        root->addChild(map);
        vm.setTrackManager(&tm); // as the app does: the engine has the last word on what may be routed
        vm.setCommandHistory(&tm.getCommandHistory());
        map->setViewModel(&vm);
        map->setBounds({0, 40, 1366, 700});
        map->onResize(1366, 700);
        map->setOnNodeSelected([this](uint32_t id) { ++picked; expectAlive(id); });
        map->setOnRerouteMain([this](uint32_t s, uint32_t t) {
            ++reroutes;
            expectAlive(s);
            if (t != RG::kMaster) expectAlive(t);
            vm.setMainOutputDestination(s, t);
        });
        map->setOnAddSend([this](uint32_t s, uint32_t t, bool sc) { expectAlive(s); expectAlive(t); vm.addSend(s, t, sc); });
        map->setOnNodeMuteToggle([this](uint32_t id) { vm.toggleMute(id); });
        map->setOnNodeSoloToggle([this](uint32_t id) { vm.toggleSolo(id); });
        map->setOnRetargetSend([this](uint32_t id, uint64_t send, uint32_t t) { expectAlive(id); expectAlive(t); vm.setSendDestination(id, send, t); });
        map->setOnRemoveSend([this](uint32_t id, uint64_t send) { vm.removeSend(id, send); });
        map->setOnEditSendLevel([this](uint32_t id, uint64_t send, float db) { vm.setSendLevel(id, send, db / 100.0f + 2.0f); });
    }
    bool mouse(AestraUI::NUIMouseEventType type, float x, float y, AestraUI::NUIMouseButton button, bool pressed,
               bool released, AestraUI::NUIModifiers mods = AestraUI::NUIModifiers::None, float wheel = 0.0f) {
        AestraUI::NUIMouseEvent e;
        e.type = type;
        e.position = {x, y};
        e.button = button;
        e.pressed = pressed;
        e.released = released;
        e.modifiers = mods;
        e.wheelDelta = wheel;
        return map->onMouseEvent(e);
    }
    void press(float x, float y, AestraUI::NUIMouseButton b = AestraUI::NUIMouseButton::Left,
               AestraUI::NUIModifiers m = AestraUI::NUIModifiers::None) {
        mouse(AestraUI::NUIMouseEventType::Down, x, y, b, true, false, m);
    }
    void release(float x, float y, AestraUI::NUIModifiers m = AestraUI::NUIModifiers::None) {
        mouse(AestraUI::NUIMouseEventType::Up, x, y, AestraUI::NUIMouseButton::Left, false, true, m);
    }
    void move(float x, float y, AestraUI::NUIModifiers m = AestraUI::NUIModifiers::None) {
        mouse(AestraUI::NUIMouseEventType::Move, x, y, AestraUI::NUIMouseButton::None, false, false, m);
    }
};

/// Where the "Direct to Master" list shows a row: found by pressing down the left edge, so it does not copy its layout.
float listRowY(Rig& rig, uint32_t want) {
    uint32_t got = 0;
    auto keep = [&](uint32_t id) { got = id; };
    rig.map->setOnNodeSelected(keep);
    float found = -1.0f;
    for (float y = 92.0f; y < 700.0f && found < 0.0f; y += 6.0f) {
        got = 0;
        rig.press(60, y);
        rig.release(60, y);
        if (got == want) found = y + 6.0f;
    }
    rig.map->setOnNodeSelected([&rig](uint32_t id) { ++rig.picked; rig.expectAlive(id); });
    rig.press(700, 400); // empty canvas: nothing selected
    rig.release(700, 400);
    rig.frame();
    return found;
}

} // namespace

int main() {
    std::cout << "[1] layout: plain channels are listed, the rest sit in depth columns\n";
    {
        // 1 Kick, 2 Snare, 3 Hats -> 4 Drum Bus; 5 Lead, 6 Double -> 7 Vox Bus; 7 sends to 8 Reverb;
        // 1 sidechains 9 Bass; 10 Pad is plain.
        std::vector<RG::Channel> chs = {
            C(1, 4, RG::Role::Track, {{9, true}}),
            C(2, 4),
            C(3, 4),
            C(4, RG::kMaster, RG::Role::Bus),
            C(5, 7),
            C(6, 7),
            C(7, RG::kMaster, RG::Role::Bus, {{8, false}}),
            C(8, RG::kMaster, RG::Role::Return),
            C(9),
            C(10),
        };
        const RG::Plan p = RG::plan(chs);
        check(p.direct.size() == 1 && p.direct[0] == 10, "only Pad goes straight to Master and is listed");
        check(p.nodes.size() == 9, "the other nine are drawn (" + std::to_string(p.nodes.size()) + ")");
        check(find(p, 1)->column == 0 && find(p, 5)->column == 0, "feeders are sources (column 0)");
        check(find(p, 4)->column == 1 && find(p, 7)->column == 1 && find(p, 9)->column == 1,
              "buses and the sidechained Bass are depth 1");
        check(find(p, 8)->column == 2, "the return fed by a bus is depth 2");
        check(p.columns == 3, "three columns");
        check(find(p, 4)->row == find(p, 2)->row, "Drum Bus is level with the middle of its three feeders");
        check(find(p, 7)->row > find(p, 4)->row, "Vox Bus sits below Drum Bus");
        check(p.customRoutes == 5 && p.sends == 1 && p.sidechains == 1, "the header counts 5 routes, 1 send, 1 sidechain");
        check(RG::columnHeading(0, chs, p) == "SOURCES", "column 0 is SOURCES");
        check(RG::columnHeading(2, chs, p).rfind("RETURNS", 0) == 0, "column 2 is RETURNS");

        const RG::Plan all = RG::plan(chs, true);
        check(all.direct.empty() && all.nodes.size() == 10, "All tracks draws Pad too");

        bool noOverlap = true;
        for (const auto& a : p.nodes)
            for (const auto& b : p.nodes)
                if (a.id != b.id && a.column == b.column && std::abs(a.row - b.row) < 1.0f)
                    noOverlap = false;
        check(noOverlap, "no two nodes in a column overlap");
    }

    std::cout << "[2] trace and loops\n";
    {
        std::vector<RG::Channel> chs = {C(1, 3), C(2, 3), C(3, RG::kMaster, RG::Role::Bus, {{4, false}}), C(4)};
        const RG::Trace t = RG::trace(chs, 3);
        check(t.upstream.count(1) && t.upstream.count(2), "the bus traces up to both feeders");
        check(t.downstream.count(4) && !t.upstream.count(4), "and down to the return it sends to");
        const auto loop = RG::wouldLoop(chs, 3);
        check(loop.count(1) && loop.count(2) && !loop.count(4), "routing the bus into a feeder would loop; into the return would not");
    }

    std::cout << "[2b] a sidechain is the end of the line\n";
    {
        // 1 Kick -> Master, sidechains 2 Bass; 2 Bass -> 3 Low Bus.
        std::vector<RG::Channel> chs = {C(1, RG::kMaster, RG::Role::Track, {{2, true}}), C(2, 3), C(3, RG::kMaster, RG::Role::Bus)};
        const RG::Trace t = RG::trace(chs, 1);
        check(t.downstream.count(2) && !t.downstream.count(3), "Kick reaches Bass's detector but its audio does not go on to the bus");
        check(t.listening.count(2) == 1, "Bass is marked as only listening, so its own output stays out of Kick's chain");
        const RG::Trace b = RG::trace(chs, 2);
        check(b.upstream.count(1) && b.downstream.count(3), "Bass still traces back to the Kick it listens to");
    }

    std::cout << "[3] a corrupt cycle does not hang the layout\n";
    {
        std::vector<RG::Channel> chs = {C(1, 2), C(2, 1)};
        const RG::Plan p = RG::plan(chs);
        check(p.nodes.size() == 2, "both channels are still placed");
    }

    Audio::TrackManager tm;
    auto* kick = tm.addChannel("Kick");
    auto* snare = tm.addChannel("Snare");
    auto* bus = tm.addChannel("Drum Bus");
    auto* verb = tm.addChannel("Reverb");
    auto* pad = tm.addChannel("Pad");
    kick->setMainOutputId(bus->getChannelId());
    snare->setMainOutputId(bus->getChannelId());
    Audio::AudioRoute send;
    send.targetChannelId = verb->getChannelId();
    send.gain = 0.5f;
    snare->addSend(send);
    tm.buildAndShareSlotMap();
    MixerViewModel vm;
    vm.syncFromEngine(tm, *tm.getChannelSlotMapShared());

    AestraUI::UIRoutingMap map;
    map.setViewModel(&vm);
    map.setBounds({0, 0, 1366, 700});
    map.onResize(1366, 700);
    map.onUpdate(0.016);

    std::cout << "[4] the widget draws the custom routes and lists the rest\n";
    check(map.nodeCount() == 4, "Kick, Snare, Drum Bus and Reverb are drawn (" + std::to_string(map.nodeCount()) + ")");
    check(map.directCount() == 1, "Pad is listed as Direct to Master");
    check(map.columnOf(pad->getChannelId()) == -1, "Pad has no column");
    check(map.columnOf(bus->getChannelId()) == 1, "Drum Bus is depth 1");
    check(map.edgeCount() == 5, "two routes into the bus, one send, two outputs to Master (" + std::to_string(map.edgeCount()) + ")");

    std::cout << "[5] a routing change shows up without being told\n";
    {
        kick->setMainOutputId(0);
        vm.syncFromEngine(tm, *tm.getChannelSlotMapShared());
        map.onUpdate(0.016);
        check(map.directCount() == 2, "Kick back on Master joins the list");
        check(map.nodeCount() == 3, "and leaves the graph");
    }

    std::cout << "[6] All tracks draws everything\n";
    {
        map.setShowAllTracks(true);
        map.onUpdate(0.016);
        check(map.nodeCount() == 5 && map.directCount() == 0, "five nodes, nothing listed");
        map.setShowAllTracks(false);
        map.onUpdate(0.016);
        check(map.nodeCount() == 3, "back to custom routes only");
    }

    std::cout << "[7] pointer and keys are harmless with nothing under them\n";
    {
        AestraUI::NUIMouseEvent move;
        move.type = AestraUI::NUIMouseEventType::Move;
        move.position = {600, 400};
        map.onMouseEvent(move);
        AestraUI::NUIKeyEvent f;
        f.keyCode = AestraUI::NUIKeyCode::F;
        f.pressed = true;
        map.onKeyEvent(f);
        map.onUpdate(0.016);
        check(map.nodeCount() == 3, "nothing changed");
    }

    std::cout << "[8] a track that goes away under the pointer\n";
    {
        Rig rig;
        for (int i = 0; i < 6; ++i) rig.add("Track " + std::to_string(i + 1));
        rig.frame();
        const float y = listRowY(rig, rig.ids.back());
        check(y > 0.0f, "the last track is found in the list");
        rig.press(60, y);
        rig.remove(rig.ids.back()); // undo, Muse, or a project load while the button is down
        rig.remove(rig.ids.back());
        rig.frame();
        rig.release(60, y);
        check(rig.dead == 0 && rig.picked == 0, "letting go picks nothing, not a track that is gone");

        const float y2 = listRowY(rig, rig.ids.back());
        rig.press(60, y2);
        rig.move(600, 300);
        const int before = rig.reroutes;
        rig.remove(rig.ids.back());
        rig.frame();
        rig.release(1300, 300);
        check(rig.dead == 0 && rig.reroutes == before, "a wire whose track is gone lets go of nothing");
    }

    std::cout << "[9] letting go outside the graph ends the press\n";
    {
        Rig rig;
        for (int i = 0; i < 4; ++i) rig.add("Track");
        rig.frame();
        const float y = listRowY(rig, rig.ids[1]);
        rig.press(60, y);
        rig.release(60, 10); // above the panel
        rig.move(700, 300);  // back over it, no button held
        rig.move(1310, 300);
        rig.release(1310, 300);
        check(rig.reroutes == 0, "no wire follows the pointer afterwards");
    }

    std::cout << "[10] menus: none for a track no longer shown, and none left behind\n";
    {
        Rig rig;
        const uint32_t a = rig.add("Kick"), b = rig.add("Reverb");
        Audio::AudioRoute to;
        to.targetChannelId = b;
        rig.tm.getChannelById(a)->addSend(to);
        rig.frame();
        rig.vm.setSelectedChannelId(static_cast<int32_t>(a));
        rig.frame(); // the strip at the bottom now lists the send
        rig.vm.setSelectedChannelId(-1);
        rig.frame();
        const size_t resting = rig.root->getChildren().size();
        for (float y = 540.0f; y < 738.0f; y += 8.0f)
            for (float x = 300.0f; x < 1200.0f; x += 40.0f) {
                rig.move(x, y);
                rig.press(x, y, AestraUI::NUIMouseButton::Right);
            }
        bool stripMenu = false;
        if (const auto* open = rig.menu())
            for (const auto& item : open->getItems()) stripMenu = stripMenu || item->getText() == "Delete send";
        check(!stripMenu && rig.root->getChildren().size() <= resting + 1, "no send menu opens where the strip was");

        rig.map->setShowAllTracks(true);
        rig.frame();
        size_t most = 0;
        for (int round = 0; round < 20; ++round)
            for (float y = 100.0f; y < 300.0f; y += 20.0f) {
                rig.press(80, y, AestraUI::NUIMouseButton::Right);
                most = std::max(most, rig.root->getChildren().size());
            }
        check(most > resting && most <= resting + 1, "one menu at a time (" + std::to_string(most - resting) + ")");
    }

    std::cout << "[11] the gain on the opened card\n"; // owner, 2026-12-27: a press on it went to the graph behind
    {
        using AestraUI::NUIMouseEventType;
        Rig rig;
        const uint32_t kick = rig.add("Kick"), bus = rig.add("Bus");
        rig.tm.getChannelById(kick)->setMainOutputId(bus);
        rig.frame();
        rig.frame();
        rig.vm.setSelectedChannelId(static_cast<int32_t>(kick));
        rig.frame();
        check(rig.map->gainRect().isEmpty(), "no card, no gain, until you zoom in");
        const auto box = rig.map->boxRect(kick);
        for (int i = 0; i < 12; ++i)
            rig.mouse(NUIMouseEventType::Scroll, box.x + 5, box.y + 5, AestraUI::NUIMouseButton::None, false, false, AestraUI::NUIModifiers::None, 1.0f);
        rig.frame();
        const auto g = rig.map->gainRect();
        check(!g.isEmpty(), "the zoomed-in card shows its gain");
        const float x = g.x + g.width * 0.5f, y = g.y + g.height * 0.5f;
        const auto volume = [&] { return rig.tm.getChannelById(kick)->getVolume(); };
        const auto near = [](float a, float b) { return std::abs(a - b) < 0.01f; };
        const auto before = rig.map->boxRect(kick);
        const auto stayed = [&] { return near(rig.map->boxRect(kick).x, before.x) && !rig.map->arranged() && rig.vm.getSelectedChannelId() == static_cast<int32_t>(kick); };
        const float start = volume();
        const auto dragLeft = [&] {
            rig.move(x, y);
            rig.press(x, y);
            for (int i = 1; i <= 10; ++i) rig.move(x - 6.0f * i, y);
        };

        dragLeft();
        const float heard = volume();
        check(heard < start * 0.5f, "dragging it left is heard at once (" + std::to_string(heard) + ")");
        rig.release(x - 60, y);
        rig.frame();
        check(near(volume(), heard) && stayed(), "letting go keeps it; the box and the view did not move");
        check(rig.tm.getCommandHistory().undo() && near(volume(), start), "one undo goes back to before the drag");
        check(!rig.tm.getCommandHistory().canUndo(), "the drag was one step");
        rig.vm.previewFader(kick, 0.0f);
        rig.vm.setFader(kick, 20.0f * std::log10(start));

        dragLeft();
        AestraUI::NUIKeyEvent esc;
        esc.keyCode = AestraUI::NUIKeyCode::Escape;
        esc.pressed = true;
        rig.map->onKeyEvent(esc);
        rig.release(x - 60, y);
        check(near(volume(), start) && !rig.tm.getCommandHistory().canUndo(), "Escape puts it back and records nothing");

        dragLeft();
        const float saved = volume();
        rig.vm.settleDrags(); // Ctrl+S with the gain still held
        rig.move(x - 90, y);
        check(volume() < saved, "the drag goes on after a save");
        rig.map->onKeyEvent(esc);
        rig.release(x - 90, y);
        check(near(volume(), saved), "Escape then goes back to what was saved");
        check(rig.tm.getCommandHistory().undo() && near(volume(), start) && !rig.tm.getCommandHistory().canUndo(),
              "and the saved part is the only edit");

        rig.press(x, y);
        rig.release(x, y);
        check(rig.map->editingGain() && stayed(), "a click opens the field to type in");
        auto* field = dynamic_cast<AestraUI::NUITextInput*>(rig.map->getChildren().back().get());
        check(field != nullptr, "the field is there");
        if (field) field->setText("-6");
        rig.press(700, 420); // a press elsewhere keeps it
        rig.release(700, 420);
        check(!rig.map->editingGain() && near(volume(), 0.501f), "-6 is typed and kept (" + std::to_string(volume()) + ")");
        check(rig.tm.getCommandHistory().undo() && near(volume(), start), "and undone in one step");
    }

    std::cout << "[11b] the level beside a send's wire\n"; // owner, 2026-12-27: the label looked like a control and was not
    {
        Rig rig;
        const uint32_t lead = rig.add("Lead"), verb = rig.add("Reverb");
        Audio::AudioRoute to;
        to.targetChannelId = verb;
        rig.tm.getChannelById(lead)->addSend(to);
        rig.frame();
        rig.frame();
        const auto level = [&] { return rig.tm.getChannelById(lead)->getSends()[0].gain; };
        const uint64_t send = rig.vm.getChannelById(lead)->sends[0].sendId;
        const auto near = [](float a, float b) { return std::abs(a - b) < 0.01f; };
        check(rig.map->sendLevelRect(lead, send).isEmpty(), "no level is shown until a channel is picked");
        rig.vm.setSelectedChannelId(static_cast<int32_t>(verb)); // from the return's end, as in the report
        rig.frame();
        rig.frame();
        const auto r = rig.map->sendLevelRect(lead, send);
        check(!r.isEmpty(), "the wire shows its level");
        const float x = r.x + r.width * 0.5f, y = r.y + r.height * 0.5f, start = level();
        const float fader = rig.tm.getChannelById(lead)->getVolume(), other = rig.tm.getChannelById(verb)->getVolume();
        const auto dragLeft = [&] {
            rig.move(x, y);
            rig.press(x, y);
            for (int i = 1; i <= 10; ++i) {
                rig.move(x - 6.0f * i, y);
                rig.frame(); // the graph is rebuilt under the drag
            }
        };

        dragLeft();
        const float heard = level();
        check(heard < start * 0.5f, "dragging it left is heard at once (" + std::to_string(heard) + ")");
        rig.release(x - 60, y);
        rig.frame();
        check(near(level(), heard) && !rig.map->arranged() && rig.reroutes == 0, "letting go keeps it and moves nothing");
        check(near(rig.tm.getChannelById(lead)->getVolume(), fader) && near(rig.tm.getChannelById(verb)->getVolume(), other),
              "neither channel's own gain changed");
        check(rig.tm.getCommandHistory().undo() && near(level(), start), "one undo goes back to before the drag");
        check(!rig.tm.getCommandHistory().canUndo(), "the drag was one step");
        rig.frame();

        dragLeft();
        AestraUI::NUIKeyEvent esc;
        esc.keyCode = AestraUI::NUIKeyCode::Escape;
        esc.pressed = true;
        rig.map->onKeyEvent(esc);
        rig.release(x - 60, y);
        rig.frame();
        check(near(level(), start), "Escape puts it back");
        check(!rig.tm.getCommandHistory().canUndo() && rig.tm.getCommandHistory().canRedo(),
              "and it was not an edit: what was undone before can still be redone");

        // Ctrl+Z or Ctrl+S with the level still under the mouse: the app settles the drag first.
        dragLeft();
        const float held = level();
        rig.vm.settleDrags();
        check(near(level(), held) && rig.tm.getCommandHistory().canUndo(), "settling keeps the level heard, as an edit");
        check(rig.tm.getCommandHistory().undo() && near(level(), start), "undo during a drag goes back to where it began");
        rig.frame();
        rig.map->onKeyEvent(esc);
        rig.release(x - 60, y);
        rig.frame();
        check(near(level(), start) && !rig.tm.getCommandHistory().canUndo(), "and letting go afterwards brings nothing old back");
        dragLeft();
        rig.vm.settleDrags();
        rig.tm.getCommandHistory().undo();
        rig.frame();
        rig.release(x - 60, y); // Ctrl+Z, then let go without another move
        rig.frame();
        check(near(level(), start) && rig.tm.getCommandHistory().canRedo(), "letting go after Ctrl+Z keeps the undo, and its redo");
        dragLeft();
        rig.vm.settleDrags();
        rig.tm.getCommandHistory().undo();
        rig.frame();
        rig.move(x - 62, y);
        check(level() > start * 0.8f, "moving on after Ctrl+Z starts from the level that came back");
        rig.map->onKeyEvent(esc);
        rig.release(x - 62, y);
        rig.frame();
        rig.vm.previewFader(lead, -20.0f);
        rig.vm.settleDrags();
        check(rig.tm.getCommandHistory().canUndo() && rig.tm.getCommandHistory().undo() &&
                  near(rig.tm.getChannelById(lead)->getVolume(), fader), "a fader being dragged settles the same way");
        rig.frame();

        const float quiet = std::pow(10.0f, -70.0f / 20.0f); // under the bottom of the drag
        rig.vm.setSendLevel(lead, send, quiet);
        rig.frame();
        rig.move(x, y);
        rig.press(x, y);
        rig.move(x + 6, y);
        rig.release(x + 6, y);
        check(std::abs(level() - quiet) < 1e-6f, "a nudge too small to change a quiet level does not silence it");
        rig.frame();

        const float faint = std::pow(10.0f, -100.0f / 20.0f); // a loaded song can hold a level under the field's own floor
        rig.vm.setSendLevel(lead, send, faint);
        rig.frame();
        rig.move(x, y);
        rig.press(x, y);
        rig.move(x + 30, y);
        rig.move(x + 90, y);
        check(level() > faint * 2.0f, "a drag brings a faint level up");
        rig.map->onKeyEvent(esc);
        rig.release(x + 90, y);
        check(level() == faint, "Escape puts back the exact level, not silence");
        rig.frame();

        rig.press(x, y);
        rig.move(x + 6, y);
        rig.move(x + 7, y + 1);
        rig.release(x + 7, y + 1);
        check(level() == faint, "a move that goes nowhere leaves a faint level alone");
        rig.frame();

        rig.move(x, y);
        rig.press(x, y);
        rig.release(x, y);
        check(rig.map->editingGain(), "a click opens the field to type in");
        rig.frame();
        check(rig.map->editingGain(), "and it stays open on the next frame");
        if (auto* field = dynamic_cast<AestraUI::NUITextInput*>(rig.map->getChildren().back().get())) field->setText("-6");
        rig.press(700, 420);
        rig.release(700, 420);
        check(near(level(), 0.501f), "-6 is typed and kept (" + std::to_string(level()) + ")");
    }

    std::cout << "[12] moving around and arranging\n";
    {
        using AestraUI::NUIMouseButton;
        Rig rig;
        const uint32_t kick = rig.add("Kick"), snare = rig.add("Snare"), bus = rig.add("Bus"), verb = rig.add("Verb"),
                       lead = rig.add("Lead"), pad = rig.add("Pad");
        rig.tm.getChannelById(kick)->setMainOutputId(bus);
        rig.tm.getChannelById(snare)->setMainOutputId(bus);
        Audio::AudioRoute to;
        to.targetChannelId = verb;
        rig.tm.getChannelById(snare)->addSend(to);
        rig.map->setOnRetargetSend([&](uint32_t id, uint64_t send, uint32_t t) { rig.vm.setSendDestination(id, send, t); });
        rig.frame();
        rig.frame();
        const auto centre = [&](uint32_t id) {
            const auto r = rig.map->boxRect(id);
            return AestraUI::NUIPoint{r.x + r.width * 0.5f, r.y + r.height * 0.5f};
        };
        const auto drag = [&](AestraUI::NUIPoint a, AestraUI::NUIPoint b, NUIMouseButton button = NUIMouseButton::Left) {
            rig.move(a.x, a.y);
            rig.press(a.x, a.y, button);
            for (int i = 1; i <= 8; ++i) rig.move(a.x + (b.x - a.x) * i / 8.0f, a.y + (b.y - a.y) * i / 8.0f);
            rig.mouse(AestraUI::NUIMouseEventType::Up, b.x, b.y, button, false, true);
            rig.frame();
        };
        const auto closeTo = [](float a, float b, float d = 6.0f) { return std::abs(a - b) <= d; };

        const auto kick0 = rig.map->boxRect(kick), bus0 = rig.map->boxRect(bus);
        drag({700, 480}, {760, 440});
        check(closeTo(rig.map->boxRect(kick).x, kick0.x + 60, 1) && closeTo(rig.map->boxRect(kick).y, kick0.y - 40, 1) &&
                  closeTo(rig.map->boxRect(bus).x, bus0.x + 60, 1),
              "dragging the background moves everything together");
        const auto at = centre(kick);
        drag(at, {at.x - 60, at.y + 40}, NUIMouseButton::Middle);
        check(closeTo(rig.map->boxRect(kick).x, kick0.x, 1) && !rig.map->arranged(), "the middle button moves the view even from a box");
        rig.mouse(AestraUI::NUIMouseEventType::Scroll, 700, 480, NUIMouseButton::None, false, false, AestraUI::NUIModifiers::Shift, 1.0f);
        check(!closeTo(rig.map->boxRect(kick).x, kick0.x, 1) && closeTo(rig.map->boxRect(kick).y, kick0.y, 1), "Shift and wheel goes sideways");
        const float before = rig.map->boxRect(kick).x;
        rig.map->setBounds({0, 40, 1300, 690});
        rig.map->onResize(1300, 690);
        rig.frame();
        check(closeTo(rig.map->boxRect(kick).x, before, 1), "a resize keeps the view the user chose");
        rig.map->setBounds({0, 40, 1366, 700});
        rig.map->onResize(1366, 700);

        const auto k = centre(kick);
        const auto snare0 = rig.map->boxRect(snare);
        drag(k, {k.x + 90, k.y + 260});
        check(closeTo(centre(kick).x, k.x + 90) && closeTo(centre(kick).y, k.y + 260), "a dragged box stays where it is let go");
        check(closeTo(rig.map->boxRect(snare).x, snare0.x, 1) && closeTo(rig.map->boxRect(snare).y, snare0.y, 1), "and the others stay put");
        check(rig.map->arranged() && rig.tm.getChannelById(kick)->routingPosition().has_value(), "its place is kept with the project");
        rig.tm.getChannelById(lead)->setMainOutputId(bus); // a new route would have reshuffled the automatic layout
        rig.frame();
        check(closeTo(centre(kick).x, k.x + 90) && closeTo(rig.map->boxRect(snare).y, snare0.y, 1), "new routing does not move placed boxes");
        bool clear = !rig.map->boxRect(lead).isEmpty();
        for (uint32_t id : {kick, snare, bus, verb}) {
            const auto a = rig.map->boxRect(lead), b = rig.map->boxRect(id);
            clear = clear && (a.right() <= b.x || b.right() <= a.x || a.bottom() <= b.y || b.bottom() <= a.y);
        }
        check(clear, "and the new box lands on a free place");

        const auto held = centre(kick);
        rig.move(held.x, held.y);
        rig.press(held.x, held.y);
        rig.move(held.x + 50, held.y - 70);
        AestraUI::NUIKeyEvent esc;
        esc.keyCode = AestraUI::NUIKeyCode::Escape;
        esc.pressed = true;
        rig.map->onKeyEvent(esc);
        rig.release(held.x + 50, held.y - 70);
        rig.frame();
        check(closeTo(centre(kick).x, held.x, 1) && closeTo(centre(kick).y, held.y, 1), "Escape puts a held box back");

        check(rig.map->isFocused(), "a press gives the map the keyboard, so F and Escape reach it");

        // Closing the map with a box in hand: it goes back, and does not stick to the pointer on the way in again.
        rig.move(held.x, held.y);
        rig.press(held.x, held.y);
        rig.move(held.x + 50, held.y - 70);
        rig.map->letGo();
        rig.move(held.x + 120, held.y - 90);
        rig.frame();
        check(closeTo(centre(kick).x, held.x, 1) && closeTo(centre(kick).y, held.y, 1), "closing the map drops a held box where it was");
        rig.release(held.x, held.y);

        // The search: R must not record and Space must not play while a name is typed.
        check(rig.map->wantsKeyFirst(true) && !rig.map->wantsKeyFirst(false), "only Escape is the map's before the app's");
        const auto& bounds = rig.map->getBounds();
        const AestraUI::NUIPoint glass{bounds.right() - 60, bounds.y + 24};
        rig.move(glass.x, glass.y);
        rig.press(glass.x, glass.y);
        rig.release(glass.x, glass.y);
        check(rig.map->wantsKeyFirst(false), "an open search has every key first");
        AestraUI::NUIKeyEvent typed;
        typed.pressed = true;
        typed.keyCode = AestraUI::NUIKeyCode::R;
        check(rig.map->onKeyEvent(typed), "R stays in the search");
        typed.keyCode = AestraUI::NUIKeyCode::Space;
        check(rig.map->onKeyEvent(typed), "so does Space");
        typed.modifiers = AestraUI::NUIModifiers::Ctrl;
        typed.keyCode = AestraUI::NUIKeyCode::Z;
        check(!rig.map->onKeyEvent(typed), "Ctrl+Z is still the app's");
        rig.map->onKeyEvent(esc);
        check(!rig.map->wantsKeyFirst(false), "Escape closes the search");

        // A box held at the edge scrolls the ground under it.
        const auto c = centre(kick);
        const float others = rig.map->boxRect(bus).y;
        rig.move(c.x, c.y);
        rig.press(c.x, c.y);
        rig.move(c.x, 400);
        rig.frame();
        rig.move(c.x, 735);
        for (int i = 0; i < 20; ++i) rig.frame();
        check(rig.map->boxRect(bus).y < others - 40 && closeTo(centre(kick).y, 735, 12), "holding a box at the edge scrolls");
        rig.release(c.x, 735);
        rig.frame();

        rig.map->tidyUp();
        rig.frame();
        check(!rig.map->arranged() && !rig.tm.getChannelById(kick)->routingPosition(), "Tidy up hands the boxes back to the layout");

        // Wires.
        const auto send = rig.map->wireMiddle(snare, verb);
        check(send.has_value(), "the send has a wire");
        if (send) drag(*send, centre(lead));
        const auto sends = rig.tm.getChannelById(snare)->getSends();
        check(sends.size() == 1 && sends[0].targetChannelId == lead, "a send's wire dropped on another box goes there");
        const auto out = rig.map->wireMiddle(kick, bus);
        const auto busBox = rig.map->boxRect(bus);
        if (out) drag(*out, {busBox.x + 60, 560});
        check(rig.tm.getChannelById(kick)->getMainOutputId() == bus, "a wire let go on empty ground stays as it was");
        if (const auto wire = rig.map->wireMiddle(kick, bus)) drag(*wire, {1310, 300});
        const uint32_t now = rig.tm.getChannelById(kick)->getMainOutputId();
        check(now == 0 || now == 0xFFFFFFFFu, "an output's wire dropped on the rail goes to Master");
        if (const auto wire = rig.map->wireMiddle(snare, lead)) drag(*wire, {1310, 300});
        check(rig.tm.getChannelById(snare)->getSends().size() == 1 &&
                  rig.tm.getChannelById(snare)->getSends()[0].targetChannelId == lead, "a send refuses the rail");

        // The list on the left takes a drop too, as its text says.
        const float ky = listRowY(rig, kick), py = listRowY(rig, pad);
        check(ky > 0 && py > 0, "Kick and Pad are listed");
        drag({60, ky}, {60, py});
        check(rig.tm.getChannelById(kick)->getMainOutputId() == pad, "a listed track dropped on another is routed into it");
        check(rig.dead == 0, "no dead track named");
    }

    std::cout << "[11] torture: random hands on a project that keeps changing\n";
    int chosen = 0;
    for (unsigned seed = 1; seed <= 40; ++seed) {
        Rig rig;
        std::mt19937 rng(seed);
        auto n = [&](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng); };
        for (int i = 0; i < 8; ++i) rig.add("T" + std::to_string(i));
        const AestraUI::NUIModifiers mods[] = {AestraUI::NUIModifiers::None, AestraUI::NUIModifiers::None,
                                               AestraUI::NUIModifiers::Alt, AestraUI::NUIModifiers::Shift};
        bool complete = true, loops = false;
        for (int step = 0; step < 4000; ++step) {
            const float x = static_cast<float>(n(-30, 1400)), y = static_cast<float>(n(0, 760));
            const auto mod = mods[n(0, 3)];
            if (auto* menu = rig.menu(); menu && n(0, 2) == 0) { // pick something in it, on whatever project is there now
                const auto& items = menu->getItems();
                if (!items.empty()) {
                    const auto item = items[static_cast<size_t>(n(0, static_cast<int>(items.size()) - 1))];
                    const auto keep = item->getSubmenu() && !item->getSubmenu()->getItems().empty()
                                          ? item->getSubmenu()->getItems()[0]
                                          : item;
                    if (keep->getOnClick()) {
                        ++chosen;
                        const bool behind = rig.stale; // a track may already be gone with no frame drawn since
                        rig.stale = true; // a menu may outlive its track; the model answers for that
                        const auto choose = keep->getOnClick();
                        choose();
                        rig.stale = behind;
                    }
                }
                continue;
            }
            switch (n(0, 13)) {
            case 0: case 1: case 2: rig.press(x, y, AestraUI::NUIMouseButton::Left, mod); break;
            case 3: rig.press(x, y, AestraUI::NUIMouseButton::Right); break;
            case 4: case 5: rig.release(x, y, mod); break;
            case 6: case 7: rig.move(x, y, mod); break;
            case 8: rig.mouse(AestraUI::NUIMouseEventType::Scroll, x, y, AestraUI::NUIMouseButton::None, false, false,
                              AestraUI::NUIModifiers::None, static_cast<float>(n(-5, 5))); break;
            case 9: if (rig.ids.size() < 24) rig.add(n(0, 9) ? "New" : std::string(300, 'w')); break;
            case 10: if (rig.ids.size() > 1) rig.remove(rig.ids[static_cast<size_t>(n(0, static_cast<int>(rig.ids.size()) - 1))]); break;
            case 11: {
                AestraUI::NUIKeyEvent k;
                const AestraUI::NUIKeyCode codes[] = {AestraUI::NUIKeyCode::F, AestraUI::NUIKeyCode::Escape,
                                                      AestraUI::NUIKeyCode::Enter, AestraUI::NUIKeyCode::Backspace};
                k.keyCode = codes[n(0, 3)];
                k.character = static_cast<char>(n(0, 127));
                k.pressed = n(0, 3) != 0;
                k.released = !k.pressed;
                k.modifiers = mod;
                rig.map->onKeyEvent(k);
                break;
            }
            case 12: rig.vm.setSelectedChannelId(n(-1, 1) < 0 ? -1 : static_cast<int32_t>(rig.ids[static_cast<size_t>(n(0, static_cast<int>(rig.ids.size()) - 1))])); break;
            default: {
                const float w = static_cast<float>(n(0, 1600)), h = static_cast<float>(n(0, 900));
                rig.map->setBounds({0, 40, w, h});
                rig.map->onResize(static_cast<int>(w), static_cast<int>(h));
            }
            }
            if (n(0, 2) == 0) {
                rig.frame();
                complete = complete && rig.map->nodeCount() + rig.map->directCount() == rig.ids.size();
            }
        }
        for (uint32_t id : rig.ids) { // follow every output; a loop never reaches the master
            uint32_t at = id;
            size_t hops = 0;
            while (at != 0 && at != RG::kMaster && at != 0xFFFFFFFFu && ++hops <= rig.ids.size())
                at = rig.tm.getChannelById(at) ? rig.tm.getChannelById(at)->getMainOutputId() : 0;
            loops = loops || hops > rig.ids.size();
        }
        check(rig.dead == 0 && complete && !loops, "seed " + std::to_string(seed) + ": every track shown once, no dead track named (" +
                                                       std::to_string(rig.dead) + "), no loop");
    }

    check(chosen > 100, "menu choices were part of it (" + std::to_string(chosen) + ")");

    std::cout << (g_failures == 0 ? "ALL PASS\n" : "FAILURES\n");
    return g_failures == 0 ? 0 : 1;
}

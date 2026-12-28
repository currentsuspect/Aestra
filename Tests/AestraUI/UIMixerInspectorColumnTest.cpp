// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// V81-R2, FD-25 and FD-28 point 6: the mixer inspector is one column, no tabs. Output, inserts, sends and input
// sit on one page; a bus lists what feeds it; "Show in routing graph" replaces the minimap's double-click; the
// master has no trim, sends or input. Real TrackManager, MixerViewModel and UIMixerInspector; no pixels.

#include "MixerViewModel.h"
#include "UIMixerInspector.h"
#include "PluginBrowserPanel.h"
#include "NUIContextMenu.h"
#include "UISendCard.h"
#include "Commands/SendToNewReturnCommand.h"

#include "Core/AudioGraph.h"
#include "Core/ChannelSlotMap.h"
#include "Models/TrackManager.h"

#include <chrono>
#include <thread>
#include <cmath>
#include "Plugin/PluginManager.h"

#include <iostream>
#include <memory>
#include <string>

using namespace Aestra;

namespace {

int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << "  " << (ok ? "PASS " : "FAIL ") << what << "\n";
    if (!ok)
        ++g_failures;
}

AestraUI::NUIMouseEvent press(const AestraUI::NUIRect& r) {
    AestraUI::NUIMouseEvent e;
    e.type = AestraUI::NUIMouseEventType::Down;
    e.button = AestraUI::NUIMouseButton::Left;
    e.pressed = true;
    e.position = {r.x + r.width * 0.5f, r.y + r.height * 0.5f};
    return e;
}

} // namespace

int main() {
    Audio::TrackManager tm;
    auto* kick = tm.addChannel("Kick");
    auto* snare = tm.addChannel("Snare");
    auto* bus = tm.addChannel("Drum Bus");
    auto* verb = tm.addChannel("Reverb");
    kick->setMainOutputId(bus->getChannelId());
    snare->setMainOutputId(bus->getChannelId());
    Audio::AudioRoute send;
    send.targetChannelId = verb->getChannelId();
    send.gain = 0.5f;
    kick->addSend(send);
    tm.buildAndShareSlotMap();
    MixerViewModel vm;
    vm.syncFromEngine(tm, *tm.getChannelSlotMapShared());

    AestraUI::UIMixerInspector inspector(&vm);
    inspector.setBounds({1000, 100, 236, 700});
    inspector.onResize(236, 700);

    auto select = [&](uint32_t id) {
        vm.setSelectedChannelId(static_cast<int32_t>(id));
        inspector.onResize(236, 700);
    };

    std::cout << "[1] a track shows output, inserts, sends and input in one column\n";
    {
        select(kick->getChannelId());
        check(inspector.trimBarVisible(), "trim is there");
        check(!inspector.showInGraphRect().isEmpty(), "the routing graph link is there");
        check(!inspector.addSendRect().isEmpty(), "Add Send is on the same page (no tab to switch to)");
        check(inspector.fedByNames().empty(), "a plain track is fed by nothing");
        check(inspector.viewportRect().height > 100.0f, "there is room for the column");
    }

    std::cout << "[2] a bus lists what feeds it\n";
    {
        select(bus->getChannelId());
        const auto fed = inspector.fedByNames();
        check(fed.size() == 2 && fed[0] == "Kick" && fed[1] == "Snare", "Kick and Snare, in channel order");
    }

    std::cout << "[3] the master has no trim, sends or input\n";
    {
        select(0);
        check(!inspector.trimBarVisible(), "no trim bar");
        check(inspector.addSendRect().isEmpty(), "no Add Send");
        check(!inspector.showInGraphRect().isEmpty(), "but the graph link is still offered");
    }

    std::cout << "[4] the link opens the routing graph for this channel\n";
    {
        select(kick->getChannelId());
        uint32_t asked = 0;
        inspector.onShowRoutingGraph = [&](uint32_t id) { asked = id; };
        inspector.onMouseEvent(press(inspector.showInGraphRect()));
        check(asked == kick->getChannelId(), "clicking it reports the selected channel");
    }

    std::cout << "[5] the column scrolls as one when it is taller than the panel\n";
    {
        inspector.setBounds({1000, 100, 236, 300});
        inspector.onResize(236, 300);
        check(inspector.maxScrollOffset() > 50.0f, "a short panel can scroll (max " + std::to_string(inspector.maxScrollOffset()) + ")");
        AestraUI::NUIMouseEvent wheel;
        wheel.type = AestraUI::NUIMouseEventType::Scroll;
        wheel.wheelDelta = -3.0f;
        wheel.position = {1100, 300};
        const float before = inspector.scrollOffset();
        inspector.onMouseEvent(wheel);
        for (int i = 0; i < 40; ++i)
            inspector.onUpdate(0.016);
        check(inspector.scrollOffset() > before, "the wheel scrolls it");
        inspector.setActiveTab(AestraUI::UIMixerInspector::Tab::Sends);
        for (int i = 0; i < 60; ++i)
            inspector.onUpdate(0.016);
        inspector.onResize(236, 300);
        check(inspector.scrollOffset() > 0.0f, "asking for the Sends section scrolls to it");
        inspector.setBounds({1000, 100, 236, 700});
        inspector.onResize(236, 700);
    }

    std::cout << "[6] sends are one line each and open in place\n";
    {
        select(kick->getChannelId());
        check(inspector.sendRowCount() == 1, "one send, one row");
        check(inspector.expandedSend() == -1 && !inspector.sendCardVisible(0), "closed: no card");
        const auto row = inspector.sendRowRect(0);
        check(row.height > 20.0f && row.height < 40.0f, "a row is one line high (" + std::to_string(row.height) + ")");
        inspector.onMouseEvent(press(row));
        check(inspector.expandedSend() == 0, "clicking the row opens it");
        inspector.onResize(236, 700);
        check(inspector.sendCardVisible(0), "and its full card shows right below");
        inspector.onMouseEvent(press(inspector.sendRowRect(0)));
        check(inspector.expandedSend() == -1, "clicking again closes it");
        select(snare->getChannelId());
        check(inspector.sendRowCount() == 0, "a channel with no sends has no rows");
    }

    std::cout << "[9] a long chain is shown whole and reached by scrolling the column (owner, 13 Dec: stuck at 8)\n";
    {
        select(kick->getChannelId());
        auto rack = inspector.getEffectRack();
        for (int i = 0; i < 12; ++i) {
            AestraUI::EffectChainRack::EffectSlotInfo info;
            info.name = "Insert " + std::to_string(i + 1);
            info.isEmpty = false;
            rack->setSlot(i, info);
        }
        inspector.onResize(236, 700);
        const int rows = rack->visibleRowCount();
        check(rows >= 12, "the rack has a row for each of the 12 inserts");
        check(std::fabs(rack->getBounds().height - AestraUI::EffectChainRack::heightForRows(rows)) < 0.5f,
              "the rack is as tall as all its rows: no inner scroll the column's wheel would swallow");
    }

    std::cout << "[10] each send's card edits that send, and only that send (22 Dec: rows were taken for send ids)\n";
    {
        Audio::TrackManager project;
        const uint32_t src = project.addChannel("Vocal")->getChannelId();
        const uint32_t hall = project.addChannel("Hall")->getChannelId();
        const uint32_t echo = project.addChannel("Echo")->getChannelId();
        const uint32_t pad = project.addChannel("Pad")->getChannelId();
        MixerViewModel model;
        model.setTrackManager(&project);
        model.setCommandHistory(&project.getCommandHistory());
        auto root = std::make_shared<AestraUI::NUIComponent>();
        root->setBounds({0, 0, 1366, 900});
        auto panel = std::make_shared<AestraUI::UIMixerInspector>(&model);
        root->addChild(panel);
        const auto sync = [&]() {
            project.buildAndShareSlotMap();
            model.syncFromEngine(project, *project.getChannelSlotMapShared());
            panel->setBounds({1000, 20, 236, 860});
            panel->onResize(236, 860);
        };
        sync();
        model.setSelectedChannelId(static_cast<int32_t>(src));
        sync();

        const auto click = [&](const AestraUI::NUIRect& r) {
            auto e = press(r);
            panel->onMouseEvent(e);
            e.type = AestraUI::NUIMouseEventType::Up;
            e.pressed = false;
            e.released = true;
            panel->onMouseEvent(e);
        };
        const auto menu = [&]() -> AestraUI::NUIContextMenu* {
            for (const auto& c : root->getChildren())
                if (auto* m = dynamic_cast<AestraUI::NUIContextMenu*>(c.get()); m && m->isVisible()) return m;
            return nullptr;
        };
        const auto choose = [&](const std::string& text) {
            auto* m = menu();
            if (!m) return false;
            for (const auto& item : m->getItems())
                if (item->getText() == text && item->isEnabled() && item->getOnClick()) {
                    const auto pick = item->getOnClick();
                    m->hide();
                    pick();
                    return true;
                }
            return false;
        };
        const auto sends = [&]() { return project.getChannelById(src)->getSends(); };

        click(panel->addSendRect());
        check(menu() != nullptr && sends().empty(), "Add a send asks where to, and adds nothing until told");
        check(choose("Echo") && sends().size() == 1 && sends()[0].targetChannelId == echo, "the send goes to the channel picked");
        check(std::fabs(sends()[0].gain - 0.25f) < 1e-4f, "at -12 dB");
        check(panel->expandedSend() == 0 && panel->sendCard(), "and opens, ready to set");
        sync();
        click(panel->addSendRect());
        choose("Hall");
        sync();
        check(sends().size() == 2 && sends()[1].targetChannelId == hall && panel->expandedSend() == 1, "a second send, to Hall");

        // The second send's card: only the second changes.
        click(AestraUI::NUIRect{panel->sendCard()->tapRect().x, panel->sendCard()->tapRect().y, 20, 20});
        check(sends()[0].postFader && !sends()[1].postFader, "Pre on the second card changes the second send");
        // The first send's card: only the first changes.
        click(panel->sendRowRect(0));
        check(panel->expandedSend() == 0, "the first row opens the first send");
        const auto kind = panel->sendCard()->kindRect();
        click({kind.right() - 20, kind.y, 20, kind.height});
        check(sends()[0].sidechainOnly && !sends()[1].sidechainOnly, "Sidechain on the first card changes the first send");
        project.getCommandHistory().undo();
        sync();
        check(!sends()[0].sidechainOnly, "one undo puts it back");

        // A level drag: heard on the way, one undo step.
        const auto level = panel->sendCard()->levelRect();
        const size_t steps = project.getCommandHistory().getUndoStack().size();
        auto e = press(level);
        panel->onMouseEvent(e);
        e.type = AestraUI::NUIMouseEventType::Move;
        e.button = AestraUI::NUIMouseButton::None;
        e.pressed = false;
        for (int i = 0; i < 10; ++i) {
            e.position.x += 1.0f;
            panel->onMouseEvent(e);
        }
        const float heard = sends()[0].gain;
        check(heard > 0.3f, "the drag is heard while it moves (" + std::to_string(heard) + ")");
        e.type = AestraUI::NUIMouseEventType::Up;
        e.button = AestraUI::NUIMouseButton::Left;
        e.released = true;
        panel->onMouseEvent(e);
        check(std::fabs(sends()[0].gain - heard) < 1e-4f, "and stays where it was let go");
        check(project.getCommandHistory().getUndoStack().size() == steps + 1, "one undo step for the whole drag");
        project.getCommandHistory().undo();
        sync();
        check(std::fabs(sends()[0].gain - 0.25f) < 1e-4f, "undo goes back to where the drag began");

        // Settled and undone with the button still down (review, #1709): moving on must not bring the level back.
        const auto moveBy = [&](auto& move, float dx) {
            move.type = AestraUI::NUIMouseEventType::Move;
            move.button = AestraUI::NUIMouseButton::None;
            move.pressed = false;
            move.position.x += dx;
            panel->onMouseEvent(move);
        };
        const auto notADoubleClick = [] {
            std::this_thread::sleep_for(std::chrono::milliseconds(AestraUI::NUIDoubleClickTracker::kDoubleClickMs + 50));
        };
        notADoubleClick();
        auto held = press(level);
        panel->onMouseEvent(held);
        moveBy(held, 10.0f);
        model.settleDrags();
        project.getCommandHistory().undo();
        sync();
        check(std::fabs(panel->sendCard()->shownLevelDb() + 12.04f) < 0.01f, "the bar shows the level put back before the mouse moves");
        moveBy(held, 1.0f);
        moveBy(held, 1.0f);
        check(std::fabs(sends()[0].gain - 0.25f) < 1e-4f, "a level undone mid-drag stays undone");
        held.type = AestraUI::NUIMouseEventType::Up;
        held.button = AestraUI::NUIMouseButton::Left;
        held.released = true;
        panel->onMouseEvent(held);
        check(std::fabs(sends()[0].gain - 0.25f) < 1e-4f, "also after the release");
        notADoubleClick();
        auto again = press(level);
        panel->onMouseEvent(again);
        moveBy(again, 10.0f);
        check(sends()[0].gain > 0.3f, "and the next drag works");
        model.settleDrags();
        project.getCommandHistory().undo();
        again.type = AestraUI::NUIMouseEventType::Up;
        again.button = AestraUI::NUIMouseButton::Left;
        again.released = true;
        panel->onMouseEvent(again);
        sync();

        // Escape on a fader puts back exactly what was there, even a level below the fader's own range.
        auto* strip = project.getChannelById(src);
        const float before = strip->getVolume();
        strip->setVolume(1e-5f);
        const size_t edits = project.getCommandHistory().getUndoStack().size();
        model.previewFader(src, -6.0f);
        model.cancelFader();
        check(strip->getVolume() == 1e-5f && project.getCommandHistory().getUndoStack().size() == edits,
              "a cancelled fader drag is no edit, even from -100 dB");
        strip->setVolume(before);

        // Redo with a fader and a send still held: they go back, and what could be redone is still there.
        auto& history = project.getCommandHistory();
        check(history.canRedo(), "there is something to redo");
        model.previewFader(src, -6.0f);
        model.previewSendLevel(src, sends()[0].sendId, 0.9f);
        model.dropDrags();
        check(history.canRedo() && std::fabs(strip->getVolume() - before) < 1e-6f && std::fabs(sends()[0].gain - 0.25f) < 1e-4f,
              "a held level does not cost the redo list");

        // An autosave can copy a level that Escape then takes back: the next one has to run (review, #1718).
        int copies = 0;
        const auto counting = model.projectModified.subscribe([&copies] { ++copies; });
        const auto takenBack = [&] {
            copies = 0;
            model.previewSendLevel(src, sends()[0].sendId, 0.9f);
            model.cancelSendLevel();
            model.previewFader(src, -6.0f);
            model.cancelFader();
            return copies;
        };
        project.setModified(true);
        check(takenBack() == 2, "a drag taken back is copied again by the autosave");
        project.setModified(false);
        check(takenBack() == 0 && !project.isModified(), "and does not make a saved project unsaved");

        // A save with a send still under the mouse: the level is kept, and the drag goes on (review, #1718).
        notADoubleClick();
        const auto stepsBefore = history.getUndoStack().size();
        auto saving = press(level);
        panel->onMouseEvent(saving);
        moveBy(saving, 10.0f);
        const float saved = sends()[0].gain;
        model.settleDrags(true);
        check(history.getUndoStack().size() == stepsBefore + 1, "a save keeps the level heard, as an edit");
        model.dropDrags();
        check(!history.canRedo() && model.dragsLevel(src, sends()[0].sendId) && sends()[0].gain == saved,
              "Ctrl+Y with nothing to redo leaves the drag alone");
        moveBy(saving, 10.0f);
        check(sends()[0].gain > saved + 1e-3f, "and the bar still follows the mouse");
        saving.type = AestraUI::NUIMouseEventType::Up;
        saving.button = AestraUI::NUIMouseButton::Left;
        saving.released = true;
        panel->onMouseEvent(saving);
        history.undo();
        history.undo();
        sync();
        check(std::fabs(sends()[0].gain - 0.25f) < 1e-4f, "two undos go back to where it was");

        click(panel->sendCard()->destinationRect());
        check(choose("Pad") && sends()[0].targetChannelId == pad && sends()[1].targetChannelId == hall, "the destination list moves this send");
        click(panel->sendCard()->removeRect());
        sync();
        check(sends().size() == 1 && sends()[0].targetChannelId == hall && panel->expandedSend() == -1, "Remove send removes this one");

        click(panel->addSidechainRect());
        choose("Pad");
        sync();
        check(sends().size() == 2 && sends()[1].sidechainOnly && sends()[1].targetChannelId == pad, "Add a sidechain asks too");
    }

    std::cout << "[11] a send to a new return is one undo step\n";
    {
        Audio::TrackManager project;
        const uint32_t src = project.addChannel("Vocal")->getChannelId();
        const auto make = std::make_shared<Audio::SendToNewReturnCommand>(project, src, "Return 1", 0.25f);
        const size_t channels = project.getChannelCount();
        project.getCommandHistory().pushAndExecute(make);
        const uint32_t made = make->getCreatedChannelId();
        const auto sends = [&]() { return project.getChannelById(src)->getSends(); };
        check(made != 0 && project.getChannelCount() == channels + 1 && sends().size() == 1 && sends()[0].targetChannelId == made,
              "the channel and the send into it");
        project.getCommandHistory().undo();
        check(project.getChannelCount() == channels && sends().empty(), "one undo takes both away");
        project.getCommandHistory().redo();
        check(project.getChannelCount() == channels + 1 && sends().size() == 1 && sends()[0].targetChannelId == made,
              "redo brings back the same channel");
    }

    std::cout << (g_failures == 0 ? "ALL PASS\n" : "FAILURES\n");
    return g_failures == 0 ? 0 : 1;
}

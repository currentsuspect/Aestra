// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// FD-28 point 3, "the strip says what it does": a mixer strip names its inserts (on / bypassed) and its output
// (by name and colour), instead of an FX count and a channel number.
//
// Real TrackManager, real MixerViewModel, real UIMixerStrip: the strip is built the way the panel builds it,
// updated once, and what it would draw is read back from its parts.

#include "MixerViewModel.h"
#include "UIMixerInsertList.h"
#include "UIMixerStrip.h"
#include "UIOutputChip.h"
#include "NUIContextMenu.h"

#include "Core/ChannelSlotMap.h"
#include "Models/MeterSnapshot.h"
#include "Core/AudioGraph.h"
#include "Models/TrackManager.h"
#include "Plugin/EffectChain.h"
#include "Plugin/PluginManager.h"
#include "Plugin/SamplerPlugin.h"

#include <cmath>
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

Audio::PluginInstancePtr makeSampler() {
    auto plugin = std::make_shared<Audio::Plugins::SamplerPlugin>();
    plugin->initialize(48000.0, 512);
    return plugin;
}

} // namespace

int main() {
    Audio::TrackManager tm;
    Audio::MixerChannel* drums = tm.addChannel("Drums");
    Audio::MixerChannel* bus = tm.addChannel("Drum Bus");
    Audio::MixerChannel* lone = tm.addChannel("Lone");
    if (!drums || !bus || !lone) {
        std::cerr << "[FAIL] setup\n";
        return 1;
    }
    drums->setMainOutputId(bus->getChannelId());
    drums->getEffectChain().insertPlugin(0, makeSampler());
    drums->getEffectChain().insertPlugin(1, makeSampler());
    drums->getEffectChain().setSlotBypassed(1, true);

    tm.buildAndShareSlotMap();
    auto slotMap = tm.getChannelSlotMapShared();
    MixerViewModel vm;
    vm.syncFromEngine(tm, *slotMap);

    auto makeStrip = [&](uint32_t id) {
        auto strip = std::make_shared<AestraUI::UIMixerStrip>(id, 1, &vm, tm.getMeterSnapshots(), tm.getContinuousParams());
        strip->setBounds({0, 0, 110, 560});
        strip->onUpdate(0.016);
        return strip;
    };

    std::cout << "[1] a routed channel names its output\n";
    {
        auto strip = makeStrip(drums->getChannelId());
        const auto* chip = strip->outputChip();
        check(chip && chip->isVisible(), "the strip has an output chip");
        check(chip && chip->label() == "Drum Bus", "the chip names the bus it goes to, not a number: '" +
                                                          (chip ? chip->label() : std::string("<none>")) + "'");
        check(chip && !chip->isDimmed(), "a live route is not dimmed");
    }

    std::cout << "[2] a channel on the master says so\n";
    {
        auto strip = makeStrip(lone->getChannelId());
        const auto* chip = strip->outputChip();
        check(chip && chip->label() == "Master", "an unrouted channel reads 'Master'");
    }

    std::cout << "[3] the insert chain is listed by name, bypassed ones kept\n";
    {
        auto strip = makeStrip(drums->getChannelId());
        const auto* list = strip->insertList();
        check(list && list->rows().size() == 2, "two inserts are listed (empty slots are not)");
        check(list && list->rows().size() == 2 && !list->rows()[0].name.empty() && !list->rows()[0].bypassed,
              "the first is named and on");
        check(list && list->rows().size() == 2 && list->rows()[1].bypassed, "the second is listed as bypassed");
    }
    {
        auto strip = makeStrip(lone->getChannelId());
        const auto* list = strip->insertList();
        check(list && list->rows().empty(), "a channel with no inserts lists none (it shows the quiet + Add an effect row)");
    }

    std::cout << "[4] the master has no output chip\n";
    {
        auto strip = makeStrip(0);
        check(strip->outputChip() && !strip->outputChip()->isVisible(), "the master strip hides the chip");
    }

    std::cout << "[5] the list folds rows that do not fit\n";
    {
        AestraUI::UIMixerInsertList list;
        list.setBounds({0, 0, 100, AestraUI::UIMixerInsertList::heightForRows(3)});
        check(list.visibleRowCapacity() == 3, "three rows of height hold three rows");
        list.setBounds({0, 0, 100, AestraUI::UIMixerInsertList::heightForRows(1)});
        check(list.visibleRowCapacity() == 1, "one row of height holds one");

        // The plugin finder hangs from the rows the list draws, not from its whole box: an empty chain in a
        // three-row box draws one "+ insert" row, and the finder used to open two empty rows below it.
        list.setBounds({10, 50, 100, AestraUI::UIMixerInsertList::heightForRows(3)});
        const auto invite = list.drawnRowsBounds();
        check(invite.y == 50.0f && invite.height == AestraUI::UIMixerInsertList::kChipH,
              "an empty chain's drawn rows are its one + insert row");
        list.setRows({{"EQ", false}, {"Comp", false}});
        check(list.drawnRowsBounds().bottom() == 50.0f + AestraUI::UIMixerInsertList::kRowH + AestraUI::UIMixerInsertList::kChipH,
              "two inserts draw two rows");
        list.setRows({{"A", false}, {"B", false}, {"C", false}, {"D", false}, {"E", false}});
        check(list.drawnRowsBounds().bottom() == 50.0f + 2.0f * AestraUI::UIMixerInsertList::kRowH + AestraUI::UIMixerInsertList::kChipH,
              "an overflowing chain draws as many rows as fit, the last being + N more");
        // With room for one row, two inserts draw that one row with "+1" inside it. A "+1 more" row under it (#1512)
        // fell outside the list onto the strip's pan control (QA, 19 Dec 2026): the list never draws past its box.
        list.setBounds({10, 50, 100, AestraUI::UIMixerInsertList::heightForRows(1)});
        list.setRows({{"A", false}, {"B", false}});
        check(list.drawnRowsBounds().bottom() == 50.0f + AestraUI::UIMixerInsertList::kChipH,
              "a one-row list that overflows draws one row, the count inside it");
        check(list.drawnRowsBounds().bottom() <= list.getBounds().bottom(), "and never past its own box");
        list.setRows({});
        list.setBounds({0, 0, 100, AestraUI::UIMixerInsertList::heightForRows(1)});
        bool clicked = false;
        list.onClicked = [&] { clicked = true; };
        AestraUI::NUIMouseEvent down;
        down.type = AestraUI::NUIMouseEventType::Down;
        down.position = {50, 10}; // on "+ insert" (centred): only the words answer, not the whole row (owner, 13 Dec)
        down.button = AestraUI::NUIMouseButton::Left;
        down.pressed = true;
        AestraUI::NUIMouseEvent up = down;
        up.type = AestraUI::NUIMouseEventType::Up;
        up.pressed = false;
        up.released = true;
        list.onMouseEvent(down);
        list.onMouseEvent(up);
        check(clicked, "a click on the list reports to its owner");
    }

    std::cout << "[6] a channel's role follows the routing\n";
    {
        Audio::TrackManager rt;
        auto* a = rt.addChannel("A");
        auto* b = rt.addChannel("Bus");
        auto* c = rt.addChannel("Reverb");
        auto* d = rt.addChannel("Plain");
        a->setMainOutputId(b->getChannelId());
        Audio::AudioRoute send;
        send.targetChannelId = c->getChannelId();
        send.gain = 0.5f;
        d->addSend(send);
        rt.buildAndShareSlotMap();
        MixerViewModel rvm;
        rvm.syncFromEngine(rt, *rt.getChannelSlotMapShared());
        using Role = ChannelViewModel::Role;
        check(rvm.getChannelById(b->getChannelId())->role == Role::Bus, "a channel others route into is a Bus");
        check(rvm.getChannelById(c->getChannelId())->role == Role::Return, "a channel that receives sends is a Return");
        check(rvm.getChannelById(a->getChannelId())->role == Role::Track && rvm.getChannelById(d->getChannelId())->role == Role::Track,
              "the rest are plain tracks");
    }

    std::cout << "[7] peak since reset keeps the highest peak until it is reset\n";
    {
        Audio::MeterSnapshotBuffer snaps;
        auto* ch = vm.getChannelById(drums->getChannelId());
        snaps.writeLevels(static_cast<int>(ch->slotIndex), 0.5f, 0.25f, 0.2f, 0.2f, 0.0f, 0.0f, 0.0f);
        vm.updateMeters(snaps, 0.016);
        const float first = ch->peakSinceResetDb;
        check(std::fabs(first - (-6.02f)) < 0.1f, "reads the loudest side (-6 dB)");
        snaps.writeLevels(static_cast<int>(ch->slotIndex), 0.1f, 0.1f, 0.05f, 0.05f, 0.0f, 0.0f, 0.0f);
        for (int i = 0; i < 200; ++i)
            vm.updateMeters(snaps, 0.016);
        check(std::fabs(ch->peakSinceResetDb - first) < 1e-4f, "stays after the signal falls away");
        vm.resetPeaks();
        check(ch->peakSinceResetDb <= MixerMath::DB_MIN + 0.01f, "resetPeaks clears it");
    }

    std::cout << "[8] the strip lists its sends and shows pan as a bar\n";
    {
        Audio::TrackManager st;
        auto* src = st.addChannel("Src");
        auto* verb = st.addChannel("Verb");
        Audio::AudioRoute send;
        send.targetChannelId = verb->getChannelId();
        send.gain = 0.5f;
        src->addSend(send);
        st.buildAndShareSlotMap();
        MixerViewModel svm;
        svm.syncFromEngine(st, *st.getChannelSlotMapShared());
        st.getContinuousParams()->setPan(svm.getChannelById(src->getChannelId())->slotIndex, -0.4f);
        svm.syncFromEngine(st, *st.getChannelSlotMapShared());
        AestraUI::UIMixerStrip strip(src->getChannelId(), 1, &svm, st.getMeterSnapshots(), st.getContinuousParams());
        strip.setBounds({0, 0, 96, 640});
        strip.onUpdate(0.016);
        const auto* sends = strip.sendList();
        check(sends && sends->rows().size() == 1 && sends->rows()[0].name == "Verb" &&
                  std::fabs(sends->rows()[0].levelDb - (-6.02f)) < 0.1f && !sends->rows()[0].sidechain,
              "one send, to Verb, at -6 dB");
        check(strip.panBar() && std::fabs(strip.panBar()->value() - (-0.4f)) < 1e-4f, "the pan bar follows the channel's pan");
        check(strip.meterBarsRect().width >= 18.0f && strip.meterBarsRect().height > 100.0f, "the meters have room (18 px wide, tall)");
    }

    std::cout << "[9] the colour mark is a 2px line at the top and the name sits under it, every density, channels, buses and the master (owner, 13 Dec)\n";
    {
        auto strip = makeStrip(drums->getChannelId());
        for (const auto density : {AestraUI::MixerDensity::Wide, AestraUI::MixerDensity::Normal, AestraUI::MixerDensity::Narrow}) {
            for (const float h : {452.0f, 560.0f}) {
                strip->setBounds({0, 0, 96, h});
                strip->setDensity(density);
                const auto name = strip->nameRect();
                const std::string at = "density " + std::to_string(static_cast<int>(density)) + ", " + std::to_string(static_cast<int>(h)) + "px";
                check(std::fabs(strip->markHeight() - 2.0f) < 0.01f, at + ": the mark is 2px");
                check(name.height > 0.0f && name.y >= strip->markHeight(), at + ": the name sits under the line, not on it");
            }
        }
        auto busStrip = makeStrip(bus->getChannelId());
        busStrip->setBounds({0, 0, 96, 452});
        check(std::fabs(busStrip->markHeight() - 2.0f) < 0.01f, "a bus follows the same rule as a channel");
        auto master = makeStrip(0);
        master->setBounds({0, 0, 120, 600});
        check(std::fabs(master->markHeight() - 2.0f) < 0.01f && master->nameRect().y >= 2.0f, "the master too");
    }

    std::cout << "[10] the master in a short mixer: readings give way before the fader, and never sit on it (22 Dec)\n";
    {
        auto master = makeStrip(0);
        bool apart = true, usable = true;
        for (int h = 190; h <= 700; h += 5) {
            master->setBounds({0, 0, 146, static_cast<float>(h)});
            const auto fader = master->faderBounds();
            const auto& readings = master->masterReadingsRect();
            if (readings.height > 0.0f && (fader.bottom() > readings.y || readings.bottom() > static_cast<float>(h))) apart = false;
            if (fader.height < 80.0f || fader.bottom() > static_cast<float>(h)) usable = false;
        }
        check(apart, "the fader ends above the readings at every height");
        check(usable, "the fader keeps room to move at every height the mixer allows");
        master->setBounds({0, 0, 146, 196});
        const float shortest = master->masterReadingsRect().height;
        master->setBounds({0, 0, 146, 600});
        check(master->masterReadingsRect().height > shortest && master->masterReadingsRect().height > 90.0f, "a tall mixer shows every reading");
    }

    std::cout << "[11] a click on \"to Master\" opens the list of places the channel can go (owner, 27 Dec)\n";
    {
        auto strip = makeStrip(lone->getChannelId());
        const auto b = strip->outputChip()->getBounds();
        AestraUI::NUIMouseEvent e;
        e.position = {b.x + b.width * 0.5f, b.y + b.height * 0.5f};
        e.button = AestraUI::NUIMouseButton::Left;
        e.type = AestraUI::NUIMouseEventType::Down;
        e.pressed = true;
        strip->onMouseEvent(e);
        e.type = AestraUI::NUIMouseEventType::Up;
        e.pressed = false;
        e.released = true;
        strip->onMouseEvent(e);
        std::shared_ptr<AestraUI::NUIContextMenu> menu;
        for (const auto& child : strip->getChildren())
            if (auto m = std::dynamic_pointer_cast<AestraUI::NUIContextMenu>(child)) menu = m;
        check(menu && menu->isVisible(), "the click opens a list");
        std::shared_ptr<AestraUI::NUIContextMenuItem> master, toBus;
        for (const auto& item : menu ? menu->getItems() : std::vector<std::shared_ptr<AestraUI::NUIContextMenuItem>>{}) {
            if (item->getText() == "Master") master = item;
            if (item->getText() == "Drum Bus") toBus = item;
        }
        check(master && master->isChecked(), "Master is ticked, where it goes now");
        check(toBus && !toBus->isChecked(), "the bus is offered");
        if (toBus) toBus->getOnClick()();
        check(vm.getChannelById(lone->getChannelId())->mainOutputId == bus->getChannelId(), "picking the bus sends the channel there");
        strip->onUpdate(0.016);
        check(strip->outputChip()->label() == "Drum Bus", "and the strip names it");
    }

    std::cout << (g_failures == 0 ? "ALL PASS\n" : "FAILURES\n");
    return g_failures == 0 ? 0 : 1;
}

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// The mixer's plugin finder (Palette) answers the keyboard without leaving its search field: the best match is
// selected as soon as there is one, arrows move the selection (skipping section headers), Enter inserts it, Tab
// opens the full list with the search, Esc closes. Spec 1 item 4b, redone for Palette (2026-11-29).

#include "../../AestraUI/Base/NUITextInput.h"
#include "../../AestraUI/Helpers/MixerPluginListPolicy.h"
#include "../../AestraUI/Widgets/UIMixerPluginDropdown.h"
#include "../Support/NullRenderer.h"

#include <iostream>
#include <string>
#include <utility>
#include <vector>

using namespace AestraUI;

namespace {

int g_failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << "\n";
        ++g_failures;
    }
}

Aestra::Components::MixerPluginEntry entry(const char* id, const char* name, const char* category) {
    Aestra::Components::MixerPluginEntry e;
    e.id = id;
    e.name = name;
    e.category = category;
    e.typeName = "Effect";
    e.vendor = "Aestra Studios";
    e.format = "Internal";
    return e;
}

std::vector<Aestra::Components::MixerPluginEntry> catalog() {
    return {entry("comp", "Comp", "Dynamics"), entry("delay", "Delay", "Delay"), entry("eq", "EQ", "Equalizer"),
            entry("verb", "Verb", "Reverb")};
}

NUIKeyEvent keyDown(NUIKeyCode code) {
    NUIKeyEvent e;
    e.keyCode = code;
    e.pressed = true;
    return e;
}

NUITextInput* findSearchInput(UIMixerPluginDropdown& menu) {
    for (const auto& child : menu.getChildren()) {
        if (auto* input = dynamic_cast<NUITextInput*>(child.get())) {
            return input;
        }
    }
    return nullptr;
}

// A fresh install (nothing used yet) lists Aestra's own, by name: [Aestra] Comp Delay EQ Verb [hint].
void showMenu(UIMixerPluginDropdown& menu) {
    menu.setPluginEntries(catalog());
    menu.showAt(NUIRect(0.0f, 0.0f, 100.0f, 30.0f), 800.0f, 0.0f);
}

} // namespace

int main() {
    {
        UIMixerPluginDropdown menu;
        std::vector<std::pair<std::string, std::string>> loaded;
        menu.onPluginSelected = [&loaded](const std::string& id, const std::string& name) {
            loaded.emplace_back(id, name);
        };
        showMenu(menu);
        NUITextInput* search = findSearchInput(menu);
        expect(search != nullptr, "dropdown exposes its search field");
        search->onKeyEvent(keyDown(NUIKeyCode::Enter));
        expect(loaded.size() == 1 && loaded.back().first == "comp",
               "Enter on open inserts the first plugin: it is selected");
    }

    {
        UIMixerPluginDropdown menu;
        std::vector<std::string> loaded;
        menu.onPluginSelected = [&loaded](const std::string& id, const std::string&) { loaded.push_back(id); };
        showMenu(menu);
        NUITextInput* search = findSearchInput(menu);
        search->onKeyEvent(keyDown(NUIKeyCode::Down));
        search->onKeyEvent(keyDown(NUIKeyCode::Down));
        search->onKeyEvent(keyDown(NUIKeyCode::Enter));
        expect(loaded.size() == 1 && loaded.back() == "eq", "Down, Down, Enter inserts the third plugin");
    }

    {
        UIMixerPluginDropdown menu;
        std::vector<std::string> loaded;
        menu.onPluginSelected = [&loaded](const std::string& id, const std::string&) { loaded.push_back(id); };
        showMenu(menu);
        NUITextInput* search = findSearchInput(menu);
        for (int i = 0; i < 10; ++i)
            search->onKeyEvent(keyDown(NUIKeyCode::Down));
        search->onKeyEvent(keyDown(NUIKeyCode::Enter));
        expect(loaded.size() == 1 && loaded.back() == "verb",
               "Down clamps at the last plugin (the hint is not selectable)");
        loaded.clear();
        showMenu(menu);
        search->onKeyEvent(keyDown(NUIKeyCode::Up));
        search->onKeyEvent(keyDown(NUIKeyCode::Enter));
        expect(loaded.size() == 1 && loaded.back() == "comp",
               "Up clamps at the first plugin (the header is not selectable)");
    }

    {
        // Type, Enter: the best match is selected as the results change.
        UIMixerPluginDropdown menu;
        std::vector<std::string> loaded;
        menu.onPluginSelected = [&loaded](const std::string& id, const std::string&) { loaded.push_back(id); };
        showMenu(menu);
        NUITextInput* search = findSearchInput(menu);
        search->setText("ver");
        search->onKeyEvent(keyDown(NUIKeyCode::Enter));
        expect(loaded.size() == 1 && loaded.back() == "verb", "typing 'ver' then Enter inserts Verb");
    }

    {
        // Host-faithful teardown: the host's onDismissed removes the menu and
        // drops its last reference while Enter is still on the stack. Before
        // the fix, activateSelected read item.id/item.name after dismiss()
        // destroyed them (live SIGSEGV hashing the id in
        // PluginManager::createInstanceById).
        auto root = std::make_shared<NUIComponent>();
        auto menu = std::make_shared<UIMixerPluginDropdown>();
        std::vector<std::pair<std::string, std::string>> loaded;
        std::vector<std::string> used;
        menu->onPluginSelected = [&loaded](const std::string& id, const std::string& name) {
            loaded.emplace_back(id, name);
        };
        menu->setPicksSource({nullptr, [&used](const std::string& id) { used.push_back(id); }});
        menu->onDismissed = [&menu]() {
            if (auto* parent = menu->getParent())
                parent->removeChild(menu);
            menu.reset();
        };
        menu->setPluginEntries(catalog());
        root->addChild(menu);
        menu->showAt(NUIRect(0.0f, 0.0f, 100.0f, 30.0f), 800.0f, 0.0f);
        NUITextInput* search = findSearchInput(*menu);
        expect(search != nullptr, "host-owned dropdown exposes its search field");
        search->onKeyEvent(keyDown(NUIKeyCode::Down));
        search->onKeyEvent(keyDown(NUIKeyCode::Enter));
        expect(loaded.size() == 1 && loaded.back().first == "delay" && loaded.back().second == "Delay",
               "Enter delivers the highlighted plugin even though dismiss destroyed the menu first");
        expect(used == std::vector<std::string>({"delay"}), "and records the use, also after the menu is gone");
        expect(menu == nullptr, "host teardown released the menu");
        expect(root->getChildren().empty(), "host teardown detached the menu");
    }

    {
        // Changing the search replaces the rows: the selection moves to the first row of the new set, never a
        // stale index into it.
        UIMixerPluginDropdown menu;
        std::vector<std::string> loaded;
        menu.onPluginSelected = [&loaded](const std::string& id, const std::string&) { loaded.push_back(id); };
        showMenu(menu);
        NUITextInput* search = findSearchInput(menu);
        search->setText("e");
        search->onKeyEvent(keyDown(NUIKeyCode::Down));
        search->onKeyEvent(keyDown(NUIKeyCode::Down));
        search->setText("");
        search->onKeyEvent(keyDown(NUIKeyCode::Enter));
        expect(loaded.size() == 1 && loaded.back() == "comp",
               "after clearing the search Enter inserts the first plugin again");
        // The Enter above closed the finder: reopen it, so the no-match Enter below meets an open finder (CodeRabbit).
        showMenu(menu);
        search->setText("zzz");
        expect(menu.isOpen() && menu.selectedRow() == -1, "no match, no selection, finder open");
        loaded.clear();
        search->onKeyEvent(keyDown(NUIKeyCode::Enter));
        expect(loaded.empty() && menu.isOpen(),
               "Enter with nothing matching inserts nothing and leaves the finder open");
    }

    {
        // Tab opens the full list with the search, from inside the search field.
        UIMixerPluginDropdown menu;
        std::vector<std::string> browsed;
        bool dismissed = false;
        menu.onBrowseAllRequested = [&browsed](const std::string& q) { browsed.push_back(q); };
        menu.onDismissed = [&dismissed]() { dismissed = true; };
        showMenu(menu);
        NUITextInput* search = findSearchInput(menu);
        search->setText("comp");
        search->onKeyEvent(keyDown(NUIKeyCode::Tab));
        expect(browsed == std::vector<std::string>({"comp"}), "Tab asks for the full list with the search");
        expect(dismissed && !menu.isOpen(), "and closes the finder");
        expect(search->getText() == "comp", "Tab does not type into the search");
    }

    {
        // Recent comes from the picks source, read each time the finder opens.
        UIMixerPluginDropdown menu;
        Aestra::Components::PalettePicks picks;
        menu.setPicksSource({[&picks]() { return picks; }, nullptr});
        std::vector<std::string> loaded;
        menu.onPluginSelected = [&loaded](const std::string& id, const std::string&) { loaded.push_back(id); };
        picks.recentIds = {"verb"};
        showMenu(menu);
        findSearchInput(menu)->onKeyEvent(keyDown(NUIKeyCode::Enter));
        expect(loaded.size() == 1 && loaded.back() == "verb", "the most recent plugin is first and selected");
    }

    {
        // "Not finding it? Scan for plugins": a search with no match offers a scan; it runs once; when it is done
        // the same search runs over the new catalog.
        UIMixerPluginDropdown menu;
        int scans = 0;
        menu.onScanRequested = [&scans]() { ++scans; };
        showMenu(menu);
        NUITextInput* search = findSearchInput(menu);
        expect(!menu.offersScan(), "no offer while the search finds plugins");
        search->setText("vital");
        expect(menu.offersScan() && menu.scanOfferText() == "Not finding it? Scan for plugins",
               "no match: the finder offers a scan");
        menu.requestScan();
        expect(scans == 1, "asking runs one scan");
        menu.setScanState({true, 0.34f});
        expect(menu.scanOfferText() == "Scanning for plugins... 34%", "while it runs, the offer says how far it is");
        menu.requestScan();
        expect(scans == 1, "and cannot start a second one");
        auto more = catalog();
        Aestra::Components::MixerPluginEntry vital = entry("vital.fx", "Vital Chorus", "Modulation");
        more.push_back(vital);
        menu.setScanState({false, 0.0f});
        menu.setPluginEntries(more);
        expect(menu.isOpen() && search->getText() == "vital" && !menu.offersScan() && menu.selectedRow() >= 0,
               "a finished scan keeps the finder open on the same search, now finding the new plugin");
    }

    {
        // CodeRabbit (#1512): in a short panel the fixed 380 px box ran past the panel and the footer was clipped.
        UIMixerPluginDropdown menu;
        menu.setPluginEntries(catalog());
        menu.showAt(NUIRect(0.0f, 200.0f, 100.0f, 20.0f), /*panelBottomY=*/300.0f, /*panelTopY=*/0.0f);
        const NUIRect b = menu.getBounds();
        expect(b.y >= 0.0f && b.bottom() <= 300.0f, "the finder stays inside a short panel, footer included");
        menu.showAt(NUIRect(0.0f, 0.0f, 100.0f, 30.0f), 800.0f, 0.0f);
        expect(menu.getBounds().height == UIMixerPluginDropdown::kHeight, "with room it keeps its full height");
    }

    {
        // CodeRabbit (#1512): a wheel that leaves the pointer over another row lit that row and the keyboard's
        // selection both. The row under the pointer takes the selection, as it does when the pointer moves.
        UIMixerPluginDropdown menu;
        std::vector<std::string> loaded;
        menu.onPluginSelected = [&loaded](const std::string& id, const std::string&) { loaded.push_back(id); };
        showMenu(menu); // rows: [Aestra] Comp Delay EQ Verb [hint]; Comp selected
        NUIMouseEvent wheel;
        wheel.type = NUIMouseEventType::Scroll;
        wheel.position = NUIPoint(50.0f, 34.0f + 40.0f + 75.0f); // the box top, the search bar, then Delay's row
        wheel.wheelDelta = -1.0f;
        menu.onMouseEvent(wheel);
        expect(menu.selectedRow() == 2, "the row under the pointer after a wheel is the one selected");
        findSearchInput(menu)->onKeyEvent(keyDown(NUIKeyCode::Enter));
        expect(loaded.size() == 1 && loaded.back() == "delay", "and Enter inserts it");
    }

    {
        // CodeRabbit (#1512): a catalog republished after a scan rebuilt the rows but kept the old scan-link
        // rectangle until the next render; a click there started another scan instead of reaching the new row.
        UIMixerPluginDropdown menu;
        int scans = 0;
        menu.onScanRequested = [&scans]() { ++scans; };
        showMenu(menu);
        findSearchInput(menu)->setText("chorus");
        Aestra::Testing::NullRenderer renderer;
        menu.onRender(renderer);
        const NUIRect link = menu.scanLinkRect();
        expect(link.width > 0.0f, "no match: the scan offer is drawn");
        auto more = catalog();
        more.push_back(entry("chorus", "Chorus", "Modulation"));
        menu.setPluginEntries(more); // the scan found it; no render yet
        NUIMouseEvent click;
        click.type = NUIMouseEventType::Down;
        click.button = NUIMouseButton::Left;
        click.pressed = true;
        click.position = NUIPoint(link.x + link.width * 0.5f, link.y + link.height * 0.5f);
        menu.onMouseEvent(click);
        expect(scans == 0, "a click where the offer was, once it is gone, starts no scan");
    }

    if (g_failures == 0) {
        std::cout << "All MixerDropdownKeyboard tests passed.\n";
        return 0;
    }
    std::cerr << g_failures << " MixerDropdownKeyboard test(s) failed.\n";
    return 1;
}

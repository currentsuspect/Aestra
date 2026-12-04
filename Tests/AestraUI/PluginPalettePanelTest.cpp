// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// The Palette finder's full list (UIPluginPalettePanel): opens on the finder's search, filters by chips, inserts
// the chosen variant where the finder was opened, stars without flooding Favorites, and closes on Esc.

#include "../../AestraUI/Base/NUITextInput.h"
#include "../../AestraUI/Widgets/UIPluginPalettePanel.h"
#include "../Support/NullRenderer.h"

#include <algorithm>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

using namespace AestraUI;
using Aestra::Components::MixerPluginEntry;
using Aestra::Components::PaletteFilter;
using Aestra::Components::PluginKind;

namespace {
int g_failures = 0;
void expect(bool ok, const std::string& what) {
    std::cout << (ok ? "PASS: " : "FAIL: ") << what << "\n";
    if (!ok)
        ++g_failures;
}
MixerPluginEntry lsp(const std::string& id, const std::string& name, const std::string& tags) {
    return {id, name, tags, "Effect", "LSP CLAP", "CLAP", "lsp-plugins"};
}
MixerPluginEntry aestra(const std::string& id, const std::string& name, const std::string& category) {
    return {id, name, category, "Effect", "Aestra Studios", "Internal", ""};
}
std::vector<MixerPluginEntry> catalog() {
    return {aestra("comp", "Aestra Compressor", "Dynamics"),
            aestra("verb", "Aestra Verb", "Reverb"),
            lsp("peq8s", "Parametric Equalizer x8 Stereo", "audio-effect|equalizer|stereo"),
            lsp("peq16s", "Parametric Equalizer x16 Stereo", "audio-effect|equalizer|stereo"),
            lsp("peq16ms", "Parametric Equalizer x16 MidSide", "audio-effect|equalizer|stereo"),
            lsp("gate", "Gate Stereo", "audio-effect|stereo"),
            lsp("gatem", "Gate Mono", "audio-effect|mono")};
}
NUIKeyEvent key(NUIKeyCode code) {
    NUIKeyEvent e;
    e.keyCode = code;
    e.pressed = true;
    return e;
}
struct Host {
    std::shared_ptr<NUIComponent> root = std::make_shared<NUIComponent>();
    std::shared_ptr<UIPluginPalettePanel> panel = std::make_shared<UIPluginPalettePanel>();
    Aestra::Components::PalettePicks picks;
    std::vector<std::pair<std::string, std::string>> inserted;
    std::vector<std::string> used;
    Host() {
        root->setBounds({0, 0, 1366, 768});
        root->addChild(panel);
        panel->readPicks = [this]() { return picks; };
        panel->recordUse = [this](const std::string& id) { used.push_back(id); };
        panel->setFavorite = [this](const std::vector<std::string>& ids, bool on) {
            for (const auto& id : ids) {
                auto& f = picks.favoriteIds;
                const auto it = std::find(f.begin(), f.end(), id);
                if (on && it == f.end())
                    f.push_back(id);
                if (!on && it != f.end())
                    f.erase(it);
            }
        };
    }
    void open(const std::string& query) {
        Aestra::Components::PaletteInsertTarget target;
        target.label = "Insert on Vox";
        target.insert = [this](const std::string& id, const std::string& name) { inserted.emplace_back(id, name); };
        panel->open(catalog(), query, std::move(target));
    }
    std::string selectedName() const {
        return panel->selected() < 0
                   ? ""
                   : panel->families()[static_cast<size_t>(panel->visible()[static_cast<size_t>(panel->selected())])]
                         .name;
    }
};
} // namespace

int main() {
    {
        Host h;
        h.open("gate");
        expect(h.panel->isOpen() && h.panel->getBounds().width == 1366.0f, "opens over the whole host");
        expect(h.panel->searchInput()->getText() == "gate", "on the finder's search");
        expect(h.panel->visible().size() == 1 && h.selectedName() == "Gate", "showing what it matches, selected");
        h.panel->searchInput()->onKeyEvent(key(NUIKeyCode::Enter));
        expect(h.inserted.size() == 1 && h.inserted[0].first == "gate" && h.inserted[0].second == "Gate Stereo",
               "Enter inserts the default variant (Stereo) through the finder's target");
        expect(h.used == std::vector<std::string>({"gate"}), "and records the use");
        expect(!h.panel->isOpen(), "and closes");
    }
    {
        Host h;
        h.open("");
        expect(h.panel->visible().size() == 4, "no search: every plugin (7 builds fold into 4)");
        PaletteFilter eq;
        eq.kind = PluginKind::EQ;
        h.panel->setFilter(eq);
        expect(h.panel->visible().size() == 1 && h.selectedName() == "Parametric Equalizer",
               "the EQ chip leaves the equalizer");
        h.panel->selectVariant("x16 MidSide");
        h.panel->insertSelected();
        expect(h.inserted.size() == 1 && h.inserted[0].first == "peq16ms" &&
                   h.inserted[0].second == "Parametric Equalizer x16 MidSide",
               "the chosen variant is the one inserted");
    }
    {
        Host h;
        h.open("parametric");
        h.panel->selectVariant("x16 Stereo");
        h.panel->toggleFavoriteSelected();
        expect(h.picks.favoriteIds == std::vector<std::string>({"peq16s"}), "starring marks only the variant in view");
        h.picks.favoriteIds.push_back("peq8s");
        h.panel->toggleFavoriteSelected();
        expect(h.picks.favoriteIds.empty(), "unstarring clears every starred variant of it");
        PaletteFilter favs;
        favs.scope = PaletteFilter::Scope::Favorites;
        h.panel->setFilter(favs);
        expect(h.panel->visible().empty(), "and it leaves the Favorites chip");
    }
    {
        // Found on screen: choose a variant, star the plugin, insert. The star re-filters the list (the Favorites
        // chip may hide it), and that reset the variant to the default, so the wrong build went in.
        Host h;
        h.open("parametric");
        h.panel->selectVariant("x16 MidSide");
        h.panel->toggleFavoriteSelected();
        h.panel->insertSelected();
        expect(h.inserted.size() == 1 && h.inserted[0].first == "peq16ms", "starring keeps the chosen variant");
    }
    {
        Host h;
        h.open("");
        h.panel->moveSelection(1);
        expect(h.selectedName() == "Aestra Verb", "Down moves the selection");
        for (int i = 0; i < 9; ++i)
            h.panel->moveSelection(1);
        expect(h.selectedName() == "Parametric Equalizer", "and clamps at the last plugin");
        bool closed = false;
        h.panel->onClosed = [&closed]() { closed = true; };
        h.panel->onKeyEvent(key(NUIKeyCode::Escape));
        expect(closed && !h.panel->isOpen() && h.inserted.empty(), "Esc closes without inserting");
    }
    {
        // A host that drops the panel when it closes, while Enter is on the stack: insert reads nothing of the
        // panel after close().
        Host h;
        h.panel->onClosed = [&h]() {
            h.root->removeChild(h.panel);
            h.panel.reset();
        };
        h.open("comp");
        auto* field = h.panel->searchInput();
        field->onKeyEvent(key(NUIKeyCode::Enter));
        expect(h.inserted.size() == 1 && h.inserted[0].first == "comp" && !h.panel,
               "insert survives a host that destroys the panel on close");
    }
    {
        // The full list offers the same scan when nothing shows, and a finished scan keeps the search and chips.
        Host h;
        int scans = 0;
        h.panel->onScanRequested = [&scans]() { ++scans; };
        h.open("vital");
        PaletteFilter mod;
        mod.kind = PluginKind::Modulation;
        h.panel->setFilter(mod);
        expect(h.panel->offersScan(), "nothing shows: the list offers a scan");
        h.panel->requestScan();
        h.panel->setScanState({true, 0.5f});
        h.panel->requestScan();
        expect(scans == 1, "one scan, however often it is asked");
        auto more = catalog();
        more.push_back(aestra("vital.fx", "Vital Chorus", "Modulation"));
        h.panel->setScanState({false, 0.0f});
        h.panel->setCatalog(more);
        expect(h.panel->searchInput()->getText() == "vital" && h.panel->filter().kind == PluginKind::Modulation &&
                   h.panel->visible().size() == 1 && !h.panel->offersScan(),
               "the new plugin shows under the same search and chip");
    }
    {
        // CodeRabbit (#1512): a rescan that removes the chosen variant kept its label, so the default build went in
        // under the removed build's name.
        Host h;
        h.open("parametric");
        h.panel->selectVariant("x16 MidSide");
        auto fewer = catalog();
        fewer.erase(
            std::remove_if(fewer.begin(), fewer.end(), [](const MixerPluginEntry& e) { return e.id == "peq16ms"; }),
            fewer.end());
        h.panel->setCatalog(fewer);
        h.panel->insertSelected();
        expect(h.inserted.size() == 1 && h.inserted[0].first == "peq8s" &&
                   h.inserted[0].second == "Parametric Equalizer x8 Stereo",
               "a variant the rescan removed falls back to the default, by id and by name");
    }
    {
        // CodeRabbit (#1512): maker chips wrapped without a limit; with many makers they pushed the list to zero
        // height. The list keeps room, and a maker without a chip is still found by typing its name.
        Host h;
        std::vector<MixerPluginEntry> many = catalog();
        for (int i = 0; i < 150; ++i) {
            const std::string maker = "Maker Number " + std::to_string(i);
            many.push_back({"m" + std::to_string(i), "Effect " + std::to_string(i), "audio-effect|reverb", "Effect",
                            maker, "CLAP", "m" + std::to_string(i)});
        }
        Aestra::Components::PaletteInsertTarget target;
        target.insert = [](const std::string&, const std::string&) {};
        h.panel->open(many, "", std::move(target));
        Aestra::Testing::NullRenderer renderer;
        h.panel->onRender(renderer);
        expect(h.panel->listBounds().height >= 150.0f, "150 makers leave the list at least 150 px tall");
        h.panel->searchInput()->setText("maker number 149");
        expect(h.panel->visible().size() == 1, "a maker past the chips is found by its name");
    }
    {
        // CodeRabbit (#1512): a chip wrapped to a fresh row was placed at full width, so a maker name wider than the
        // row ran past the palette's right edge. Maker names come from plugin metadata, uncapped. The chip shortens
        // its label to fit, and filtering still uses the whole name.
        Host h;
        std::vector<MixerPluginEntry> wide = catalog();
        const std::string longMaker(400, 'W');
        wide.push_back({"wide", "Wide Effect", "audio-effect|reverb", "Effect", longMaker, "CLAP", "wide"});
        Aestra::Components::PaletteInsertTarget target;
        target.insert = [](const std::string&, const std::string&) {};
        h.panel->open(wide, "", std::move(target));
        Aestra::Testing::NullRenderer renderer;
        h.panel->onRender(renderer);
        const NUIRect box = h.panel->boxBounds();
        const auto chips = h.panel->chipBounds();
        const auto wideChip =
            std::find_if(chips.begin(), chips.end(), [](const auto& c) { return c.first.rfind("WWWW", 0) == 0; });
        expect(wideChip != chips.end(), "the long maker gets a chip");
        bool inside = true;
        for (const auto& [label, r] : chips)
            inside = inside && r.x >= box.x && r.right() <= box.right() - 16.0f;
        expect(inside, "every chip, the long maker's too, stays inside the palette's padding");
        expect(wideChip != chips.end() && wideChip->first.size() < longMaker.size() &&
                   wideChip->first.substr(wideChip->first.size() - 3) == "...",
               "the long maker's chip shows a shortened label");

        Aestra::Components::PaletteFilter f = h.panel->filter();
        f.maker = longMaker;
        h.panel->setFilter(f);
        h.panel->onRender(renderer);
        expect(h.panel->visible().size() == 1, "the shortened chip still filters by the maker's whole name");
    }
    {
        // Out of rows, the active maker takes the last placed chip's place; that chip is bounded too.
        Host h;
        std::vector<MixerPluginEntry> many = catalog();
        for (int i = 0; i < 150; ++i)
            many.push_back({"m" + std::to_string(i), "Effect " + std::to_string(i), "audio-effect|reverb", "Effect",
                            "Maker Number " + std::to_string(i), "CLAP", "m" + std::to_string(i)});
        const std::string longMaker(400, 'W');
        many.push_back({"wide", "Wide Effect", "audio-effect|reverb", "Effect", longMaker, "CLAP", "wide"});
        Aestra::Components::PaletteInsertTarget target;
        target.insert = [](const std::string&, const std::string&) {};
        h.panel->open(many, "", std::move(target));
        Aestra::Components::PaletteFilter f = h.panel->filter();
        f.maker = longMaker;
        h.panel->setFilter(f);
        Aestra::Testing::NullRenderer renderer;
        h.panel->onRender(renderer);
        const NUIRect box = h.panel->boxBounds();
        const auto chips = h.panel->chipBounds();
        const bool swapped =
            std::any_of(chips.begin(), chips.end(), [](const auto& c) { return c.first.rfind("WWWW", 0) == 0; });
        expect(swapped, "the active long maker keeps a chip when the rows run out");
        bool inside = true;
        for (const auto& [label, r] : chips)
            inside = inside && r.x >= box.x && r.right() <= box.right() - 16.0f;
        expect(inside, "the swapped-in active maker's chip stays inside the palette's padding");
    }
    if (g_failures) {
        std::cout << g_failures << " palette panel check(s) failed\n";
        return 1;
    }
    std::cout << "All palette panel checks passed\n";
    return 0;
}

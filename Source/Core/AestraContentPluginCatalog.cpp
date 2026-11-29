// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The mixer's "+ Add Insert" catalog, built from the scanned plugins. Out of AestraContent.cpp to keep it under its size pin.

#include "AestraContent.h"

#include <algorithm>

#include "PluginManager.h"
#include "../AestraUI/Widgets/PluginBrowserPanel.h"
#include "../AestraUI/Widgets/PluginUIController.h"
#include "../AestraUI/Widgets/UIMixerPanel.h"
#include "../AestraUI/Widgets/UIPluginPalettePanel.h"

std::vector<Aestra::Components::MixerPluginEntry> AestraContent::buildMixerCatalogEntries() const {
    const auto& scannedPlugins = Aestra::Audio::PluginManager::getInstance().getScanner().getScannedPlugins();
    std::vector<Aestra::Components::MixerPluginEntry> mixerEntries;
    mixerEntries.reserve(scannedPlugins.size());
    for (const auto& plugin : scannedPlugins) {
        Aestra::Components::MixerPluginEntry entry;
        entry.id = plugin.id;
        entry.name = plugin.name;
        entry.category = plugin.category;
        entry.vendor = plugin.vendor;
        // Format and file name let the finder fold a plugin installed as VST3 and CLAP into one row
        // (PluginPaletteCatalog.h); internal plugins have no file.
        switch (plugin.format) {
        case Aestra::Audio::PluginFormat::CLAP:
            entry.format = "CLAP";
            entry.bundle = plugin.path.stem().string();
            break;
        case Aestra::Audio::PluginFormat::VST3:
            entry.format = "VST3";
            entry.bundle = plugin.path.stem().string();
            break;
        case Aestra::Audio::PluginFormat::Internal:
            entry.format = "Internal";
            break;
        }
        switch (plugin.type) {
        case Aestra::Audio::PluginType::Effect:
            entry.typeName = "Effect";
            break;
        case Aestra::Audio::PluginType::Instrument:
            entry.typeName = "Instrument";
            break;
        case Aestra::Audio::PluginType::MidiEffect:
            entry.typeName = "MidiEffect";
            break;
        case Aestra::Audio::PluginType::Analyzer:
            entry.typeName = "Analyzer";
            break;
        }
        mixerEntries.push_back(std::move(entry));
    }
    return mixerEntries;
}

namespace {

/// Recent and Favorites as the plugin browser holds them. It owns both lists and stores them (V8-S5); the
/// finders read this view of them, so there is one store, not two.
Aestra::Components::PalettePicks picksFrom(const AestraUI::PluginBrowserPanel* browser) {
    Aestra::Components::PalettePicks picks;
    if (!browser) return picks;
    picks.recentIds = browser->getRecents();
    picks.favoriteIds = browser->getFavorites();
    return picks;
}

} // namespace

void AestraContent::wirePluginFinders() {
    // The inspector rack's per-click finder is created on demand, so it pulls the catalog here instead of via
    // refreshPluginList().
    m_pluginController->setMixerCatalogProvider([this]() { return buildMixerCatalogEntries(); });
    m_pluginController->setFinderPicks([this]() { return picksFrom(m_pluginBrowser.get()); },
                                       [this](const std::string& id) { if (m_pluginBrowser) m_pluginBrowser->recordRecent(id); });
    m_pluginController->setOnBrowseAllPlugins([this](const std::string& query, Aestra::Components::PaletteInsertTarget target) {
        openFullPluginList(query, std::move(target));
    });
}

void AestraContent::wireMixerFinder(AestraUI::UIMixerPanel& mixerUI) {
    mixerUI.onBrowseAllPlugins = [this](const std::string& query, Aestra::Components::PaletteInsertTarget target) {
        openFullPluginList(query, std::move(target));
    };
    // Republish the catalog so the finder has data even when the setup-time refresh ran before the async plugin
    // scan completed; the mixer asks when it opens the finder and finds the catalog empty.
    mixerUI.onCatalogRefresh = [this]() { refreshPluginList(); };
    mixerUI.setFinderPicks({[this]() { return picksFrom(m_pluginBrowser.get()); },
                            [this](const std::string& id) { if (m_pluginBrowser) m_pluginBrowser->recordRecent(id); }});
}

void AestraContent::openFullPluginList(const std::string& searchQuery, Aestra::Components::PaletteInsertTarget target) {
    // The Palette finder's full list: over the whole window, on the finder's search, inserting where the finder
    // was opened. Recent and Favorites stay the plugin browser's (one store).
    if (!m_overlayLayer) return;
    if (!m_pluginPalette) {
        m_pluginPalette = std::make_shared<AestraUI::UIPluginPalettePanel>();
        m_pluginPalette->readPicks = [this]() { return picksFrom(m_pluginBrowser.get()); };
        m_pluginPalette->recordUse = [this](const std::string& id) { if (m_pluginBrowser) m_pluginBrowser->recordRecent(id); };
        m_pluginPalette->setFavorite = [this](const std::vector<std::string>& ids, bool favorite) {
            if (!m_pluginBrowser) return;
            for (const auto& id : ids) {
                const auto favs = m_pluginBrowser->getFavorites();
                const bool has = std::find(favs.begin(), favs.end(), id) != favs.end();
                if (has != favorite) m_pluginBrowser->toggleFavorite(id);
            }
        };
        // In the overlay with the panels and toasts (AestraContent renders only its layers); open() brings it to
        // the front there, and onRender skips the dock rail while it is open.
        m_overlayLayer->addChild(m_pluginPalette);
    }
    m_pluginPalette->open(buildMixerCatalogEntries(), searchQuery, std::move(target));
}

bool AestraContent::pluginPaletteOpen() const { return m_pluginPalette && m_pluginPalette->isOpen(); }

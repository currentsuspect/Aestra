// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The mixer's "+ Add Insert" catalog, built from the scanned plugins. Out of AestraContent.cpp to keep it under its
// size pin.

#include "../AestraUI/Widgets/PluginBrowserPanel.h"
#include "../AestraUI/Widgets/PluginUIController.h"
#include "../AestraUI/Widgets/UIMixerPanel.h"
#include "../AestraUI/Widgets/UIPluginPalettePanel.h"
#include "AestraContent.h"
#include "MixerPanel.h"
#include "PluginManager.h"
#include "TrackManagerUI.h"

#include <algorithm>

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
    if (!browser)
        return picks;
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
                                       [this](const std::string& id) {
                                           if (m_pluginBrowser)
                                               m_pluginBrowser->recordRecent(id);
                                       });
    m_pluginController->setOnScanPlugins([this]() { scanPlugins(); });
    m_pluginController->setOnBrowseAllPlugins(
        [this](const std::string& query, Aestra::Components::PaletteInsertTarget target) {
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
    // An insert's name on a strip opens that plugin (owner, 13 Dec 2026), through the same path as the inspector.
    mixerUI.onOpenInsertEditor = [this](uint32_t channelId, int slot) {
        if (m_pluginController) m_pluginController->openInsertEditor(m_trackManager.get(), channelId, slot);
    };
    mixerUI.onScanPlugins = [this]() { scanPlugins(); };
    // The insert button in a track's header: the same three doors.
    if (m_trackManagerUI) m_trackManagerUI->onTrackInsertPressed = [this](uint32_t channelId, int slot) {
        const auto mixer = m_mixerPanel ? m_mixerPanel->getMixerUI() : nullptr;
        if (slot >= 0) {
            if (m_pluginController) m_pluginController->openInsertEditor(m_trackManager.get(), channelId, slot);
        } else if (mixer && slot == -1) {
            refreshPluginList();
            openFullPluginList({}, mixer->insertTarget(channelId));
        } else if (mixer) {
            setViewOpen(Aestra::Audio::ViewType::Mixer, true);
            mixer->goToChannel(channelId);
        }
    };
    mixerUI.setFinderPicks({[this]() { return picksFrom(m_pluginBrowser.get()); },
                            [this](const std::string& id) {
                                if (m_pluginBrowser)
                                    m_pluginBrowser->recordRecent(id);
                            }});
}

void AestraContent::openFullPluginList(const std::string& searchQuery, Aestra::Components::PaletteInsertTarget target) {
    // The Palette finder's full list: over the whole window, on the finder's search, inserting where the finder
    // was opened. Recent and Favorites stay the plugin browser's (one store).
    if (!m_overlayLayer)
        return;
    if (!m_pluginPalette) {
        m_pluginPalette = std::make_shared<AestraUI::UIPluginPalettePanel>();
        m_pluginPalette->readPicks = [this]() { return picksFrom(m_pluginBrowser.get()); };
        m_pluginPalette->recordUse = [this](const std::string& id) {
            if (m_pluginBrowser)
                m_pluginBrowser->recordRecent(id);
        };
        m_pluginPalette->setFavorite = [this](const std::vector<std::string>& ids, bool favorite) {
            if (!m_pluginBrowser)
                return;
            for (const auto& id : ids) {
                const auto favs = m_pluginBrowser->getFavorites();
                const bool has = std::find(favs.begin(), favs.end(), id) != favs.end();
                if (has != favorite)
                    m_pluginBrowser->toggleFavorite(id);
            }
        };
        // In the overlay with the panels and toasts (AestraContent renders only its layers); open() brings it to
        // the front there, and onRender skips the dock rail while it is open.
        m_pluginPalette->onScanRequested = [this]() { scanPlugins(); };
        m_pluginPalette->setAlwaysOnTop(true); // the full list is modal: above plugin windows too
        m_overlayLayer->addChild(m_pluginPalette);
    }
    m_pluginPalette->open(buildMixerCatalogEntries(), searchQuery, std::move(target));
}

bool AestraContent::pluginPaletteOpen() const {
    return m_pluginPalette && m_pluginPalette->isOpen();
}

void AestraContent::publishScanState(Aestra::Components::PluginScanState state, const std::string& status) {
    if (m_pluginBrowser) {
        m_pluginBrowser->setScanning(state.scanning, state.progress);
        m_pluginBrowser->setScanStatus(status);
    }
    if (m_mixerPanel)
        if (const auto mixerUI = m_mixerPanel->getMixerUI())
            mixerUI->setFinderScanState(state);
    if (m_pluginController)
        m_pluginController->setFinderScanState(state);
    if (m_pluginPalette)
        m_pluginPalette->setScanState(state);
}

void AestraContent::scanPlugins() {
    auto& pm = Aestra::Audio::PluginManager::getInstance();
    // One scan at a time: the library's button, a finder's offer and the full list's all land here.
    if (pm.getScanner().isScanning()) {
        AESTRA_LOG_DEBUG("Scan already in progress, ignoring request.");
        return;
    }
    AESTRA_LOG_DEBUG("Scan requested by user.");
    publishScanState({true, 0.0f}, "Scanning...");

    // Scanner callbacks fire on the scanner worker thread. Never touch UI from there: hand each update to the main
    // thread (enqueueMainThreadTask). The worker holds only a weak reference; locking it keeps this alive while
    // the task is queued, and the task itself re-checks, so a scan outliving the content updates nothing.
    const std::weak_ptr<AestraUI::NUIComponent> weakSelf = weak_from_this();
    pm.getScanner().scanAsync(
        [weakSelf](const std::string& path, int current, int total) {
            auto self = std::dynamic_pointer_cast<AestraContent>(weakSelf.lock());
            if (!self || total <= 0)
                return;
            const float progress = static_cast<float>(current) / static_cast<float>(total);
            self->enqueueMainThreadTask([weakSelf, path, progress]() {
                if (auto live = std::dynamic_pointer_cast<AestraContent>(weakSelf.lock()))
                    live->publishScanState({true, progress}, "Scanning: " + path);
            });
        },
        [weakSelf](const std::vector<Aestra::Audio::PluginInfo>& results, bool success) {
            auto self = std::dynamic_pointer_cast<AestraContent>(weakSelf.lock());
            if (!self)
                return; // destroyed before the scan finished: nothing to update
            const size_t resultCount = results.size();
            self->enqueueMainThreadTask([weakSelf, resultCount, success]() {
                auto live = std::dynamic_pointer_cast<AestraContent>(weakSelf.lock());
                if (!live)
                    return;
                // Clear scanning state whenever the scan finished, appropriate or not.
                live->publishScanState({false, 0.0f}, "");
                if (!success) {
                    AESTRA_LOG_ERROR("Plugin scan failed or cancelled.");
                    return;
                }
                // The scanner has stored the results by now. refreshPluginList() republishes to the library
                // browser and the strip finder; an open inspector finder and the full list take the catalog here,
                // so a search that found nothing runs again over what the scan found.
                live->refreshPluginList();
                auto entries = live->buildMixerCatalogEntries();
                if (live->m_pluginController)
                    live->m_pluginController->refreshOpenPicker(entries);
                if (live->m_pluginPalette && live->m_pluginPalette->isOpen())
                    live->m_pluginPalette->setCatalog(std::move(entries));
                AESTRA_LOG_DEBUG("Scan complete. UI updated with " + std::to_string(resultCount) + " plugins.");
            });
        });
}

// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.

#include "PluginUIController.h"
#include "PluginPresetBar.h"
#include "PluginEditRecorder.h"

#include "PluginEditorRegistry.h"
#include "EditorSurfacePlacement.h"
#include "AestraPanelWindow.h"
#include "PanelModeMenu.h"
#include "../Platform/NUIPlatformBridge.h"
#include "UIMixerPluginDropdown.h"
#include "ChannelDisplayName.h"
#include "GenericPluginEditor.h"
#include "AestraEQEditor.h"
#include "AestraCompEditor.h"
#include "AestraDeEsserEditor.h"
#include "AestraVerbEditor.h"
#include "AestraDelayEditor.h"
#include "AestraDriftEditor.h"
#include "AestraLimitEditor.h"
#include "AestraSatEditor.h"
#include "AestraFilterEditor.h"
#include "AestraLFOEditor.h"
#include "AestraOTTEditor.h"
#include "AestraTransientEditor.h"

#include "Models/TrackManager.h"
#include "Presets/LegacyPresets.h"
#include "Commands/EffectCommands.h"
#include "Core/MixerChannel.h"

#include "../../AestraCore/include/AestraLog.h"
#include "NativePluginPanel.h"

#include <algorithm>

#ifdef AESTRAUI_ENABLE_PREMIUM_EDITORS
#include "RumblePluginEditor.h"
#endif

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace AestraUI {

// The rack's row ceiling and the engine's slot ceiling are one number written in
// two modules; this is the only place that sees both, so it is where they are
// tied together (V8-S3).
static_assert(EffectChainRack::MAX_SLOTS == static_cast<int>(Aestra::Audio::EffectChain::kMaxSlots),
              "EffectChainRack::MAX_SLOTS must equal EffectChain::kMaxSlots");

// ============================================================================
// PluginUIController Implementation
// ============================================================================

PluginUIController::PluginUIController() = default;

PluginUIController::~PluginUIController() {
    // Embedded plugin panels are held by the popup layer and their close/drag callbacks capture this controller.
    // Detach both here: a panel that outlives the controller must not call into it, and dropping the panel is what
    // closes the plugin's embedded editor.
    for (auto& editor : m_activeEditors) {
        if (!editor) continue;
        if (auto panelWindow = std::dynamic_pointer_cast<AestraPanelWindow>(editor)) {
            panelWindow->setOnClose(nullptr);
            panelWindow->setOnWindowDragEnd(nullptr);
        }
        if (m_popupLayer && editor->getParent() == m_popupLayer) m_popupLayer->removeChild(editor);
    }
    m_activeEditors.clear();
    // Close the plugin windows before anything they point at goes away: a sandboxed
    // plugin's window keeps the helper alive, and the helper keeps the plugin loaded.
    for (auto& window : m_nativeEditors) {
        if (window) window->close();
    }
    m_nativeEditors.clear();
    unbindBrowser();
    for (auto& binding : m_rackBindings) {
        unbindEffectRack(binding.rack);
    }
}

void PluginUIController::setPluginScanner(Aestra::Audio::PluginScanner* scanner) {
    m_scanner = scanner;
}

void PluginUIController::setPluginManager(Aestra::Audio::PluginManager* manager) {
    m_manager = manager;
}

void PluginUIController::setPopupLayer(NUIComponent* layer) {
    m_popupLayer = layer;
    // Plugin editors are real X windows and always paint over Aestra, so nothing Aestra draws (the mixer, the other panels) may
    // ever be raised over their layer: it stays on top of its siblings.
    if (layer) layer->setAlwaysOnTop(true);
}

void PluginUIController::setMixerCatalogProvider(
    std::function<std::vector<Aestra::Components::MixerPluginEntry>()> provider) {
    m_mixerCatalogProvider = std::move(provider);
}

void PluginUIController::setEditorAnchorProvider(EditorAnchorGetter getter, EditorAnchorSaver saver) {
    m_editorAnchorGetter = std::move(getter);
    m_editorAnchorSaver = std::move(saver);
}

void PluginUIController::setEditorModeProvider(EditorModeGetter getter, EditorModeSaver saver) {
    m_editorModeGetter = std::move(getter);
    m_editorModeSaver = std::move(saver);
    for (const auto& active : m_activeEditors) {
        const auto it = std::find_if(m_editorKeys.begin(), m_editorKeys.end(),
                                     [&](const auto& entry) { return entry.first.lock() == active; });
        if (auto panel = std::dynamic_pointer_cast<AestraPanelWindow>(active))
            applyEditorMode(panel, it != m_editorKeys.end() ? it->second : std::string());
    }
}

// Without a provider an editor behaves as it always did: free to move, closing on a press outside.
void PluginUIController::applyEditorMode(const std::shared_ptr<AestraPanelWindow>& editor,
                                         const std::string& anchorKey) {
    const PanelMode mode = m_editorModeGetter ? m_editorModeGetter() : PanelMode{false, false};
    editor->setCloseOnOutsideClick(!mode.keepOpen);
    editor->setLocked(mode.docked);
    if (!m_editorModeGetter)
        return;
    editor->setOnMenuRequested([this, weak = std::weak_ptr<AestraPanelWindow>(editor), anchorKey](const NUIPoint& at) {
        if (auto live = weak.lock())
            showEditorMenu(live, anchorKey, at);
    });
}

void PluginUIController::showEditorMenu(const std::shared_ptr<AestraPanelWindow>& editor, const std::string& anchorKey,
                                        const NUIPoint& at, std::function<void()> resetToDefault) {
    if (!m_popupLayer || (!m_editorModeGetter && !resetToDefault))
        return;
    if (!m_editorModeGetter) {
        // No panel-mode provider: the header's menu is just Reset.
        auto menu = std::make_shared<NUIContextMenu>();
        PanelModeMenuActions plugin;
        plugin.resetToDefault = std::move(resetToDefault);
        plugin.keepMix = Aestra::Audio::Presets::PresetSession::keepMixWhileBrowsing();
        plugin.setKeepMix = [](bool on) { Aestra::Audio::Presets::PresetSession::setKeepMixWhileBrowsing(on); };
        addPluginMenuItems(*menu, plugin);
        menu->setOnHide([this, weak = std::weak_ptr<NUIContextMenu>(menu)]() {
            if (auto shown = weak.lock(); shown && m_popupLayer)
                m_popupLayer->removeChild(shown);
        });
        showEditorMenuOnTop(menu, at);
        return;
    }
    PanelModeMenuActions actions;
    if (resetToDefault) {
        actions.keepMix = Aestra::Audio::Presets::PresetSession::keepMixWhileBrowsing();
        actions.setKeepMix = [](bool on) { Aestra::Audio::Presets::PresetSession::setKeepMixWhileBrowsing(on); };
    }
    actions.resetToDefault = std::move(resetToDefault);
    actions.setMode = [this](PanelMode next) {
        if (m_editorModeSaver)
            m_editorModeSaver(next);
        for (const auto& active : m_activeEditors) {
            const auto it = std::find_if(m_editorKeys.begin(), m_editorKeys.end(),
                                         [&](const auto& entry) { return entry.first.lock() == active; });
            if (auto panel = std::dynamic_pointer_cast<AestraPanelWindow>(active))
                applyEditorMode(panel, it != m_editorKeys.end() ? it->second : std::string());
        }
    };
    actions.resetPosition = [this, weak = std::weak_ptr<AestraPanelWindow>(editor), anchorKey]() {
        if (auto live = weak.lock())
            centreEditor(live, anchorKey);
    };
    auto menu = buildPanelModeMenu(m_editorModeGetter(), std::move(actions));
    menu->setOnHide([this, weak = std::weak_ptr<NUIContextMenu>(menu)]() {
        if (auto shown = weak.lock(); shown && m_popupLayer)
            m_popupLayer->removeChild(shown);
    });
    showEditorMenuOnTop(menu, at);
}

void PluginUIController::showEditorMenuOnTop(const std::shared_ptr<NUIContextMenu>& menu, const NUIPoint& at) {
    // Plugin windows are always-on-top in this layer, so a menu added as an ordinary child sorts UNDER them: the
    // title-bar menu opened behind its own editor, invisible, and the next right-click stacked a second one (owner,
    // 13 Dec 2026). A menu joins the same tier and, added last, sits above every plugin window; one at a time.
    if (auto previous = m_openEditorMenu.lock(); previous && previous->getParent() == m_popupLayer) {
        previous->hide();
        m_popupLayer->removeChild(previous);
    }
    menu->setAlwaysOnTop(true);
    m_popupLayer->addChild(menu);
    m_openEditorMenu = menu;
    menu->showAt(at);
}

// Editor bounds are popup-layer-local (see openPluginEditor), and every placement goes through the
// anchored-placement resolve, never a hand-computed rect (UISurfaceResolutionGuard, R4).
void PluginUIController::placeEditorComp(const std::shared_ptr<NUIComponent>& editorComp, double anchorX,
                                         double anchorY) {
    if (!m_popupLayer || !editorComp)
        return;
    const auto layer = m_popupLayer->getBounds();
    const auto current = editorComp->getBounds();
    const auto region = EditorPlacement::editorPlacementRegion(layer.y, layer.width, layer.height, editorContentTop());
    const Layout::NUIAnchoredRect preference{anchorX, anchorY, static_cast<double>(current.width),
                                             static_cast<double>(current.height)};
    // A native plugin's view is a fixed-size window, and so is every built-in editor's layout (the FD-73 kit lays out
    // at its intrinsic size): neither is shrunk to the region, which would only cut controls off. The generic
    // editor lays out to whatever it is given, so it may still shrink.
    const bool holdSize = std::dynamic_pointer_cast<NativePluginPanel>(editorComp) != nullptr ||
                          (std::dynamic_pointer_cast<AestraPanelWindow>(editorComp) != nullptr &&
                           std::dynamic_pointer_cast<GenericPluginEditor>(editorComp) == nullptr);
    const auto placement = EditorPlacement::resolveEditorPlacement(preference, region, holdSize);
    if (placement.applicable)
        editorComp->setBounds(placement.resolved.raw());
}

void PluginUIController::centreEditor(const std::shared_ptr<NUIComponent>& editorComp, const std::string& anchorKey) {
    placeEditorComp(editorComp, 0.5, 0.5);
    if (m_editorAnchorSaver && !anchorKey.empty() && editorComp) {
        const auto b = editorComp->getBounds();
        m_editorAnchorSaver(anchorKey, Layout::NUIAnchoredRect{0.5, 0.5, static_cast<double>(b.width),
                                                               static_cast<double>(b.height)});
    }
}

// Gather: the position the editor is at, clamped into the layer by the capture, then placed.
void PluginUIController::closeEditorsNotKept() {
    const auto open = m_activeEditors; // closing one takes it off the list
    for (const auto& editor : open)
        if (auto panel = std::dynamic_pointer_cast<AestraPanelWindow>(editor)) panel->closeUnlessKept();
}

void PluginUIController::gatherEditors() {
    if (!m_popupLayer)
        return;
    const auto layer = m_popupLayer->getBounds();
    const auto region = EditorPlacement::editorPlacementRegion(layer.y, layer.width, layer.height, editorContentTop());
    for (const auto& editorComp : m_activeEditors) {
        const auto b = editorComp->getBounds();
        const Layout::NUIAnchoredRect prior{0.5, 0.5, static_cast<double>(b.width), static_cast<double>(b.height)};
        const auto captured = Layout::captureAnchoredPlacement(Layout::NUIWindowRect(b.x, b.y, b.width, b.height),
                                                               region, prior);
        placeEditorComp(editorComp, captured.anchorX, captured.anchorY);
    }
}

void PluginUIController::resetEditorPositions() {
    for (const auto& active : m_activeEditors) {
        const auto it = std::find_if(m_editorKeys.begin(), m_editorKeys.end(),
                                     [&](const auto& entry) { return entry.first.lock() == active; });
        centreEditor(active, it != m_editorKeys.end() ? it->second : std::string());
    }
}

void PluginUIController::bindBrowser(PluginBrowserPanel* browser) {
    if (!browser) return;
    m_browser = browser;
    
    // Wire scan button
    browser->setOnScanRequested([this]() {
        startScan();
    });
    
    // Wire plugin selection (single click)
    browser->setOnPluginLoadRequested([this](const PluginListItem& item) {
        // Just notify - actual loading depends on context (which slot/chain)
        pluginLoaded.emit({item.id, -1});
    });
    
    // Initial refresh
    refreshBrowserList();
}

void PluginUIController::unbindBrowser() {
    if (m_browser) {
        m_browser->setOnScanRequested(nullptr);
        m_browser->setOnPluginLoadRequested(nullptr);
        m_browser = nullptr;
    }
}

void PluginUIController::refreshBrowserList() {
    if (!m_browser || !m_scanner) return;
    
    const auto& plugins = m_scanner->getScannedPlugins();
    std::vector<PluginListItem> items;
    items.reserve(plugins.size());
    
    for (const auto& info : plugins) {
        items.push_back(convertToListItem(info));
    }
    
    m_browser->setPluginList(items);
}

void PluginUIController::startScan() {
    if (!m_scanner || !m_browser) return;
    
    // Show scanning state
    m_browser->setScanning(true, 0.0f);
    m_browser->setScanStatus("Starting scan...");
    
    // Start async scan
    m_scanner->scanAsync(
        // Progress callback
        [this](const std::string& path, int current, int total) {
            if (m_browser) {
                float progress = total > 0 ? static_cast<float>(current) / total : 0.0f;
                m_browser->setScanning(true, progress);
                
                // Extract filename for status
                auto filename = std::filesystem::path(path).filename().string();
                m_browser->setScanStatus(filename);
            }
        },
        // Completion callback
        [this](const std::vector<Aestra::Audio::PluginInfo>& plugins, bool success) {
            if (m_browser) {
                m_browser->setScanning(false, 1.0f);
                if (success) {
                    refreshBrowserList();
                }
            }
            
            if (m_onScanComplete) {
                m_onScanComplete(static_cast<int>(plugins.size()));
            }
        }
    );
}

Aestra::Audio::EffectChain* PluginUIController::resolveBoundChain(EffectChainRack* rack) {
    for (const auto& binding : m_rackBindings) {
        if (binding.rack == rack) {
            Aestra::Audio::MixerChannel* channel = (binding.channelId == 0)
                                                       ? binding.trackManager->getMasterChannel()
                                                       : binding.trackManager->getChannelById(binding.channelId);
            return channel ? &channel->getEffectChain() : nullptr;
        }
    }
    return nullptr;
}

void PluginUIController::openInsertEditor(Aestra::Audio::TrackManager* trackManager, uint32_t channelId, int slot) {
    if (!trackManager) return;
    Aestra::Audio::MixerChannel* channel =
        (channelId == 0) ? trackManager->getMasterChannel() : trackManager->getChannelById(channelId);
    if (!channel) return;
    auto instance = channel->getEffectChain().getPlugin(slot);
    if (!instance || !(instance->hasEditor() || instance->getParameterCount() > 0)) return;
    // Its window shows its own bypass: a song from before that kept only the mixer's switch must not say "on" there.
    const auto& frozen = channel->frozenTrack().bypassedSlots;
    if (std::find(frozen.begin(), frozen.end(), static_cast<uint32_t>(slot)) == frozen.end())
        channel->getEffectChain().handOffToOwnBypass(static_cast<size_t>(slot));
    // Stable per-instance surface identity: the channel owns the chain, the slot indexes it. Inserting a plugin
    // shifts later slots (their positions follow); deleting the channel prunes the key via the editor.* pass.
    openPluginEditor(instance, nullptr,
                     std::to_string(channelId) + "." + std::to_string(slot) + "." + instance->getInfo().id);
}

void PluginUIController::bindEffectRack(EffectChainRack* rack, 
                                         Aestra::Audio::TrackManager* trackManager,
                                         uint32_t channelId) {
    if (!rack || !trackManager) return;
    
    // One binding per rack: a re-bind (e.g. the inspector following a new
    // selection) REPLACES the previous binding instead of appending. The
    // binding holds the channel's STABLE IDENTITY, not a chain pointer: the
    // chain is resolved fresh at refresh/callback time, so a channel deleted
    // (or a project reloaded) mid-session can never leave the rack pointing
    // at freed memory. Three SEGVs on 2026-08-16 plus two more after the
    // pointer-based fix (22:04, 22:19) — getPlugin() from refreshRackDisplay
    // on a normal frame update.
    m_rackBindings.erase(
        std::remove_if(m_rackBindings.begin(), m_rackBindings.end(),
                       [rack](const RackBinding& b) { return b.rack == rack; }),
        m_rackBindings.end());
    m_rackBindings.push_back({rack, trackManager, channelId});
    
    // Wire slot clicks
    rack->setOnSlotClicked([this, rack](int slot) {
        for (const auto& binding : m_rackBindings) {
            if (binding.rack == rack) {
                openInsertEditor(binding.trackManager, binding.channelId, slot);
                return;
            }
        }
    });
    
    rack->setOnAddPluginRequested([this, rack](int slot) { openPluginPicker(rack, slot, /*replacing=*/false); });
    rack->setOnSlotReplaceRequested([this, rack](int slot) { openPluginPicker(rack, slot, /*replacing=*/true); });

    rack->setOnSlotBypassToggled([this, rack](int slot, bool bypassed) {
        auto* chain = resolveBoundChain(rack);
        if (!chain) return;
        for (const auto& binding : m_rackBindings) {
            if (binding.rack != rack || !binding.trackManager) continue;
            auto& tm = *binding.trackManager;
            if (auto* channel = binding.channelId == 0 ? tm.getMasterChannel() : tm.getChannelById(binding.channelId))
                tm.getCommandHistory().pushAndExecute(std::make_shared<Aestra::Audio::SetEffectBypassCommand>(
                    tm, *channel, static_cast<size_t>(slot), bypassed));
            break;
        }
        effectChainChanged.emit();
    });
    
    // NOTE: Do NOT bind setOnSlotRemoveRequested here!
    // UIMixerInspector already binds this callback and handles deletion via MixerViewModel.
    // Binding it here would OVERWRITE that handler, causing the ViewModel to never know about deletions.
    // rack->setOnSlotRemoveRequested([this, rack, chain](int slot) {
    //     removePluginFromSlot(chain, slot);
    //     refreshRackDisplay(rack);
    // });
    
    // Initial refresh
    refreshRackDisplay(rack);
}

void PluginUIController::unbindEffectRack(EffectChainRack* rack) {
    if (!rack) return;
    
    rack->setOnSlotClicked(nullptr);
    rack->setOnAddPluginRequested(nullptr);
    rack->setOnSlotReplaceRequested(nullptr);
    rack->setOnSlotBypassToggled(nullptr);
    // Delete stays: the inspector owns that callback and sets it once (see bindEffectRack).
    
    // Remove from bindings
    m_rackBindings.erase(
        std::remove_if(m_rackBindings.begin(), m_rackBindings.end(),
                       [rack](const RackBinding& b) { return b.rack == rack; }),
        m_rackBindings.end());
}

void PluginUIController::setFinderScanState(Aestra::Components::PluginScanState state) {
    m_scanState = state;
    if (m_activeMenu) m_activeMenu->setScanState(state);
}

void PluginUIController::refreshOpenPicker(std::vector<Aestra::Components::MixerPluginEntry> entries) {
    if (m_activeMenu && m_activeMenu->isOpen()) m_activeMenu->setPluginEntries(std::move(entries));
}

void PluginUIController::insertFromPicker(EffectChainRack* rack, int slot, bool replacing, const std::string& pluginId) {
    auto* chain = resolveBoundChain(rack);
    if (!chain) return;
    // A replaced plugin's window would otherwise stay on screen with no slot behind
    // it: the instance it drew is no longer in the chain.
    if (replacing) closeNativeEditorsFor(chain->getPlugin(static_cast<size_t>(slot)));
    // insertPlugin() seats the new plugin in this slot, so the chain's order and
    // every other slot are untouched — the replacement keeps the position it had.
    loadPluginToSlot(pluginId, chain, slot);
}

std::string PluginUIController::pickerTargetLabel(EffectChainRack* rack, int slot, bool replacing) const {
    if (replacing) return "Replace insert " + std::to_string(slot + 1);
    for (const auto& binding : m_rackBindings) {
        if (binding.rack != rack) continue;
        const Aestra::Audio::MixerChannel* channel = binding.channelId == 0
                                                         ? binding.trackManager->getMasterChannel()
                                                         : binding.trackManager->getChannelById(binding.channelId);
        return "Insert on " + channelDisplayName(binding.channelId, channel ? channel->getName() : std::string());
    }
    return "Insert";
}

void PluginUIController::openPluginPicker(EffectChainRack* rack, int slot, bool replacing) {
    // Remove existing menu if any
    if (m_activeMenu) {
        if (auto parent = m_activeMenu->getParent()) {
            parent->removeChild(m_activeMenu);
        }
        m_activeMenu.reset();
    }
    auto* chain = resolveBoundChain(rack);
    if (!chain) {
        m_activeMenu.reset();
        return;
    }

    // Create new dropdown
    m_activeMenu = std::make_shared<UIMixerPluginDropdown>();

    // This menu is created per click, so it never receives the catalog
    // republish the mixer strip's persistent dropdown gets — feed it the
    // current catalog here or it opens with search + footer only.
    m_activeMenu->setPicksSource({m_finderPicksRead, m_finderRecordUse});
    m_activeMenu->setScanState(m_scanState);
    m_activeMenu->onScanRequested = m_onScanPlugins;
    // Was unset: the inspector finder's footer did nothing. The full list inserts into this same slot.
    m_activeMenu->onBrowseAllRequested = [this, rack, slot, replacing](const std::string& query) {
        if (!m_onBrowseAllPlugins) return;
        Aestra::Components::PaletteInsertTarget target;
        target.label = pickerTargetLabel(rack, slot, replacing);
        target.insert = [this, rack, slot, replacing](const std::string& pluginId, const std::string&) {
            insertFromPicker(rack, slot, replacing, pluginId);
        };
        m_onBrowseAllPlugins(query, std::move(target));
    };
    if (m_mixerCatalogProvider) {
        m_activeMenu->setPluginEntries(m_mixerCatalogProvider());
    }

    // Add to popup layer if available, otherwise fallback to rack's parent
    m_activeMenu->setAlwaysOnTop(true); // above plugin windows, like every popup in this layer
    if (m_popupLayer) {
        m_popupLayer->addChild(std::static_pointer_cast<NUIComponent>(m_activeMenu));
    } else if (auto parent = rack->getParent()) {
        parent->addChild(std::static_pointer_cast<NUIComponent>(m_activeMenu));
    }

    // Use the actual slot's rendered bounds as the anchor (not manual arithmetic).
    NUIRect slotBounds = rack->getSlotBounds(slot);

    constexpr float DROP_W = UIMixerPluginDropdown::kWidth;
    float dropX = slotBounds.x;
    // Inspector rack is on the right side — flip dropdown to its left so it
    // never overlaps the inspector panel.
    if (m_popupLayer) {
        auto layerBounds = m_popupLayer->getBounds();
        if (dropX > layerBounds.width * 0.5f) {
            dropX = std::max(4.0f, slotBounds.x - DROP_W - 4.0f);
        }
    }

    NUIRect triggerRect{dropX, slotBounds.y, DROP_W, slotBounds.height};

    // The finder opens beside the rack (left of the inspector), so it lines up with the slot and slides up only as
    // far as the window's bottom needs. Hung under the slot and flipped, it went up into the title bar with room
    // to spare below (owner, 13 Dec 2026).
    const NUIRect view = m_popupLayer ? m_popupLayer->getBounds() : rack->getBounds();
    if (dropX != slotBounds.x)
        m_activeMenu->showBeside(triggerRect, view.y, view.bottom());
    else
        m_activeMenu->showAt(triggerRect, view.bottom(), view.y);

    // Handle selection
    m_activeMenu->onPluginSelected = [this, rack, slot, replacing](const std::string& pluginId, const std::string&) {
        insertFromPicker(rack, slot, replacing, pluginId);

        // Close menu
        if (m_activeMenu) {
            if (auto parent = m_activeMenu->getParent()) {
                parent->removeChild(m_activeMenu);
            }
            m_activeMenu.reset();
        }
    };

    // Handle dismissal
    m_activeMenu->onDismissed = [this]() {
        if (m_activeMenu) {
            if (auto parent = m_activeMenu->getParent()) {
                parent->removeChild(m_activeMenu);
            }
            m_activeMenu.reset();
        }
    };
}

void PluginUIController::refreshRackDisplay(EffectChainRack* rack) {
    if (!rack) return;
    
    // Resolve the LIVE chain for this rack. A channel deleted since the last
    // selection change (or a project reload that replaced channels) resolves
    // to nullptr here — the rack shows empty instead of dereferencing freed
    // memory. This is the crash the pointer-based binding caused: getPlugin()
    // on a chain that died with its channel, five SEGVs on 2026-08-16.
    Aestra::Audio::EffectChain* chain = resolveBoundChain(rack);
    
    if (!chain) {
        // No live channel: clear the rack so it can never display (or touch)
        // a chain that no longer exists.
        for (int i = 0; i < EffectChainRack::MAX_SLOTS; ++i) {
            EffectChainRack::EffectSlotInfo info;
            info.name = "Empty";
            info.isEmpty = true;
            info.bypassed = false;
            info.nonFiniteOutputFault = false;
            rack->setSlot(i, info);
        }
        return;
    }
    
    // Update slot display
    for (int i = 0; i < EffectChainRack::MAX_SLOTS; ++i) {
        auto instance = chain->getPlugin(i);
        EffectChainRack::EffectSlotInfo info;
        
        if (instance) {
            info.name = instance->getInfo().name;
            info.isEmpty = false;
            info.bypassed = chain->isSlotOff(i);
            info.nonFiniteOutputFault = chain->isSlotBypassedByNonFiniteOutput(i);
            info.stopped = instance->isCrashed();
        } else {
            info.name = "Empty";
            info.isEmpty = true;
            info.bypassed = false;
            info.nonFiniteOutputFault = false;
        }
        
        rack->setSlot(i, info);
    }
}

bool PluginUIController::loadPluginToSlot(const std::string& pluginId,
                                           Aestra::Audio::EffectChain* chain,
                                           int slot) {
    if (!m_manager || !chain) return false;
    
    // Create instance via manager by ID
    auto instance = m_manager->createInstanceById(pluginId);
    if (!instance) return false;
    
    // Initialize with current manager defaults.
    double sampleRate = m_manager->getDefaultSampleRate();
    if (sampleRate <= 0.0) sampleRate = 44100.0;
    uint32_t blockSize = m_manager->getDefaultBlockSize();
    if (blockSize == 0) blockSize = 512;
    if (!instance->initialize(sampleRate, blockSize)) {
        return false;
    }
    
    // CRITICAL: Activate plugin so it can process audio
    // Without this, isActive() returns false and EffectChain skips it
    instance->activate();
    
    // Insert into chain
    chain->insertPlugin(slot, instance);

    pluginLoaded.emit({pluginId, slot});
    effectChainChanged.emit();
    
    // Refresh any bound rack
    for (const auto& binding : m_rackBindings) {
        if (resolveBoundChain(binding.rack) == chain) {
            refreshRackDisplay(binding.rack);
        }
    }
    
    return true;
}

void PluginUIController::removePluginFromSlot(Aestra::Audio::EffectChain* chain, 
                                               int slot) {
    if (!chain) return;
    // Resolve the instance first: after removePlugin() the slot is empty, and its
    // window would stay on screen with no plugin behind it.
    closeNativeEditorsFor(chain->getPlugin(slot));
    chain->removePlugin(slot);
    effectChainChanged.emit();
}

bool PluginUIController::openNativeEditorWindow(
    const std::shared_ptr<Aestra::Audio::IPluginInstance>& instance) {
    if (!instance) return false;

    // One window per instance: activating the same plugin again raises the window
    // that is already showing instead of stacking a second copy of the same GUI.
    // A false answer means that window is gone (closed with its own button, or its
    // plugin died), so this falls through and opens a fresh one.
    for (const auto& open : m_nativeEditors) {
        if (open && open->getPluginInstance() == instance && open->bringToFront()) {
            return true;
        }
    }
    // Windows the user closed are still in the list: their instance is the only
    // thing that would keep them alive, and it may since have been freed.
    m_nativeEditors.erase(
        std::remove_if(m_nativeEditors.begin(), m_nativeEditors.end(),
                       [](const std::shared_ptr<PluginEditorWindow>& window) {
                           return !window || !window->isOpen();
                       }),
        m_nativeEditors.end());

    auto window = std::make_shared<PluginEditorWindow>();
    std::weak_ptr<PluginEditorWindow> weak = window;
    window->setOnClose([this, weak]() {
        auto editor = weak.lock();
        if (!editor) return;
        // Hold a reference across the erase: this callback runs from inside the
        // window, and m_nativeEditors holds its only other pointer.
        auto keepAlive = editor;
        m_nativeEditors.erase(std::remove(m_nativeEditors.begin(), m_nativeEditors.end(), keepAlive),
                              m_nativeEditors.end());
    });

    const auto& info = instance->getInfo();
    const std::string title = info.name.empty() ? info.id : info.name;
    // Linux: the app's X11 window, so the plugin's own window is transient for it. Null under native Wayland
    // (getNativeHandle is only the X11 window), where there is nothing to hint.
    void* appWindow = m_platformBridge ? m_platformBridge->getNativeHandle() : nullptr;
    if (!window->open(instance, title, appWindow)) {
        Aestra::Log::warning("[PluginUI] " + info.id + " has an editor but the host would not open it; falling back to the parameter editor");
        return false;
    }
    m_nativeEditors.push_back(window);
    Aestra::Log::info("[PluginUI] Opened " + info.id + "'s own editor window");
    return true;
}

void PluginUIController::closeNativeEditorsFor(
    const std::shared_ptr<Aestra::Audio::IPluginInstance>& instance) {
    if (!instance) return;
    // A plugin's GUI inside its panel goes with the panel: dropping the panel closes the editor.
    m_activeEditors.erase(
        std::remove_if(m_activeEditors.begin(), m_activeEditors.end(),
                       [this, &instance](const std::shared_ptr<NUIComponent>& editor) {
                           auto panel = std::dynamic_pointer_cast<NativePluginPanel>(editor);
                           if (!panel || panel->instance() != instance) return false;
                           if (m_popupLayer) m_popupLayer->removeChild(panel);
                           return true;
                       }),
        m_activeEditors.end());
    m_nativeEditors.erase(
        std::remove_if(m_nativeEditors.begin(), m_nativeEditors.end(),
                       [&instance](const std::shared_ptr<PluginEditorWindow>& window) {
                           if (!window) return true;
                           if (window->getPluginInstance() != instance) return false;
                           window->close();
                           return true;
                       }),
        m_nativeEditors.end());
}

void PluginUIController::closeEditorsOf(const std::shared_ptr<Aestra::Audio::IPluginInstance>& instance) {
    closeNativeEditorsFor(instance);
    for (const auto& [weakEditor, weakInstance] : m_editorInstances) {
        const auto editor = weakEditor.lock();
        if (!editor || weakInstance.lock() != instance) continue;
        if (m_popupLayer && editor->getParent() == m_popupLayer) m_popupLayer->removeChild(editor);
        m_activeEditors.erase(std::remove(m_activeEditors.begin(), m_activeEditors.end(), editor), m_activeEditors.end());
    }
}

void PluginUIController::openPluginEditor(
    std::shared_ptr<Aestra::Audio::IPluginInstance> instance,
    void* parentWindow,
    const std::string& surfaceId) {

    if (!instance) return;

    // A sandboxed plugin (VST3/CLAP through OutOfProcessPluginInstance) owns its
    // editor window: the helper process creates it, attaches the plugin's real view
    // and pumps it while the command channel keeps serving audio (HelperEditorHost.h).
    //
    // First choice: the plugin's window inside an Aestra panel (X11), so it has the
    // panel's header, moves with it and resizes from its grip. An already open panel
    // for this plugin comes to the front instead of opening a second one.
    std::shared_ptr<NUIComponent> editorComp;
    const std::string& pluginId = instance->getInfo().id;
    if (instance->ownsEditorWindow()) {
        std::shared_ptr<NUIComponent> stalePanel;
        for (const auto& open : m_activeEditors) {
            auto panel = std::dynamic_pointer_cast<NativePluginPanel>(open);
            // Membership here, not the parent: an add made during this same event
            // dispatch is not parented yet, and a double-click can ask twice.
            if (!panel || panel->instance() != instance) continue;
            if (!panel->isEditorAlive()) {
                // The plugin closed its own editor. This panel is a dead frame; reopen below.
                stalePanel = open;
                break;
            }
            if (m_popupLayer && panel->getParent() == m_popupLayer) {
                m_popupLayer->removeChild(panel);
                m_popupLayer->addChild(panel); // last child draws on top
            }
            panel->setVisible(true);
            return;
        }
        if (stalePanel) {
            // Drop it before opening the replacement: the panel's destructor closes "its" editor, which by the
            // time create() runs would be the new one.
            if (m_popupLayer && stalePanel->getParent() == m_popupLayer) m_popupLayer->removeChild(stalePanel);
            m_activeEditors.erase(std::remove(m_activeEditors.begin(), m_activeEditors.end(), stalePanel),
                                  m_activeEditors.end());
            stalePanel.reset();
        }
        editorComp = NativePluginPanel::create(instance, m_platformBridge);
        if (editorComp) {
            Aestra::Log::info("[PluginUI] Opened " + pluginId + "'s own editor inside its panel");
        } else if (openNativeEditorWindow(instance)) {
            // Where embedding is not possible (Wayland without XWayland, Windows for
            // now), the plugin's window stands on its own.
            return;
        }
        // Otherwise the registry below is the fallback: a plugin with parameters
        // but no GUI gets the parameter editor.
    }

    // Which editor a plugin gets is data, not a branch: see PluginEditorRegistry.
    // A new special editor is a table row, and a typo'd plugin id can no longer
    // silently degrade to the generic editor because the ids are enumerable and
    // checked by PluginEditorRegistryTest.
    // One editor per plugin instance. Whatever surface key this open came from (the strip, the inspector, a
    // double-tap elsewhere), a live editor for the same instance is shown and raised, never doubled: two editors
    // on one plugin both drove its parameters (owner, 13 Dec 2026, with Keep Open).
    if (!editorComp && m_popupLayer) {
        m_editorInstances.erase(std::remove_if(m_editorInstances.begin(), m_editorInstances.end(),
                                               [](const auto& e) { return e.first.expired() || e.second.expired(); }),
                                m_editorInstances.end());
        for (const auto& [weakEditor, weakInstance] : m_editorInstances) {
            auto open = weakEditor.lock();
            if (!open || weakInstance.lock() != instance || open->getParent() != m_popupLayer) continue;
            m_popupLayer->removeChild(open);
            m_popupLayer->addChild(open); // last child draws on top
            open->setVisible(true);
            return;
        }
    }

    if (!editorComp)
        editorComp = pluginEditorFactoryFor(pluginId)(instance, m_platformBridge);

    // Close-wiring happens once, here, rather than in every arm. It stayed a
    // controller member rather than moving into the registry because it touches
    // m_popupLayer and m_activeEditors, which the registry cannot reach.
    if (auto editor = std::dynamic_pointer_cast<AestraPanelWindow>(editorComp)) {
        wireEditorClose(editor);
        attachPresetBar(editor, instance);
    }
    
    auto relayoutEditor = [&](const std::shared_ptr<NUIComponent>& editorComp,
                              float width,
                              float height) {
        if (!editorComp) return;

        if (auto delay = std::dynamic_pointer_cast<AestraDelayEditor>(editorComp)) {
            delay->onResize();
        } else if (auto drift = std::dynamic_pointer_cast<AestraDriftEditor>(editorComp)) {
            drift->onResize();
        } else if (auto eq = std::dynamic_pointer_cast<AestraEQEditor>(editorComp)) {
            eq->onResize();
        } else if (auto verb = std::dynamic_pointer_cast<AestraVerbEditor>(editorComp)) {
            verb->onResize();
        } else if (auto comp = std::dynamic_pointer_cast<AestraCompEditor>(editorComp)) {
            comp->onResize();
        } else if (auto limit = std::dynamic_pointer_cast<AestraLimitEditor>(editorComp)) {
            limit->onResize(static_cast<int>(width), static_cast<int>(height));
        } else if (auto sat = std::dynamic_pointer_cast<AestraSatEditor>(editorComp)) {
            sat->onResize(static_cast<int>(width), static_cast<int>(height));
        } else if (auto filter = std::dynamic_pointer_cast<AestraFilterEditor>(editorComp)) {
            filter->onResize(static_cast<int>(width), static_cast<int>(height));
        } else if (auto ott = std::dynamic_pointer_cast<AestraOTTEditor>(editorComp)) {
            ott->onResize(static_cast<int>(width), static_cast<int>(height));
        } else if (auto lfoEd = std::dynamic_pointer_cast<AestraLFOEditor>(editorComp)) {
            lfoEd->onResize(static_cast<int>(width), static_cast<int>(height));
        } else if (auto transientEd = std::dynamic_pointer_cast<AestraTransientEditor>(editorComp)) {
            transientEd->onResize(static_cast<int>(width), static_cast<int>(height));
        } else if (auto deEsser = std::dynamic_pointer_cast<AestraDeEsserEditor>(editorComp)) {
            deEsser->onResize(static_cast<int>(width), static_cast<int>(height));
        } else if (auto generic = std::dynamic_pointer_cast<GenericPluginEditor>(editorComp)) {
            generic->onResize();
#ifdef AESTRAUI_ENABLE_PREMIUM_EDITORS
        } else if (auto rumble = std::dynamic_pointer_cast<RumblePluginEditor>(editorComp)) {
            rumble->onResize(static_cast<int>(width), static_cast<int>(height));
#endif
        }
    };

    // Position the editor from its stored anchor (centred when never placed).
    // Every setBounds below takes a resolve result — the R4-editor guard entry
    // keys on the historical hand-centring shape (`editor->setBounds`, plus the
    // `setPosition` variant), so the local keeps the relayout lambda's
    // `editorComp` name and all geometry flows through resolveAnchoredPlacement
    // (see EditorSurfacePlacementTest).
    // Only the anchor persists; the size is always intrinsic.
    if (m_popupLayer && editorComp) {
        const auto editorBounds = editorComp->getBounds();
        const auto [reportedWidth, reportedHeight] = instance->getEditorSize();
        const auto intrinsic = EditorPlacement::editorIntrinsicBounds(editorBounds.width, editorBounds.height,
                                                                      reportedWidth, reportedHeight);

        const std::string key =
            EditorPlacement::editorSurfaceKey(surfaceId.empty() ? pluginId : surfaceId);
        std::optional<Layout::NUIAnchoredRect> stored;
        if (m_editorAnchorGetter) {
            stored = m_editorAnchorGetter(key);
        }
        const auto layerBounds = m_popupLayer->getBounds();
        const auto below = EditorPlacement::editorPlacementRegion(layerBounds.y, layerBounds.width, layerBounds.height,
                                                                  editorContentTop());
        Layout::NUIAnchoredRect preference =
            EditorPlacement::editorOpenPreference(stored, intrinsic.width, intrinsic.height);
        if (!stored.has_value()) {
            // Never placed by the user: step down and right of the centre, to the first place where no editor already showing
            // has its title bar covered or starts at the same spot, so an older one can still be clicked forward.
            std::vector<EditorPlacement::OpenEditor> showing;
            for (const auto& other : m_activeEditors) {
                if (!other || other == editorComp || !other->isVisible() || other->getParent() != m_popupLayer) continue;
                // Layer-local, as this function sets them (setBounds of windowToLocal below) and as drag end reads them;
                // only the region's offset in the layer is taken off (CodeRabbit, #1508: not the layer's origin too).
                const auto b = other->getBounds();
                showing.push_back({b.x - below.x, b.y - below.y, b.width, b.height});
            }
            preference = EditorPlacement::cascadedOpenPlacement(preference, showing, below.width, below.height);
        }
        const Layout::NUILocalRect localRegion(below.x, below.y, below.width, below.height);
        const bool holdSize = std::dynamic_pointer_cast<NativePluginPanel>(editorComp) != nullptr;
        const auto popupGlobal = m_popupLayer->getBounds(); // window-absolute: the layer's origin
        bool placementApplied = false;
        if (!popupGlobal.isEmpty() && !layerBounds.isEmpty()) {
            // Measured window frame: resolve there, convert back for setBounds.
            const Layout::NUIWindowPoint popupOrigin(popupGlobal.x, popupGlobal.y);
            const Layout::NUIWindowRect regionWindow = Layout::localToWindow(localRegion, popupOrigin);
            const auto placement = EditorPlacement::resolveEditorPlacement(preference, regionWindow, holdSize);
            if (placement.applicable) {
                editorComp->setBounds(Layout::windowToLocal(placement.resolved, popupOrigin).raw());
                placementApplied = true;
            }
        }
        if (!placementApplied) {
            // No measured frame, or a degenerate one: resolve the stored
            // anchor in the popup-local frame setBounds shares. Anchors are
            // translation-invariant, so the placement still honours the
            // stored anchor relative to the layer.
            const Layout::NUIWindowRect localRegionWindow(localRegion.x, localRegion.y, localRegion.width,
                                                          localRegion.height);
            const auto placement = EditorPlacement::resolveEditorPlacement(preference, localRegionWindow, holdSize);
            if (placement.applicable) {
                editorComp->setBounds(placement.resolved.raw());
            }
        }

        const auto placedBounds = editorComp->getBounds();
        relayoutEditor(editorComp, placedBounds.width, placedBounds.height);

        // A drag never resizes (editors have no resize handles): capture the
        // dropped anchor on drag end, with the current intrinsic size, and
        // persist it. The weak capture mirrors wireEditorClose — the callback
        // must not keep a destroyed editor alive.
        if (m_editorAnchorSaver) {
            if (auto panelWindow = std::dynamic_pointer_cast<AestraPanelWindow>(editorComp)) {
                std::weak_ptr<AestraPanelWindow> weakPanel = panelWindow;
                panelWindow->setOnWindowDragEnd(
                    [this, key, intrinsicW = intrinsic.width, intrinsicH = intrinsic.height, weakPanel]() {
                        auto livePanel = weakPanel.lock();
                        if (!livePanel || !m_popupLayer) {
                            return;
                        }
                        std::optional<Layout::NUIAnchoredRect> priorStored;
                        if (m_editorAnchorGetter) {
                            priorStored = m_editorAnchorGetter(key);
                        }
                        const Layout::NUIAnchoredRect prior =
                            EditorPlacement::editorOpenPreference(priorStored, intrinsicW, intrinsicH);
                        const auto dropped = livePanel->getBounds();
                        // Inbound clamp: only some editors enforce parent
                        // bounds while dragging, so saturate here uniformly.
                        const auto layer = m_popupLayer->getBounds();
                        const float clampedX =
                            std::clamp(dropped.x, 0.0f, std::max(0.0f, layer.width - dropped.width));
                        const float clampedY =
                            std::clamp(dropped.y, 0.0f, std::max(0.0f, layer.height - dropped.height));
                        const auto popupGlobalNow = m_popupLayer->getBounds();
                        if (popupGlobalNow.isEmpty()) {
                            return;
                        }
                        const Layout::NUIWindowPoint originNow(popupGlobalNow.x, popupGlobalNow.y);
                        const Layout::NUIWindowRect gestureWindow = Layout::localToWindow(
                            Layout::NUILocalRect(clampedX, clampedY, intrinsicW, intrinsicH), originNow);
                        const Layout::NUIWindowRect regionWindow = Layout::localToWindow(
                            Layout::NUILocalRect(0.0f, 0.0f, layer.width, layer.height), originNow);
                        m_editorAnchorSaver(key,
                                            Layout::captureAnchoredPlacement(gestureWindow, regionWindow, prior));
                    });
            }
        }

        // Layers (owner, 13 Dec 2026): panels (mixer, piano roll, Arsenal) are one tier; plugin windows sit above
        // all of them. A panel raised by a click reorders among the panels only (keepAlwaysOnTopLast), so a Keep
        // Open plugin opened from the mixer stays in front of it, and stays open when the mixer closes.
        editorComp->setAlwaysOnTop(true);
        m_popupLayer->addChild(editorComp);
        m_activeEditors.push_back(editorComp);
        m_editorInstances.emplace_back(editorComp, instance);
        m_editorKeys.erase(std::remove_if(m_editorKeys.begin(), m_editorKeys.end(),
                                          [](const auto& entry) { return entry.first.expired(); }),
                           m_editorKeys.end());
        m_editorKeys.emplace_back(editorComp, key);
        if (auto panelWindow = std::dynamic_pointer_cast<AestraPanelWindow>(editorComp))
            applyEditorMode(panelWindow, key);
    }
}

void PluginUIController::setOnScanComplete(
    std::function<void(int)> callback) {
    m_onScanComplete = std::move(callback);
}

void PluginUIController::setPlatformBridge(NUIPlatformBridge* bridge)
{
    m_platformBridge = bridge;
}

PluginListItem PluginUIController::convertToListItem(
    const Aestra::Audio::PluginInfo& info) const {
    
    PluginListItem item;
    item.id = info.id;
    item.name = info.name;
    item.vendor = info.vendor;
    item.version = info.version;
    item.category = info.category;
    
    // Format string
    switch (info.format) {
        case Aestra::Audio::PluginFormat::VST3:
            item.formatStr = "VST3";
            break;
        case Aestra::Audio::PluginFormat::CLAP:
            item.formatStr = "CLAP (Exp.)";
            break;
        default:
            item.formatStr = "Int";
            break;
    }
    
    // Type name
    switch (info.type) {
        case Aestra::Audio::PluginType::Effect:
            item.typeName = "Effect";
            break;
        case Aestra::Audio::PluginType::Instrument:
            item.typeName = "Instrument";
            break;
        case Aestra::Audio::PluginType::MidiEffect:
            item.typeName = "MIDI";
            break;
        case Aestra::Audio::PluginType::Analyzer:
            item.typeName = "Analyzer";
            break;
    }
    
    item.isFavorite = false;
    return item;
}

// ============================================================================
// PluginEditorWindow Implementation
// ============================================================================

struct PluginEditorWindow::Impl {
#ifdef _WIN32
    HWND hwnd = nullptr;
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
#endif
    int posX = 100;
    int posY = 100;
};

#ifdef _WIN32
LRESULT CALLBACK PluginEditorWindow::Impl::WindowProc(HWND hwnd, UINT msg, 
                                                       WPARAM wParam, LPARAM lParam) {
    PluginEditorWindow* self = reinterpret_cast<PluginEditorWindow*>(
        GetWindowLongPtr(hwnd, GWLP_USERDATA));
    
    switch (msg) {
        case WM_CLOSE:
            if (self) {
                self->close();
                if (self->m_onClose) {
                    self->m_onClose();
                }
            }
            return 0;
            
        case WM_DESTROY:
            return 0;
    }
    
    return DefWindowProc(hwnd, msg, wParam, lParam);
}
#endif

PluginEditorWindow::PluginEditorWindow()
    : m_impl(std::make_unique<Impl>()) {
}

PluginEditorWindow::~PluginEditorWindow() {
    close();
}

bool PluginEditorWindow::open(
    std::shared_ptr<Aestra::Audio::IPluginInstance> instance,
    const std::string& title, void* transientParent) {
#ifdef _WIN32
    (void)transientParent;
#endif
    
    if (!instance || !instance->hasEditor()) {
        return false;
    }
    
    if (m_isOpen) {
        close();
    }
    
    m_instance = instance;
    
    // Get preferred editor size
    auto [width, height] = instance->getEditorSize();
    if (width <= 0) width = 800;
    if (height <= 0) height = 600;
    
#ifdef _WIN32
    // A sandboxed plugin's window is made by the helper (V82-H8): an app window here would sit empty beside it.
    if (instance->ownsEditorWindow()) {
        if (!instance->openEditor(nullptr)) return false;
        m_isOpen = true;
        return true;
    }

    // Register window class (once)
    static bool classRegistered = false;
    static const wchar_t* CLASS_NAME = L"AestraPluginEditor";
    
    if (!classRegistered) {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = Impl::WindowProc;
        wc.hInstance = GetModuleHandle(nullptr);
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.lpszClassName = CLASS_NAME;
        RegisterClassExW(&wc);
        classRegistered = true;
    }
    
    // Convert title to wide string
    int titleLen = MultiByteToWideChar(CP_UTF8, 0, title.c_str(), -1, nullptr, 0);
    std::wstring wideTitle(titleLen, 0);
    MultiByteToWideChar(CP_UTF8, 0, title.c_str(), -1, &wideTitle[0], titleLen);
    
    // Create window
    RECT rect = {0, 0, width, height};
    AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);
    
    m_impl->hwnd = CreateWindowExW(
        0,
        CLASS_NAME,
        wideTitle.c_str(),
        WS_OVERLAPPEDWINDOW,
        m_impl->posX, m_impl->posY,
        rect.right - rect.left, rect.bottom - rect.top,
        nullptr,
        nullptr,
        GetModuleHandle(nullptr),
        nullptr
    );
    
    if (!m_impl->hwnd) {
        return false;
    }
    
    // Store this pointer
    SetWindowLongPtr(m_impl->hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    
    // Open plugin editor into window
    if (!instance->openEditor(m_impl->hwnd)) {
        DestroyWindow(m_impl->hwnd);
        m_impl->hwnd = nullptr;
        return false;
    }
    
    // Show window
    ShowWindow(m_impl->hwnd, SW_SHOW);
    UpdateWindow(m_impl->hwnd);
    
    m_isOpen = true;
    return true;
#else
    // Linux: a sandboxed plugin's window is the helper's, whatever the app does. The
    // helper creates it, attaches the plugin's own view and pumps it (HelperEditorHost.h),
    // so there is nothing here to attach to and an app window beside it would sit empty.
    // Only the sandbox helper reads the argument as a transient parent; in-process hosts would take it as an embed parent.
    if (!instance->openEditor(instance->ownsEditorWindow() ? transientParent : nullptr)) {
        return false;
    }
    m_isOpen = true;
    return true;
#endif
}

void PluginEditorWindow::close() {
    if (!m_isOpen) return;
    
    // The plugin may already be gone (its channel was deleted, taking the helper
    // with it), in which case there is no editor left to close.
    if (auto instance = m_instance.lock()) {
        instance->closeEditor();
    }
    
#ifdef _WIN32
    if (m_impl->hwnd) {
        DestroyWindow(m_impl->hwnd);
        m_impl->hwnd = nullptr;
    }
#endif
    
    m_isOpen = false;
    m_instance.reset();
}

bool PluginEditorWindow::isOpen() const {
    // A window whose plugin died is not open in any useful sense: the helper closed
    // it with the plugin. Reporting false lets the controller drop the entry instead
    // of holding a window nobody can close.
    return m_isOpen && !m_instance.expired();
}

void* PluginEditorWindow::getNativeHandle() const {
#ifdef _WIN32
    return m_impl->hwnd;
#else
    return nullptr;
#endif
}

std::shared_ptr<Aestra::Audio::IPluginInstance> PluginEditorWindow::getPluginInstance() const {
    return m_instance.lock();
}

bool PluginEditorWindow::bringToFront() {
    // A sandboxed plugin's window belongs to the helper process, so only the helper
    // can raise it. Ask first; the app-side handle below only exists for an
    // in-process editor, which owns a window this process created.
    if (auto instance = m_instance.lock()) {
        if (instance->raiseEditor()) return true;
    }
#ifdef _WIN32
    if (m_impl->hwnd) {
        SetForegroundWindow(m_impl->hwnd);
        return true;
    }
#endif
    // The window is gone: the user closed it with the plugin's own close button and
    // the app was never told. Clear it so the caller opens a fresh one instead of
    // asking a dead window to come forward.
    close();
    return false;
}

void PluginEditorWindow::setPosition(int x, int y) {
    m_impl->posX = x;
    m_impl->posY = y;
#ifdef _WIN32
    if (m_impl->hwnd) {
        SetWindowPos(m_impl->hwnd, nullptr, x, y, 0, 0, 
                     SWP_NOSIZE | SWP_NOZORDER);
    }
#endif
}

std::pair<int, int> PluginEditorWindow::getPosition() const {
#ifdef _WIN32
    if (m_impl->hwnd) {
        RECT rect;
        GetWindowRect(m_impl->hwnd, &rect);
        return {rect.left, rect.top};
    }
#endif
    return {m_impl->posX, m_impl->posY};
}

void PluginEditorWindow::setOnClose(std::function<void()> callback) {
    m_onClose = std::move(callback);
}



// ---------------------------------------------------------------------------------------------------------------
// Preset bar (FD-72): one per open plugin window, the same for Aestra's plugins and VST3/CLAP.
// ---------------------------------------------------------------------------------------------------------------

void PluginUIController::setPresetContextProvider(PresetContextProvider provider) {
    m_presetContext = std::move(provider);
    if (m_presetLibrary) return;
    namespace P = Aestra::Audio::Presets;
    m_presetLibrary = std::make_unique<P::PresetLibrary>(P::PresetLibrary::defaultUserRoot());
    // Presets the Verb kept in its own files (v0.8.2 and earlier) are copied into the library, once. Here, as the app
    // starts, and not with the first window: an update's backup of the old version may hold them, and that backup is
    // deleted one start later (UpdateNotifier::handleLastUpdate, which runs after this).
    P::importLegacyVerbPresets(*m_presetLibrary, P::legacyVerbPresetDirs());
}

void PluginUIController::attachPresetBar(const std::shared_ptr<AestraPanelWindow>& editor,
                                         const std::shared_ptr<Aestra::Audio::IPluginInstance>& instance) {
    if (!editor || !instance || !m_presetContext) return;
    // A double-click on one of this window's knobs puts it back to the plugin's default (AestraPanelWindow::handleKnobDrag).
    editor->setKnobDefaultsFrom(instance);
    auto context = m_presetContext(instance);
    if (!context) return;
    editor->setOnKnobMenu(context->knobMenu);
    auto session = std::make_unique<Aestra::Audio::Presets::PresetSession>(instance, *m_presetLibrary,
                                                                           context->trackName, context->record);
    if (context->saveToProject) session->setProjectPresets(context->projectPresets, context->saveToProject);
    std::weak_ptr<AestraPanelWindow> weak = editor;
    // A loaded preset, an undo or a flip of A/B changes every knob at once: the editor redraws from the plugin.
    session->setOnSoundChanged([weak] {
        if (auto e = weak.lock()) e->setDirty(true);
    });
    auto bar = std::make_shared<PluginPresetBar>(std::move(session));

    // The two-row header's power button and "···" menu (FD-73). Power is the plugin's own bypass parameter;
    // Reset puts every other parameter back to its default.
    std::weak_ptr<Aestra::Audio::IPluginInstance> weakPlugin = instance;
    auto bypassId = [weakPlugin]() -> std::optional<uint32_t> {
        if (auto p = weakPlugin.lock())
            for (const auto& param : p->getParameters())
                if (param.isBypass) return param.id;
        return std::nullopt;
    };
    PluginPresetBar::HeaderActions actions;
    if (bypassId()) {
        actions.isBypassed = [weakPlugin, bypassId]() {
            auto p = weakPlugin.lock();
            auto id = bypassId();
            return p && id && p->getParameterApproximate(*id) > 0.5f;
        };
        actions.setBypassed = [weak, weakPlugin, bypassId](bool on) {
            auto p = weakPlugin.lock();
            auto id = bypassId();
            if (!p || !id) return;
            p->setParameter(*id, on ? 1.0f : 0.0f);
            if (auto e = weak.lock()) e->setDirty(true);
        };
    }
    actions.openMenu = [this, weak, weakPlugin](const NUIPoint& at) {
        auto e = weak.lock();
        if (!e) return;
        std::string key;
        for (const auto& entry : m_editorKeys)
            if (entry.first.lock() == e) key = entry.second;
        auto reset = [weakPlugin, weak]() {
            auto p = weakPlugin.lock();
            if (!p) return;
            for (const auto& param : p->getParameters())
                if (!param.isBypass && !param.isReadOnly) p->setParameter(param.id, param.defaultValue);
            if (auto live = weak.lock()) live->setDirty(true);
        };
        showEditorMenu(e, key, at, std::move(reset));
    };
    bar->setHeaderActions(std::move(actions));
    editor->setTitleAccessory(bar);
    editor->setPanelContext(context->where);

    // Aestra's own plugins. Another maker's plugin can move its parameters by itself (its own LFO, a meter), which would
    // read as edits.
    if (instance->getInfo().format != Aestra::Audio::PluginFormat::Internal) return;
    PluginEditRecorder::Hooks hooks;
    hooks.record = context->record;
    hooks.historyVersion = context->historyVersion;
    hooks.automated = context->automated;
    std::weak_ptr<PluginPresetBar> weakBar = bar;
    hooks.presetBusy = [weakBar] {
        auto b = weakBar.lock();
        return b && (b->session().browsing() || b->session().comparing());
    };
    hooks.onWritten = [weak] {
        if (auto e = weak.lock()) e->setDirty(true);
    };
    editor->setEditRecorder(std::make_shared<PluginEditRecorder>(instance, std::move(hooks)));
}

void PluginUIController::recordPendingEdits(bool asLastSeen) {
    for (const auto& component : m_activeEditors)
        if (auto* editor = dynamic_cast<AestraPanelWindow*>(component.get()); editor && editor->editRecorder())
            editor->editRecorder()->recordPending(asLastSeen);
}

bool PluginUIController::routeKeyToPresetBar(const NUIKeyEvent& event) {
    for (const auto& comp : m_activeEditors)
        if (auto editor = std::dynamic_pointer_cast<AestraPanelWindow>(comp))
            if (editor->routeKeyToAccessory(event)) return true;
    return false;
}

} // namespace AestraUI

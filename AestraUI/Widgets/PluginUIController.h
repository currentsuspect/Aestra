// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "GenericPluginEditor.h"
#include "Helpers/MixerPluginListPolicy.h"
#include "Helpers/PluginPaletteRows.h"
#include "NUIComponent.h"
#include "NUITypes.h"
#include "PluginBrowserPanel.h"
#include "PanelMode.h"
#include "../Layout/NUIAnchoredPlacement.h"

// Forward declaration
class NUIPlatformBridge;

// AestraAudio includes
#include <PluginHost.h>
#include <PluginScanner.h>
#include <PluginManager.h>
#include <EffectChain.h>
#include "Presets/PresetLibrary.h"
#include "Presets/PresetSession.h"

#include <functional>
#include <memory>
#include "Events/Connection.h"
#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#ifdef AESTRAUI_ENABLE_PREMIUM_EDITORS
#include "RumblePluginEditor.h"
#endif

namespace Aestra {
namespace Audio {
class TrackManager;
}
} // namespace Aestra

namespace AestraUI {
class NUIContextMenu;
class UIMixerPluginDropdown;
class PluginEditorWindow;

/**
 * @brief Controller that bridges plugin UI widgets to AestraAudio backend
 * 
 * This class connects:
 * - PluginBrowserPanel to PluginScanner for discovery
 * - PluginBrowserPanel to PluginManager for loading
 * - EffectChainRack to MixerChannel::EffectChain
 * 
 * Usage:
 * @code
 *   auto controller = std::make_shared<PluginUIController>();
 *   controller->setPluginScanner(scanner);
 *   controller->setPluginManager(manager);
 *   controller->bindBrowser(browserPanel);
 *   controller->bindEffectRack(rackWidget, effectChain);
 * @endcode
 */
class PluginUIController {
public:
    /** @brief Construct the plugin UI controller. */
    PluginUIController();
    /** @brief Destroy the plugin UI controller and owned popup/editor widgets. */
    ~PluginUIController();
    
    // ==============================
    // Backend References
    // ==============================
    
    /**
     * @brief Set the plugin scanner (for discovery)
     * @param scanner Plugin scanner used to populate the browser.
     */
    void setPluginScanner(Aestra::Audio::PluginScanner* scanner);
    
    /**
     * @brief Set the plugin manager (for loading instances)
     * @param manager Plugin manager used to create plugin instances.
     */
    void setPluginManager(Aestra::Audio::PluginManager* manager);
    
    /**
     * @brief Set the component to use as a layer for popups (menus, etc)
     * @param layer Popup-layer component that owns transient menus and editors.
     */
    void setPopupLayer(NUIComponent* layer);


    /**
     * @brief Provide the current mixer plugin catalog for on-demand popups.
     *
     * The quick-add menus created per click for the inspector rack's
     * "+ Add Insert" slot are throwaway UIMixerPluginDropdown instances —
     * unlike the mixer strip's persistent dropdown they receive no catalog
     * republish, so without this provider they open empty. The app layer
     * owns the scanned-plugin → MixerPluginEntry mapping.
     */
    void setMixerCatalogProvider(std::function<std::vector<Aestra::Components::MixerPluginEntry>()> provider);

    /// The finder's Recent and Favorites (read) and where a use is recorded (the plugin browser owns both),
    /// and what Tab / the footer opens. Applied to every finder this controller opens.
    void setFinderPicks(std::function<Aestra::Components::PalettePicks()> read, std::function<void(const std::string&)> recordUse) {
        m_finderPicksRead = std::move(read);
        m_finderRecordUse = std::move(recordUse);
    }
    /// The finder's "Scan for plugins": who runs it, and where it is (kept for finders opened later).
    void setOnScanPlugins(std::function<void()> callback) { m_onScanPlugins = std::move(callback); }
    void setFinderScanState(Aestra::Components::PluginScanState state);
    /// A scan finished: an open finder takes the new catalog and re-runs its search in place.
    void refreshOpenPicker(std::vector<Aestra::Components::MixerPluginEntry> entries);
    using BrowseAllHandler = std::function<void(const std::string& query, Aestra::Components::PaletteInsertTarget target)>;
    void setOnBrowseAllPlugins(BrowseAllHandler callback) { m_onBrowseAllPlugins = std::move(callback); }

    /**
     * @brief Provide editor-anchor persistence (V8-C14 step 5b).
     *
     * The controller owns geometry but must not own the store (the store
     * lives app-side; AestraUI must not include Source/). The app supplies
     * two callbacks over `editor.<surfaceId>` keys carrying NUIAnchoredRect
     * records: the getter returns the stored anchor (size ignored — the
     * record is anchor-only in practice), the saver persists the captured
     * anchor with the current intrinsic size. Either may be empty, in which
     * case editors open centred and drags persist nothing.
     */
    using EditorAnchorGetter = std::function<std::optional<Layout::NUIAnchoredRect>(const std::string& key)>;
    using EditorAnchorSaver =
        std::function<void(const std::string& key, const Layout::NUIAnchoredRect& anchor)>;
    void setEditorAnchorProvider(EditorAnchorGetter getter, EditorAnchorSaver saver);

    /**
     * @brief Provide the plugin editors' shared panel mode (SPEC 3 section 1.1).
     *
     * One mode for every editor: Floating/Docked and Contextual/Keep Open. Without a provider
     * editors keep their original behaviour (floating, closing on a press outside).
     */
    using EditorModeGetter = std::function<PanelMode()>;
    using EditorModeSaver = std::function<void(const PanelMode&)>;
    void setEditorModeProvider(EditorModeGetter getter, EditorModeSaver saver);

    /// What the preset bar needs to know about a plugin that is opening (FD-72): the track it is on, where its
    /// undo steps go, and the project's own presets. Nothing returned = no bar for that plugin.
    struct PresetContext {
        std::string trackName;
        /// Where it sits, for the header's context text: "Channel 1 · Insert 2". Empty shows nothing.
        std::string where;
        int colorIndex = -1; ///< the colour of the track it is on; -1 for none (Master)
        std::function<void(std::shared_ptr<Aestra::Audio::ICommand>)> record;
        std::function<uint64_t()> historyVersion; ///< CommandHistory::mutationCount
        std::function<std::vector<uint32_t>()> automated; ///< parameters of this plugin that automation drives
        std::function<void(uint32_t param, const NUIPoint& at)> knobMenu; ///< a right-click on one of its knobs
        Aestra::Audio::Presets::PresetSession::ProjectPresets projectPresets;
        Aestra::Audio::Presets::PresetSession::SaveToProject saveToProject;
    };
    /// Opens @p menu in front of every plugin window, and closes the one that was open. Also for a menu the app makes.
    void showEditorMenuOnTop(const std::shared_ptr<NUIContextMenu>& menu, const NUIPoint& at);
    /// Closes every effect window the producer has not set to stay open, to show what is behind them.
    void closeEditorsNotKept();
    using PresetContextProvider =
        std::function<std::optional<PresetContext>(const std::shared_ptr<Aestra::Audio::IPluginInstance>&)>;
    /// Also opens the preset library, and copies the Verb's old presets into it the first time.
    void setPresetContextProvider(PresetContextProvider provider);
    /// Records a scroll or key edit still waiting to end, in every open plugin window (CommandHistory::setOnBeforeChange).
    void recordPendingEdits(bool asLastSeen);
    /// Keys for an open preset browser or Save form; true when one took the key.
    bool routeKeyToPresetBar(const NUIKeyEvent& event);

    /** @brief Bring every open editor fully inside the popup layer (View > Gather Panels). */
    void gatherEditors();
    /** @brief Centre every open editor and forget its stored position (View > Reset Panel Positions). */
    void resetEditorPositions();

    // ==============================
    // Browser Binding
    // ==============================
    
    /**
     * @brief Bind a PluginBrowserPanel to this controller
     * 
     * This wires up:
     * - Scan button to trigger scanner
     * - Scan progress to update UI
     * - Plugin list from scanner results
     * - Double-click to load plugin
     */
    void bindBrowser(PluginBrowserPanel* browser);
    
    /**
     * @brief Unbind the browser
     */
    void unbindBrowser();
    
    /**
     * @brief Refresh browser plugin list from scanner
     */
    void refreshBrowserList();
    
    /**
     * @brief Start a plugin scan
     */
    void startScan();
    
    // ==============================
    // Effect Rack Binding
    // ==============================
    
    /**
     * @brief Bind an EffectChainRack to a mixer channel's effect chain
     * @param rack Rack widget to populate.
     * @param trackManager Track manager owning the channel (id 0 = master).
     * @param channelId Stable mixer channel identity — the chain is resolved
     *        fresh at refresh/callback time so a deleted channel can never
     *        leave the rack pointing at freed memory.
     */
    void bindEffectRack(EffectChainRack* rack, Aestra::Audio::TrackManager* trackManager, uint32_t channelId);

    /// Open the editor of insert @p slot on channel @p channelId (0 = master), the same window a click on the
    /// inspector's rack opens. A mixer strip's insert names call this (owner, 13 Dec 2026).
    void openInsertEditor(Aestra::Audio::TrackManager* trackManager, uint32_t channelId, int slot);
    
    /**
     * @brief Unbind effect rack
     * @param rack Rack widget to detach.
     */
    void unbindEffectRack(EffectChainRack* rack);
    
    /**
     * @brief Refresh rack display from effect chain state
     * @param rack Rack widget to refresh.
     */
    void refreshRackDisplay(EffectChainRack* rack);
    
    // ==============================
    // Plugin Loading
    // ==============================
    
    /**
     * @brief Load a plugin into an effect slot
     * @param pluginId Plugin ID to load
     * @param chain Target effect chain
     * @param slot Slot index (0-9)
     * @return true on success
     */
    bool loadPluginToSlot(const std::string& pluginId, 
                          Aestra::Audio::EffectChain* chain, 
                          int slot);
    
    /**
     * @brief Remove plugin from slot
     * @param chain Target effect chain.
     * @param slot Slot index to clear.
     */
    void removePluginFromSlot(Aestra::Audio::EffectChain* chain, int slot);
    
    /**
     * @brief Open plugin editor window
     * @param instance Plugin instance
     * @param parentWindow Native parent window handle
     * @param surfaceId Stable per-instance identity for position persistence
     * (e.g. channel/slot/plugin coordinates); the stored key is
     * `editor.<surfaceId>`. Empty falls back to the plugin type id, which
     * shares one position across same-type editors.
     */
    void openPluginEditor(std::shared_ptr<Aestra::Audio::IPluginInstance> instance, void* parentWindow = nullptr,
                          const std::string& surfaceId = "");
    
    // ==============================
    // Callbacks
    // ==============================
    
    /**
     * @brief Event payload for plugin loaded signal.
     */
    struct PluginLoadedEvent {
        std::string pluginId;
        int slot{-1};
    };

    /** @brief Signal emitted when a plugin is loaded into a slot. */
    Aestra::Events::Signal<PluginLoadedEvent> pluginLoaded;

    /**
     * @brief Signal emitted when a bound effect chain changes and the audio graph needs republishing.
     */
    Aestra::Events::Signal<void> effectChainChanged;

    /** @brief Close every editor of @p instance, the plugin's own and Aestra's: the plugin crashed and is being replaced. */
    void closeEditorsOf(const std::shared_ptr<Aestra::Audio::IPluginInstance>& instance);
    
    /**
     * @brief Set callback when scan completes
     * @param callback Callback receiving the discovered plugin count.
     */
    void setOnScanComplete(std::function<void(int pluginCount)> callback);

    /**
     * @brief Set the platform bridge for cursor capture
     * @param bridge Platform bridge to propagate to plugin editors
     */
    void setPlatformBridge(NUIPlatformBridge* bridge);

    // Convert PluginInfo to PluginListItem for UI
    PluginListItem convertToListItem(const Aestra::Audio::PluginInfo& info) const;

private:

    // Wire an editor's close callback. Captures the editor by weak_ptr (so the
    // callback does not form a retain cycle that leaks the editor), and removes
    // it from the popup layer and the active-editor list on close. removeChild()
    // is deferred while an event dispatch is in flight, so the removal is safe
    // even though close fires from within the editor's own onMouseEvent.
    template <typename EditorT>
    void wireEditorClose(const std::shared_ptr<EditorT>& editor) {
        std::weak_ptr<EditorT> weak = editor;
        editor->setOnClose([this, weak]() {
            auto ed = weak.lock();
            if (!ed) return;
            std::shared_ptr<NUIComponent> comp = ed;
            if (m_popupLayer) m_popupLayer->removeChild(comp);
            m_activeEditors.erase(std::remove(m_activeEditors.begin(), m_activeEditors.end(), comp),
                                  m_activeEditors.end());
        });
    }

    // Backend references
    Aestra::Audio::PluginScanner* m_scanner = nullptr;
    Aestra::Audio::PluginManager* m_manager = nullptr;
    
    // Platform bridge for cursor capture
    NUIPlatformBridge* m_platformBridge = nullptr;
    
    // Bound widgets
    PluginBrowserPanel* m_browser = nullptr;
    
    // Rack bindings (rack -> stable channel identity). The chain is resolved
    // fresh at use time (resolveBoundChain), never cached: a channel can die
    // with its chain at any moment, and a raw chain pointer in the binding is
    // what made refreshRackDisplay crash in getPlugin() — three SEGVs on
    // 2026-08-16, two more after the first fix (22:04, 22:19).
    struct RackBinding {
        EffectChainRack* rack;
        Aestra::Audio::TrackManager* trackManager;
        uint32_t channelId;
    };
    std::vector<RackBinding> m_rackBindings;

    /** Resolve the live chain for a bound rack, or nullptr when the channel
     * (or its chain) no longer exists. Channel id 0 = master channel. */
    Aestra::Audio::EffectChain* resolveBoundChain(EffectChainRack* rack);

    /**
     * @brief Open the plugin finder for a rack slot.
     * @param rack Rack whose slot is being filled.
     * @param slot Slot index to fill.
     * @param replacing True when the slot already holds a plugin that the choice
     *        replaces in place (its editor closes, the chain order is kept);
     *        false for the empty slot's "Add an effect" row.
     */
    void openPluginPicker(EffectChainRack* rack, int slot, bool replacing);
    
    // effectChainChanged is a scoped subscription signal for effect-chain mutations.
    std::function<void(int)> m_onScanComplete;
    
    // UI components for popups
    NUIComponent* m_popupLayer = nullptr;
    /// Window y of the first row below the app's title bar: the popup layer's parent is the content area.
    float editorContentTop() const { return m_popupLayer && m_popupLayer->getParent() ? m_popupLayer->getParent()->getBounds().y : 0.0f; }
    std::shared_ptr<UIMixerPluginDropdown> m_activeMenu;
    std::vector<std::shared_ptr<NUIComponent>> m_activeEditors;
    /// Which plugin instance each open built-in editor drives, so opening that instance again raises its editor
    /// instead of building a second one on the same parameters (owner, 13 Dec 2026).
    std::vector<std::pair<std::weak_ptr<NUIComponent>, std::weak_ptr<Aestra::Audio::IPluginInstance>>> m_editorInstances;

    // Sandboxed plugins draw their GUI in a window the helper process owns
    // (OutOfProcessPluginInstance::ownsEditorWindow). Those windows are not NUI
    // components: they never enter m_activeEditors, and this vector is their only
    // owner. Closing one is the app's job even though the drawing is not.
    std::vector<std::shared_ptr<PluginEditorWindow>> m_nativeEditors;
    bool openNativeEditorWindow(const std::shared_ptr<Aestra::Audio::IPluginInstance>& instance);
    void closeNativeEditorsFor(const std::shared_ptr<Aestra::Audio::IPluginInstance>& instance);
    PresetContextProvider m_presetContext;
    std::unique_ptr<Aestra::Audio::Presets::PresetLibrary> m_presetLibrary;
    void attachPresetBar(const std::shared_ptr<AestraPanelWindow>& editor,
                         const std::shared_ptr<Aestra::Audio::IPluginInstance>& instance);

    // Catalog source for on-demand popup menus (see setMixerCatalogProvider)
    std::function<std::vector<Aestra::Components::MixerPluginEntry>()> m_mixerCatalogProvider;
    std::function<Aestra::Components::PalettePicks()> m_finderPicksRead;
    std::function<void(const std::string&)> m_finderRecordUse;
    BrowseAllHandler m_onBrowseAllPlugins;
    std::function<void()> m_onScanPlugins;
    Aestra::Components::PluginScanState m_scanState;
    /// "Insert on Vox" / "Replace insert 2": what the full list's button says for a rack slot.
    std::string pickerTargetLabel(EffectChainRack* rack, int slot, bool replacing) const;
    /// Seat @p pluginId in @p slot of @p rack's chain (replacing closes the old plugin's editor first).
    void insertFromPicker(EffectChainRack* rack, int slot, bool replacing, const std::string& pluginId);

    // Editor-anchor persistence (V8-C14 step 5b; provided by the app layer).
    EditorAnchorGetter m_editorAnchorGetter;
    EditorAnchorSaver m_editorAnchorSaver;
    EditorModeGetter m_editorModeGetter;
    EditorModeSaver m_editorModeSaver;
    std::vector<std::pair<std::weak_ptr<NUIComponent>, std::string>> m_editorKeys; ///< editor -> its anchor key
    void applyEditorMode(const std::shared_ptr<AestraPanelWindow>& editor, const std::string& anchorKey);
    std::weak_ptr<NUIContextMenu> m_openEditorMenu; // at most one plugin title-bar menu at a time
    void showEditorMenu(const std::shared_ptr<AestraPanelWindow>& editor, const std::string& anchorKey,
                        const NUIPoint& at, std::function<void()> resetToDefault = {});
    void placeEditorComp(const std::shared_ptr<NUIComponent>& editorComp, double anchorX, double anchorY);
    void centreEditor(const std::shared_ptr<NUIComponent>& editorComp, const std::string& anchorKey);
};

/**
 * @brief Floating window for hosting plugin editor GUIs
 * 
 * This creates a native window that hosts the plugin's own GUI.
 * Plugins draw directly into this window via their format-specific
 * mechanisms (VST3 IPlugView, CLAP gui extension).
 */
class PluginEditorWindow {
public:
    /** @brief Construct a floating plugin editor window. */
    PluginEditorWindow();
    /** @brief Destroy the floating plugin editor window. */
    ~PluginEditorWindow();
    
    /**
     * @brief Open editor for a plugin instance
     * @param instance Plugin instance with editor support
     * @param title Window title
     * @param transientParent Linux: the app's own X11 window id (null under native Wayland); a sandboxed plugin's
     *        own window is made transient for it so it stays above the app. Ignored elsewhere.
     * @return true if window opened successfully
     */
    bool open(std::shared_ptr<Aestra::Audio::IPluginInstance> instance,
              const std::string& title = "Plugin Editor", void* transientParent = nullptr);
    
    /**
     * @brief Close the editor window
     */
    void close();
    
    /**
     * @brief Check if window is currently open
     * @return True when the native editor window is open.
     */
    bool isOpen() const;
    
    /**
     * @brief Get the native window handle
     * @return Platform-specific native window handle.
     */
    void* getNativeHandle() const;
    
    /**
     * @brief Get the plugin instance being edited
     * @return Shared pointer to the currently edited plugin instance.
     */
    std::shared_ptr<Aestra::Audio::IPluginInstance> getPluginInstance() const;
    
    /**
     * @brief Bring window to front
     * @return True when the window is still on screen and was raised. False means the
     * window is gone (the user closed it with its own button, where the host owns it)
     * and the caller should open a new one.
     */
    bool bringToFront();
    
    /**
     * @brief Set window position
     * @param x New window x position.
     * @param y New window y position.
     */
    void setPosition(int x, int y);
    
    /**
     * @brief Get window position
     * @return Current window position pair.
     */
    std::pair<int, int> getPosition() const;
    
    /**
     * @brief Set callback for when window closes
     * @param callback Callback invoked after the editor window closes.
     */
    void setOnClose(std::function<void()> callback);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
    
    // Weak on purpose. The chain owns the plugin; a window that owned it too would
    // keep a deleted channel's plugin (and, for a sandboxed plugin, its helper
    // process) alive for as long as the window exists — which is until the app
    // quits, since nothing else would ever close it.
    std::weak_ptr<Aestra::Audio::IPluginInstance> m_instance;
    std::function<void()> m_onClose;
    bool m_isOpen = false;
};

} // namespace AestraUI

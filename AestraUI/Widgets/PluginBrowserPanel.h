// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "../Core/NUISkin.h"
#include "NUIComponent.h"
#include "NUIDoubleClick.h"
#include "NUITypes.h"
#include "NUICoreWidgets.h"
#include <array>
#include <functional>
#include <optional>
#include <memory>
#include <string>
#include <vector>
#include <mutex>
#include <unordered_set>
#include <fstream>

namespace AestraUI {

// Forward declarations
class NUIContextMenu;

/**
 * @brief Plugin list item for display in the browser
 */
struct PluginListItem {
    std::string id;              ///< Unique plugin ID
    std::string name;            ///< Plugin display name
    std::string vendor;          ///< Plugin vendor/manufacturer
    std::string version;         ///< Version string
    std::string category;        ///< Category string (Effect, Instrument, etc.)
    std::string formatStr;       ///< "VST3", "CLAP (Exp.)", or "Int"
    std::string typeName;        ///< "Effect", "Instrument", "Analyzer"
    bool isFavorite = false;     ///< User has marked as favorite
};

/**
 * @brief Comprehensive plugin browser panel
 *
 * Features:
 * - Category tabs (All, Effects, Instruments, VST3, CLAP)
 * - Search bar with real-time filtering
 * - Scrollable plugin list
 * - Plugin info display on hover
 * - Double-click to load callback
 * - Favorites system with persistence
 *
 * Usage:
 * @code
 *   auto browser = std::make_shared<PluginBrowserPanel>();
 *   browser->setPluginList(plugins);
 *   browser->setOnPluginSelected([](const PluginListItem& p) {
 *       // Load the plugin
 *   });
 * @endcode
 */
class PluginBrowserPanel : public NUIComponent {
public:
    PluginBrowserPanel();
    ~PluginBrowserPanel() override = default;

    // ==============================
    // NUIComponent Overrides
    // ==============================

    void onRender(NUIRenderer& renderer) override;
    bool onMouseEvent(const NUIMouseEvent& event) override;
    bool onKeyEvent(const NUIKeyEvent& event) override;
    void onFocusLost() override;
    void onUpdate(double deltaTime) override;

    // ==============================
    // Plugin Data
    // ==============================

    /**
     * @brief Set the list of available plugins
     */
    void setPluginList(const std::vector<PluginListItem>& plugins);

    /**
     * @brief Get current plugin list (may be filtered)
     */
    const std::vector<PluginListItem>& getPluginList() const { return m_filteredPlugins; }

    /**
     * @brief Get all plugins (unfiltered)
     */
    const std::vector<PluginListItem>& getAllPlugins() const { return m_allPlugins; }

    // ==============================
    // Filtering & Search
    // ==============================

    enum class PluginTypeFilter { All, Effects, Instruments };
    enum class PluginFormatFilter { All, VST3, CLAP };

    /**
     * @brief Set type filter (All, Effects, Instruments)
     */
    void setTypeFilter(PluginTypeFilter filter);
    PluginTypeFilter getTypeFilter() const { return m_typeFilter; }

    /**
     * @brief Set format filter (All, VST3, CLAP)
     */
    void setFormatFilter(PluginFormatFilter filter);
    PluginFormatFilter getFormatFilter() const { return m_formatFilter; }

    /**
     * @brief Toggle favorites-only filter
     */
    void setShowFavoritesOnly(bool show);
    bool getShowFavoritesOnly() const { return m_showFavoritesOnly; }

    /**
     * @brief Set search query
     */
    void setSearchQuery(const std::string& query);
    const std::string& getSearchQuery() const { return m_searchQuery; }

    // ==============================
    // Selection
    // ==============================

    /**
     * @brief Get currently selected plugin (if any)
     */
    const PluginListItem* getSelectedPlugin() const;

    /**
     * @brief Select plugin by ID
     */
    void selectPlugin(const std::string& id);

    /**
     * @brief Clear selection
     */
    void clearSelection();

    /**
     * @brief Move the selection through the filtered list (spec item 4).
     *
     * Same selection identity as a single click (fires onPluginSelected),
     * clamped at the ends; a fresh list starts at the top (Down) or bottom
     * (Up). No-op on an empty list.
     */
    void moveSelection(int delta);

    /**
     * @brief Load the highlighted plugin (spec item 4).
     *
     * Same action as a single click (fires onPluginLoadRequested). No-op
     * without a valid selection.
     */
    void activateSelected();

    /**
     * @brief Target scroll offset (the lerped scroll converges here).
     */
    float getTargetScrollOffset() const { return m_targetScrollOffset; }

    /**
     * @brief Scroll just enough to bring the selection into view.
     */
    void ensureSelectionVisible();

    // ==============================
    // Favorites
    // ==============================

    /**
     * @brief Toggle favorite status for a plugin
     */
    void toggleFavorite(const std::string& pluginId);

    /**
     * @brief Get favorite plugin IDs
     */
    std::vector<std::string> getFavorites() const;

    /**
     * @brief Persist favorites through the app's UI-state store (V8-C14).
     *
     * AestraUI must not include the store, so the app supplies two callbacks, as for
     * editor anchors (step 5b). A stored list wins. With nothing stored yet, the
     * favorites already read from the legacy favorites.json are written once into
     * the store (one-way import; the old file is left alone). Without a provider the
     * panel keeps using favorites.json.
     */
    using FavoritesLoader = std::function<std::optional<std::vector<std::string>>()>;
    using FavoritesSaver = std::function<void(const std::vector<std::string>&)>;
    void setFavoritesProvider(FavoritesLoader load, FavoritesSaver save);

    // ==============================
    // Recents (V8-S5)
    // ==============================

    /** @brief Most recently loaded first; at most kMaxRecents. */
    const std::vector<std::string>& getRecents() const { return m_recents; }
    /** @brief Note that @p pluginId was loaded: it moves to the front of the recents. */
    void recordRecent(const std::string& pluginId);
    /** @brief Show only recently loaded plugins, newest first. */
    void setShowRecentOnly(bool show);
    bool getShowRecentOnly() const { return m_showRecentOnly; }
    /** @brief Same arrangement as favorites: a stored list wins; without a provider recents last for the session. */
    void setRecentsProvider(FavoritesLoader load, FavoritesSaver save);
    static constexpr size_t kMaxRecents = 12;

    // ==============================
    // Callbacks
    // ==============================

    /**
     * @brief Set callback for plugin selection (single click)
     */
    void setOnPluginSelected(std::function<void(const PluginListItem&)> callback);

    /**
     * @brief Set callback for plugin load (double click)
     */
    void setOnPluginLoadRequested(std::function<void(const PluginListItem&)> callback);

    /**
     * @brief Set callback for scan request
     */
    void setOnScanRequested(std::function<void()> callback);

    // ==============================
    // Scanning State
    // ==============================

    /**
     * @brief Set scanning state (shows progress indicator)
     */
    void setScanning(bool scanning, float progress = 0.0f);
    bool isScanning() const { return m_scanning; }

    /**
     * @brief Set scanning status text
     */
    void setScanStatus(const std::string& status);

private:
    // Internal methods
    void applyFilters();
    void renderHeaderBar(NUIRenderer& renderer);
    void renderFilterBar(NUIRenderer& renderer);
    void renderPluginList(NUIRenderer& renderer);
    void renderPluginRow(NUIRenderer& renderer, const PluginListItem& plugin,
                         int index, float yOffset);
    void renderScanProgress(NUIRenderer& renderer);
    int hitTestRow(int y) const;
    NUIRect getScanButtonRect() const;

    // Favorites persistence
    void loadFavorites();
    void saveFavorites();
    int recentRank(const std::string& id) const; ///< position in the recents, -1 if absent
    void requestLoad(const PluginListItem& plugin); ///< notes the recent, then asks the app to load

    // Filter pill hit testing
    struct FilterPillHit {
        enum Type { None, TypeAll, TypeFX, TypeInst, FormatVST3, FormatCLAP, Fav, Recent } type;
        NUIRect bounds;
    };
    std::vector<FilterPillHit> m_filterPillHits;
    int m_hoveredPillIndex = -1;

    // Data
    std::vector<PluginListItem> m_allPlugins;
    std::vector<PluginListItem> m_filteredPlugins;
    std::unordered_set<std::string> m_favoritesSet; // O(1) lookup, persisted to disk
    FavoritesSaver m_favoritesSaver;                // set by setFavoritesProvider(); else favorites.json

    // Search & Filter
    std::string m_searchQuery;
    PluginTypeFilter m_typeFilter = PluginTypeFilter::All;
    PluginFormatFilter m_formatFilter = PluginFormatFilter::All;
    bool m_showFavoritesOnly = false;
    bool m_showRecentOnly = false;
    std::vector<std::string> m_recents;
    FavoritesSaver m_recentsSaver;

    // UI State
    int m_selectedIndex = -1;
    int m_hoveredIndex = -1;
    int m_hoveredRow = -1;
    bool m_searchFocused = false;
    float m_scrollOffset = 0.0f;
    float m_targetScrollOffset = 0.0f;

    // Star hit rects (parallel to m_filteredPlugins, rebuilt each render)
    std::vector<NUIRect> m_favoriteRects;

    // Scanning
    bool m_scanning = false;
    float m_scanProgress = 0.0f;
    std::string m_scanStatus;

    mutable std::recursive_mutex m_uiMutex; // Safe UI updates from background threads (recursive for callback calls)

    // Callbacks
    std::function<void(const PluginListItem&)> m_onPluginSelected;
    std::function<void(const PluginListItem&)> m_onPluginLoadRequested;
    std::function<void()> m_onScanRequested;

    // Double-click detection
    double m_lastClickTime = 0.0;
    int m_lastClickIndex = -1;

    // Drag initiation
    bool m_isPressed = false;
    int m_pressedIndex = -1;
    NUIPoint m_dragStartPos;

    // Layout constants
    static constexpr float ROW_HEIGHT = 40.0f;
    static constexpr float HEADER_BAR_HEIGHT = 38.0f;
    static constexpr float FILTER_BAR_HEIGHT = 52.0f;
    static constexpr float SEARCH_HEIGHT = 0.0f;
    // The panel bounds cover the file browser from just below its search bar; this
    // pushes the panel's own header/filters/list down so they sit clear of the
    // search bar while the panel background still covers the file list behind it.
    static constexpr float CONTENT_TOP_PAD = 4.0f;
};

/**
 * @brief Effect chain rack UI for mixer channel inserts
 *
 * Displays up to 10 effect slots with:
 * - Drag-and-drop reordering
 * - Bypass toggles per slot
 * - Click to open plugin editor
 * - Slot context menu
 */
class NUIPlatformBridge;

class EffectChainRack : public NUIComponent {
public:
    /// Ceiling on rows the rack can hold. Mirrors Audio::EffectChain::kMaxSlots
    /// (asserted in PluginUIController.cpp, which sees both). The rack shows only
    /// the populated rows plus one "+ Add insert" row, so a larger ceiling costs
    /// nothing until a chain actually grows (V8-S3).
    static constexpr int MAX_SLOTS = 64;
    /// Rows shown as drop targets during a reorder drag when the chain is short.
    static constexpr int INITIAL_SLOTS = 10;

    struct EffectSlotInfo {
        std::string name;       ///< Plugin name or "Empty"
        bool bypassed = false;  ///< Slot bypass state
        bool isEmpty = true;    ///< No plugin loaded
        float dryWet = 1.0f;    ///< Dry/Wet mix (0.0 - 1.0), default 1.0 (Wet)
        bool pendingRemoval = false; ///< UI is waiting for engine to confirm removal
        bool nonFiniteOutputFault = false; ///< Auto-bypassed after unsafe plugin output
        bool stopped = false; ///< The plugin crashed: the row offers Restart in place of the power key and the dry/wet
    };

    EffectChainRack();
    ~EffectChainRack() override; // cancels an active knob capture (see .cpp)

    /// The clip the rack is drawn inside (the inspector's scrolling viewport). The renderer keeps one clip, not a
    /// stack, so the rack clips to the overlap of this and its own bounds and puts this back when it is done.
    void setOuterClip(std::optional<NUIRect> clip) { m_outerClip = clip; }

    /** Platform bridge for dry/wet knob cursor capture (may be null in tests). */
    void setPlatformBridge(NUIPlatformBridge* bridge) { m_platformBridge = bridge; }

    void onRender(NUIRenderer& renderer) override;
    bool onMouseEvent(const NUIMouseEvent& event) override;

    /**
     * @brief Update slot info
     */
    void setSlot(int index, const EffectSlotInfo& info);
    const EffectSlotInfo& getSlot(int index) const;

    /**
     * @brief Callbacks
     */
    void setOnSlotClicked(std::function<void(int slot)> callback);
    void setOnSlotBypassToggled(std::function<void(int slot, bool bypassed)> callback);
    void setOnSlotRemoveRequested(std::function<void(int slot)> callback);
    void setOnSlotReplaceRequested(std::function<void(int slot)> callback);
    void setOnAddPluginRequested(std::function<void(int slot)> callback);
    void setOnSlotMixChanged(std::function<void(int slot, float mix)> callback);
    /// The dry/wet knob was let go, or reset with a double-click.
    /// "Restart" was pressed on a slot whose plugin crashed.
    void setOnSlotRestartRequested(std::function<void(int)> callback) { m_onSlotRestartRequested = std::move(callback); }
    void setOnSlotMixFinished(std::function<void()> callback) { m_onSlotMixFinished = std::move(callback); }
    void setOnSlotMoveRequested(std::function<void(int from, int to)> callback);

    /**
     * @brief Get the screen-space bounds of a given slot (accounts for scroll).
     */
    NUIRect getSlotBounds(int index) const;

    /**
     * @brief Get current scroll offset
     */
    float getScrollOffset() const { return m_scrollOffset; }

    /// Rows the rack draws (populated slots plus the add row) and each row's height, so a host can size it to fit.
    int visibleRowCount() const { return visibleSlotCount(); }
    static float rowHeight() { return Skin::on() ? 40.0f : SLOT_HEIGHT; } // the new look's rows are cards, 36 px and a gap
    /// The rack height that fits `rows` rows with an even gap around them.
    static float heightForRows(int rows) {
        return static_cast<float>(rows) * rowHeight() - rowGap() + 2.0f * wellInset();
    }

private:
    std::optional<NUIRect> m_outerClip;
    void renderSlot(NUIRenderer& renderer, int index, float slotY);
    int hitTestSlot(float y) const;
    NUIRect slotRectForTop(float slotY) const;
    void drawStoppedSlot(NUIRenderer& renderer, const NUIRect& slotRect, const EffectSlotInfo& slot);
    /// Drop the open context menu, whichever layer it was added to.
    /// Never called from an item's own callback: the menu owns the item and its handler, so freeing it
    /// mid-click would pull the ground out from under NUIContextMenu::handleItemClick. A chosen item
    /// hides the menu itself; this runs on the next right-click and in the destructor.
    void closeContextMenu();

    /// Index of the last slot holding a plugin, or -1 when the rack is empty.
    int lastPopulatedSlot() const;

    /**
     * @brief Rows the rack actually shows: every populated slot plus one
     *        "+ Add insert" row.
     *
     * Drawing all MAX_SLOTS produced a column of identical empty outlines that
     * carried no information. The spare slots are revealed only while a reorder
     * drag is in flight, when numbered drop targets are genuinely useful.
     */
    int visibleSlotCount() const;

    /// Keep m_scrollOffset within the rows actually drawn. The visible row set
    /// shrinks when a plugin is removed or a reorder drag ends, and a stale
    /// offset leaves the rack looking empty.
    void clampScrollToContent();

    NUIPlatformBridge* m_platformBridge = nullptr;
    std::array<EffectSlotInfo, MAX_SLOTS> m_slots;
    std::array<int, MAX_SLOTS> m_bypassOverride; // -1=None, 0=Active, 1=Bypassed
    int m_hoveredSlot = -1;
    float m_scrollOffset = 0.0f;

    // Double-click detection
    NUIDoubleClickTracker m_rowClickTracker;
    int m_lastClickSlot = -1;

    // Drag Interaction State
    int m_activeKnobSlot = -1;
    NUIPoint m_dragStartPos{}; // slot-reorder drag origin (knob drag uses service deltas)
    // Paired here as well as trusting NUIMouseEvent::doubleClick (house pattern, NUIDoubleClick.h),
    // so the reset does not depend on the backend flagging it.
    NUIDoubleClickTracker m_knobClickTracker;
    int m_knobClickSlot = -1; // the knob the tracker's last press was on: a double-click is two on the same one

    std::function<void(int)> m_onSlotClicked;
    std::function<void(int, bool)> m_onSlotBypassToggled;
    std::function<void(int)> m_onSlotRemoveRequested;
    std::function<void(int)> m_onSlotReplaceRequested;
    std::function<void(int)> m_onSlotRestartRequested;
    std::function<void(int)> m_onAddPluginRequested;
    std::function<void(int, float)> m_onSlotMixChanged;
    std::function<void()> m_onSlotMixFinished;
    std::function<void(int, int)> m_onSlotMoveRequested; // from, to

    // Drag Reorder State
    int m_draggingSlotIndex = -1;
    bool m_isDraggingReorder = false;
    NUIPoint m_currentMousePos{};

    // Context Menu State
    std::shared_ptr<NUIContextMenu> m_contextMenu;

    static constexpr float SLOT_HEIGHT = 34.0f; // row pitch: a 28px row plus the gap to the next
    static constexpr float kRowGap = 6.0f;
    static float rowGap() { return Skin::on() ? 4.0f : kRowGap; }
    /// A row's gap to the well's edge, the same on all four sides and the same as the gap between rows.
    static constexpr float kWellInset = 6.0f;
    static float wellInset() { return Skin::on() ? 0.0f : kWellInset; }
    /// What a slot's dry/wet knob returns to on a double-click: fully wet, the value a
    /// freshly inserted plugin starts at (EffectSlot::dryWetMix, InsertViewModel::mix).
    static constexpr float kDefaultDryWet = 1.0f;
};

} // namespace AestraUI

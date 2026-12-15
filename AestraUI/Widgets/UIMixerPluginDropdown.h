// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Helpers/DropdownScroll.h"
#include "Helpers/MixerPluginListPolicy.h"
#include "Helpers/PluginPaletteCatalog.h"
#include "Helpers/PluginPaletteRows.h"
#include "NUIComponent.h"
#include "NUITextInput.h"
#include "NUITypes.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace AestraUI {

/**
 * @brief The Palette plugin finder, anchored to a mixer "+ insert".
 *
 * Type-first: with no search it shows Recent and Favorites (Aestra's own on a fresh install); typing ranks every
 * plugin, best first, with the first result ready for Enter. Tab or the footer opens the full list. What it lists
 * and in what order is PluginPaletteCatalog.h and PluginPaletteRows.h; this widget draws those rows.
 */
class UIMixerPluginDropdown : public NUIComponent {
public:
    /// Width of the finder, for hosts that place it (PopupPlacement::hangX).
    static constexpr float kWidth = 340.0f;
    static constexpr float kHeight = 380.0f;

    UIMixerPluginDropdown();

    void onRender(NUIRenderer& renderer) override;
    void renderPopupOverlay(NUIRenderer& renderer) override;
    NUIRect popupOverlayBounds() const override;
    void onThemeChanged(const NUIThemeProperties& theme) override {
        cacheThemeColors();
        NUIComponent::onThemeChanged(theme);
    }
    bool onMouseEvent(const NUIMouseEvent& event) override;
    bool onKeyEvent(const NUIKeyEvent& event) override;

    // Position the dropdown anchored to the trigger rect.
    // If it would extend past panelBottomY it opens upward; panelTopY bounds
    // that upward flip so the box is clamped inside the host panel instead of
    // landing above it (panels clip their children).
    void showAt(const NUIRect& triggerRect, float panelBottomY, float panelTopY = 0.0f);
    /// Open beside the trigger (the inspector's "Add an effect"): x as given, the top lined up with the trigger and
    /// slid up only as far as the view's bottom needs (PopupPlacement::besideY).
    void showBeside(const NUIRect& triggerRect, float viewTopY, float viewBottomY);
    void hide();

    /// Move the selection through the plugin rows (section headers and the hint are skipped); clamped at the ends.
    void moveSelection(int direction);
    /// Insert the selected plugin (same as a click).
    void activateSelected();
    bool isOpen() const { return m_open; }

    // Callback: plugin ID (the default variant's), display name
    std::function<void(const std::string& pluginId, const std::string& pluginName)> onPluginSelected;
    // Callback: Tab or the footer — open the full list, seeded with the current search.
    std::function<void(const std::string& searchQuery)> onBrowseAllRequested;
    // Callback: the host should re-publish the current plugin catalog
    // (used when the dropdown opens with an empty catalog because the
    // initial setup-time refresh ran before the async scan completed).
    std::function<void()> onRequestRefresh;
    // Callback: dropdown was dismissed
    std::function<void()> onDismissed;
    // Callback: "Not finding it? Scan for plugins". The app runs the scan and reports back with setScanState(), then
    // republishes the catalog (setPluginEntries), which re-runs the search in place.
    std::function<void()> onScanRequested;

    void setScanState(Aestra::Components::PluginScanState state) {
        m_scan = state;
        repaint();
    }
    /// Nothing to list for this search (or no effects at all): the finder offers a scan.
    bool offersScan() const;
    std::string scanOfferText() const { return Aestra::Components::scanOfferText(m_scan); }
    /// Ask for a scan, unless one is running.
    void requestScan();

    /// Replace the catalog (app layer injects from the plugin scanner: internal registry + VST3/CLAP).
    void setPluginEntries(std::vector<Aestra::Components::MixerPluginEntry> entries);

    /// Where Recent and Favorites come from, and where a use is recorded. The plugin browser owns both lists; the
    /// app hands the finder a view of them so there is one store, not two.
    struct PicksSource {
        std::function<Aestra::Components::PalettePicks()> read;
        std::function<void(const std::string& pluginId)> recordUse;
    };
    void setPicksSource(PicksSource source) { m_picks = std::move(source); }

    /// What the finder lists now, for tests and hosts.
    const std::vector<Aestra::Components::PluginFamily>& families() const { return m_families; }
    const std::vector<Aestra::Components::PaletteRow>& rows() const { return m_rows; }
    int selectedRow() const { return m_selectedRow; }
    /// Where the scan offer was last drawn (empty when none), for tests.
    NUIRect scanLinkRect() const { return m_scanLink; }

private:
    void openAt(float x, float y, float totalH); // the shared tail of showAt / showBeside
    static constexpr float SEARCH_H = 40.0f;
    static constexpr float HEADER_H = 26.0f;
    static constexpr float ROW_H = 30.0f;
    static constexpr float HINT_H = 40.0f;
    static constexpr float FOOTER_H = 38.0f;
    static constexpr float RADIUS = 10.0f;

    bool m_open{false};
    bool m_openUpward{false};

    std::string m_searchQuery;
    int m_hoveredRow{-1}; // index into m_rows
    bool m_hoveredFooter{false};
    bool m_hoveredScanLink{false};
    int m_selectedRow{-1};      // index into m_rows; always a plugin row or -1
    float m_scrollOffset{0.0f}; // px the list has slid up under its viewport (0 = top)
    std::vector<Aestra::Components::PluginFamily> m_families;
    std::vector<Aestra::Components::PaletteRow> m_rows;
    PicksSource m_picks;
    Aestra::Components::PluginScanState m_scan;
    NUIRect m_scanLink; // the offer's clickable line, laid out in render

    NUIColor m_bg;
    NUIColor m_bgSecondary;
    NUIColor m_border;
    NUIColor m_divider;
    NUIColor m_textPrimary;
    NUIColor m_textSecondary;
    NUIColor m_textMuted;
    NUIColor m_accent;
    NUIColor m_rowHover;
    NUIColor m_chip;
    std::shared_ptr<NUITextInput> m_searchInput;

    void cacheThemeColors();
    /// Rebuild m_rows from the catalog, the query and the picks; select the first plugin row.
    void rebuildRows();
    void dismiss();
    void insertRow(int rowIndex);
    void requestFullList();

    // Row geometry, in list CONTENT space (0 = top of the first row); the viewport begins SEARCH_H below the top.
    std::vector<DropdownScroll::Span> spans() const;
    float rowHeight(const Aestra::Components::PaletteRow& row) const;
    int hitTestRow(const NUIPoint& p) const;
    bool hitTestFooter(const NUIPoint& p) const;
    float listViewportH() const;
    float contentHeight() const;
    void scrollRowIntoView(int rowIndex);

    void renderItem(NUIRenderer& renderer, const Aestra::Components::PaletteRow& row, const NUIRect& rect, bool hot);
};

} // namespace AestraUI

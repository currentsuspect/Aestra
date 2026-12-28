// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Helpers/DropdownScroll.h"
#include "Helpers/MixerPluginListPolicy.h"
#include "Helpers/PluginPaletteCatalog.h"
#include "Helpers/PluginPaletteRows.h"
#include "NUIComponent.h"
#include "NUIDoubleClick.h"
#include "NUITextInput.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace AestraUI {

/**
 * @brief The Palette plugin finder's full list: every plugin, filtered by chips, with a detail pane.
 *
 * Opened by Tab or "Browse everything" from the finder, on the finder's search. It covers the window (a scrim
 * plus a centred box): chips for Favorites / Recent, each kind and each maker on top; the list on the left; the
 * selected plugin on the right with its variants, its formats, a favourite star and "Insert on <channel>".
 * Which plugins show and in what order is PluginPaletteRows.h (filterPalette); this widget draws them.
 */
class UIPluginPalettePanel : public NUIComponent {
public:
    UIPluginPalettePanel();

    /// Open over the host, which this component then covers. @p target is where a chosen plugin goes.
    void open(std::vector<Aestra::Components::MixerPluginEntry> catalog, const std::string& query,
              Aestra::Components::PaletteInsertTarget target);
    void close();
    bool isOpen() const { return m_open; }

    /// Recent and Favorites (the plugin browser owns both), re-read after every change made here.
    std::function<Aestra::Components::PalettePicks()> readPicks;
    /// Star (the variant in view) or unstar (every variant) a plugin: the ids to change and the state wanted.
    std::function<void(const std::vector<std::string>& variantIds, bool favorite)> setFavorite;
    /// A plugin was inserted from here.
    std::function<void(const std::string& pluginId)> recordUse;
    std::function<void()> onClosed;
    /// "Not finding it? Scan for plugins" (the app runs it; see setScanState / setCatalog).
    std::function<void()> onScanRequested;

    void setScanState(Aestra::Components::PluginScanState state) {
        m_scan = state;
        repaint();
    }
    /// A new catalog (a scan finished): the search, the chips and, where it still shows, the selection stay.
    void setCatalog(std::vector<Aestra::Components::MixerPluginEntry> catalog);
    /// Nothing shows for this search and these chips: the list offers a scan.
    bool offersScan() const { return m_open && m_visible.empty(); }
    void requestScan();

    void onRender(NUIRenderer& renderer) override;
    void renderPopupOverlay(NUIRenderer& renderer) override;
    NUIRect popupOverlayBounds() const override;
    void onThemeChanged(const NUIThemeProperties& theme) override {
        cacheThemeColors();
        NUIComponent::onThemeChanged(theme);
    }
    bool onMouseEvent(const NUIMouseEvent& event) override;
    bool onKeyEvent(const NUIKeyEvent& event) override;

    // For tests and hosts: what the list shows now.
    const std::vector<Aestra::Components::PluginFamily>& families() const { return m_families; }
    const std::vector<int>& visible() const { return m_visible; }
    int selected() const { return m_selected; }
    const Aestra::Components::PaletteFilter& filter() const { return m_filter; }
    void setFilter(Aestra::Components::PaletteFilter filter);
    void selectVariant(const std::string& label);
    void moveSelection(int direction);
    /// Insert the selected plugin with the chosen variant, and close.
    void insertSelected();
    void toggleFavoriteSelected();
    NUITextInput* searchInput() const { return m_searchInput.get(); }
    /// The plugin list's area as last laid out, for tests.
    NUIRect listBounds() const { return m_list; }
    /// The panel and its filter chips (label, rectangle) as last laid out, for tests.
    NUIRect boxBounds() const { return m_box; }
    std::vector<std::pair<std::string, NUIRect>> chipBounds() const {
        std::vector<std::pair<std::string, NUIRect>> out;
        for (const auto& c : m_chips)
            out.emplace_back(c.label, c.rect);
        return out;
    }

private:
    static constexpr float kMaxW = 980.0f;
    static constexpr float kMaxH = 560.0f;
    static constexpr float TOP_H = 52.0f;
    static constexpr float ROW_H = 34.0f;
    static constexpr float DETAIL_W = 300.0f;
    static constexpr float CHIP_H = 24.0f;
    static constexpr float RADIUS = 12.0f;

    struct Chip {
        enum class Kind { Scope, PluginKind, Maker } kind;
        std::string label;
        int value{0};      // Scope or PluginKind as int
        std::string maker; // Maker
        NUIRect rect;
        bool on{false};
    };

    bool m_open{false};
    std::string m_query;
    Aestra::Components::PaletteInsertTarget m_target;
    Aestra::Components::PalettePicks m_picks;
    Aestra::Components::PaletteFilter m_filter;
    std::vector<Aestra::Components::PluginFamily> m_families;
    std::vector<int> m_visible; // catalog indices, in list order
    int m_selected{-1};         // index into m_visible
    int m_hovered{-1};
    std::string m_variant; // the selected plugin's chosen variant label
    float m_scroll{0.0f};
    Aestra::Components::PluginScanState m_scan;
    NUIRect m_scanLink;

    // Layout, refreshed every render (chip widths need the renderer).
    std::vector<Chip> m_chips;
    std::string m_makersNote; // "+12 makers: type a name" when the maker chips ran out of rows
    NUIPoint m_makersNoteAt;
    NUIRect m_box, m_list, m_detail, m_close, m_insertButton, m_favoriteButton;
    std::vector<std::pair<NUIRect, std::string>> m_variantButtons;
    NUIDoubleClickTracker m_doubleClick;
    int m_lastPressedRow{-1};

    NUIColor m_scrim, m_bg, m_well, m_border, m_divider, m_text, m_text2, m_muted, m_accent, m_accentInk, m_selEdge,
        m_row, m_raised;
    std::shared_ptr<NUITextInput> m_searchInput;

    void cacheThemeColors();
    void refilter(bool keepSelection);
    void refreshPicks();
    void layoutBox();
    void layoutChips(NUIRenderer& renderer);
    const Aestra::Components::PluginFamily* current() const;
    std::string currentVariantId() const;
    float contentHeight() const { return static_cast<float>(m_visible.size()) * ROW_H + 8.0f; }
    int rowAt(const NUIPoint& p) const;
    void scrollSelectedIntoView();

    void renderChips(NUIRenderer& renderer);
    void renderList(NUIRenderer& renderer);
    void renderDetail(NUIRenderer& renderer);
};

} // namespace AestraUI

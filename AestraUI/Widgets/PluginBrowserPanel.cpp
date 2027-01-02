// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.

#include "PluginBrowserPanel.h"
#include "PaletteDraw.h"
#include "../Core/NUIGlyphs.h"
#include "NUIWheel.h"
#include "../Platform/NUIPlatformBridge.h"
#include "NUIRenderer.h"
#include "NUIDragDrop.h"
#include "NUIContextMenu.h"
#include "NUIThemeSystem.h"
#include "../Graphics/NUIDepth.h"
#include "../../AestraCore/include/AestraJSON.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <iostream>
#include <cstdio>
#include <filesystem>
#include "../../AestraCore/include/AestraLog.h"

namespace AestraUI {

// Theme colors (inline)
// ============================================================================

namespace Colors {
    NUIColor panelBackground() { return NUIThemeManager::getInstance().getColor("appBackground"); }
    NUIColor panelTop() { return NUIThemeManager::getInstance().getColor("recessedPanel"); }
    NUIColor panelBorder() { return NUIThemeManager::getInstance().getColor("borderSubtle"); }
    NUIColor textPrimary() { return NUIThemeManager::getInstance().getColor("textPrimary"); }
    NUIColor textSecondary() { return NUIThemeManager::getInstance().getColor("textSecondary"); }
    NUIColor textDisabled() { return NUIThemeManager::getInstance().getColor("textDisabled"); }
    NUIColor accentPrimary() { return NUIThemeManager::getInstance().getColor("accentPrimary"); }
    NUIColor buttonBackground() { return NUIThemeManager::getInstance().getColor("controlBackground"); }
    NUIColor buttonBackgroundHover() { return NUIThemeManager::getInstance().getColor("controlHover"); }
    NUIColor listHover() { return NUIThemeManager::getInstance().getColor("controlHover"); }
    NUIColor listSelected() { return NUIThemeManager::getInstance().getColor("selection"); }
    NUIColor divider() { return NUIThemeManager::getInstance().getColor("divider"); }

    // Type dot colors
    static const NUIColor typeEffect    = NUIColor(0.376f, 0.647f, 0.980f, 1.0f);  // #60a5fa
    static const NUIColor typeInstrument = NUIColor(0.204f, 0.835f, 0.600f, 1.0f); // #34d399
    static const NUIColor typeAnalyzer  = NUIColor(0.961f, 0.620f, 0.043f, 1.0f);  // #f59e0b
    static const NUIColor typeMidi      = NUIColor(0.957f, 0.447f, 0.714f, 1.0f);  // #f472b6

    // Format badge colors
    // VST3 is the one format badge in the accent: read from the theme each time (a static would keep the first theme).
    NUIColor badgeVst3Bg() { return NUIThemeManager::getInstance().getColor("selectionTint"); }
    NUIColor badgeVst3Text() { return NUIThemeManager::getInstance().getColor("accentText"); }
    static const NUIColor badgeClapBg   = NUIColor(0.204f, 0.835f, 0.600f, 0.20f);
    static const NUIColor badgeClapText = NUIColor(0.204f, 0.835f, 0.600f, 1.0f);

    // Active pill
    NUIColor pillActiveBg() { return NUIThemeManager::getInstance().getColor("selection"); }
    NUIColor pillActiveText() { return NUIThemeManager::getInstance().getColor("textPrimary"); }
    NUIColor pillInactiveBg() { return NUIThemeManager::getInstance().getColor("controlBackground"); }
    NUIColor pillInactiveBorder() { return NUIThemeManager::getInstance().getColor("borderSubtle"); }
    NUIColor pillInactiveText() { return NUIThemeManager::getInstance().getColor("textSecondary"); }

    // Favorite star
    NUIColor favorite() { return NUIThemeManager::getInstance().getColor("textPrimary"); }
    NUIColor favoriteGhost() { return NUIThemeManager::getInstance().getColor("textMuted"); }
}

namespace {
/// The Restart button of a crashed plugin's row, at the row's end.
NUIRect restartRect(const NUIRect& slot) { return {slot.right() - 60.0f, slot.y + slot.height * 0.5f - 10.0f, 56.0f, 20.0f}; }
/// The power key on an insert row, after the chain number (Design Spec, "Panels: inspector").
NUIRect powerKeyRect(const NUIRect& slot) {
    if (Skin::dark()) return {slot.x + 10.0f, slot.y + slot.height * 0.5f - 6.0f, 22.0f, 12.0f}; // the new look: a switch
    return {slot.x + 20.0f, slot.y + slot.height * 0.5f - 9.0f, 18.0f, 18.0f};
}

std::string fitText(NUIRenderer& renderer, const std::string& text, float fontSize, float maxWidth) {
    if (text.empty() || renderer.measureText(text, fontSize).width <= maxWidth) {
        return text;
    }

    constexpr const char* ellipsis = "...";
    const float ellipsisW = renderer.measureText(ellipsis, fontSize).width;
    if (ellipsisW >= maxWidth) {
        return ellipsis;
    }

    std::string out = text;
    while (!out.empty() && renderer.measureText(out, fontSize).width + ellipsisW > maxWidth) {
        out.pop_back();
    }
    return out + ellipsis;
}

}

// ============================================================================
// PluginBrowserPanel Implementation
// ============================================================================

PluginBrowserPanel::PluginBrowserPanel() {
    setSize(300, 500);
    loadFavorites();
}

void PluginBrowserPanel::onRender(NUIRenderer& renderer) {
    std::lock_guard<std::recursive_mutex> lock(m_uiMutex);
    auto bounds = getBounds();

    // Clip everything to the panel. The header/filter bars draw unclipped, so
    // overflowing filter pills used to bleed to the right into the track manager.
    renderer.setClipRect(bounds);

    renderer.fillRect(bounds, Colors::panelBackground());

    renderHeaderBar(renderer);
    renderFilterBar(renderer);
    renderPluginList(renderer);

    if (m_scanning) {
        renderScanProgress(renderer);
    }

    renderer.clearClipRect();
}

void PluginBrowserPanel::renderHeaderBar(NUIRenderer& renderer) {
    auto bounds = getBounds();
    constexpr float headerH = HEADER_BAR_HEIGHT;

    const float headerY = bounds.y + CONTENT_TOP_PAD;
    const auto& theme = NUIThemeManager::getInstance();
    // Use an elevated background for the library header so it reads as a self-contained group
    renderer.fillRect({bounds.x, headerY, bounds.width, headerH}, theme.getColor("backgroundSecondary"));
    renderer.drawLine({bounds.x, headerY + headerH}, {bounds.right(), headerY + headerH}, 1.0f, Colors::divider());

    // Title, with a muted count once a scan has populated the list.
    renderer.drawText("Plugins", {bounds.x + 14.0f, headerY + 12.0f}, 12.0f, Colors::textPrimary().withAlpha(0.90f));
    if (!m_allPlugins.empty()) {
        float titleW = renderer.measureText("Plugins", 12.0f).width;
        const bool filtered = m_typeFilter != PluginTypeFilter::All || m_formatFilter != PluginFormatFilter::All ||
                              m_showFavoritesOnly || m_showRecentOnly || !m_searchQuery.empty();
        std::string count = std::to_string(m_filteredPlugins.size());
        if (filtered) {
            count += " / " + std::to_string(m_allPlugins.size());
        }
        renderer.drawText(count, {bounds.x + 14.0f + titleW + 7.0f, headerY + 13.0f}, 10.0f,
                          Colors::textSecondary().withAlpha(0.45f));
    }

    // Scan control — accent pill, consistent with the filter pills.
    NUIRect scanBtn = getScanButtonRect();
    const float scanRadius = buttonRadius(scanBtn.height);
    if (m_scanning) {
        renderer.fillRoundedRect(scanBtn, scanRadius, NUIThemeManager::getInstance().getColor("selectionTint"));
        auto dots = renderer.measureText("\xe2\x80\xa6", 11.0f); // ellipsis glyph
        renderer.drawText("\xe2\x80\xa6", {scanBtn.x + (scanBtn.width - dots.width) * 0.5f, scanBtn.y + 3.0f}, 11.0f,
                          NUIThemeManager::getInstance().getColor("accentText"));
    } else {
        renderer.fillRoundedRect(scanBtn, scanRadius, NUIThemeManager::getInstance().getColor("selectionFill"));
        auto label = renderer.measureText("Scan", 10.0f);
        renderer.drawText("Scan", {scanBtn.x + (scanBtn.width - label.width) * 0.5f, scanBtn.y + 4.5f}, 10.0f,
                          NUIThemeManager::getInstance().getColor("accentText"));
    }
}

void PluginBrowserPanel::renderFilterBar(NUIRenderer& renderer) {
    auto bounds = getBounds();
    float barY = bounds.y + CONTENT_TOP_PAD + HEADER_BAR_HEIGHT;
    m_filterPillHits.clear();

    renderer.fillRect({bounds.x, barY, bounds.width, FILTER_BAR_HEIGHT}, Colors::panelTop());
    renderer.drawLine({bounds.x, barY + FILTER_BAR_HEIGHT}, {bounds.right(), barY + FILTER_BAR_HEIGHT}, 1.0f, Colors::divider());

    // Equal-width pills that span the full width in two rows of three. This fills
    // the bar edge-to-edge (no left-clustered dead space) and adapts as the panel
    // is widened — the pills grow with it instead of leaving a gap.
    const float margin = 12.0f;
    const float gap = 6.0f;
    const float pillH = 19.0f;
    const float availW = std::max(0.0f, bounds.width - 2.0f * margin);
    const float pillW = std::max(24.0f, (availW - 2.0f * gap) / 3.0f);
    const float startX = bounds.x + margin;
    const float row1Y = barY + 5.0f;
    const float row2Y = barY + 28.0f;

    auto drawPill = [&](const std::string& label, bool active, FilterPillHit::Type type, int col, float y,
                        int columns = 3) {
        const float w = std::max(24.0f, (availW - (columns - 1) * gap) / static_cast<float>(columns));
        NUIRect rect = {startX + col * (w + gap), y, w, pillH};
        renderer.fillRoundedRect(rect, buttonRadius(rect.height), active ? Colors::pillActiveBg() : Colors::pillInactiveBg());

        NUIColor textColor = active ? Colors::pillActiveText() : Colors::pillInactiveText();
        auto measured = renderer.measureText(label, 10.0f);
        renderer.drawText(label, {rect.x + (rect.width - measured.width) * 0.5f, rect.y + 4.0f}, 10.0f, textColor);

        m_filterPillHits.push_back({type, rect});
    };

    // Row 1 — plugin type (primary axis)
    bool allActive = (m_typeFilter == PluginTypeFilter::All && m_formatFilter == PluginFormatFilter::All && !m_showFavoritesOnly && !m_showRecentOnly);
    drawPill("All", allActive, FilterPillHit::TypeAll, 0, row1Y);
    drawPill("FX", m_typeFilter == PluginTypeFilter::Effects, FilterPillHit::TypeFX, 1, row1Y);
    drawPill("Inst", m_typeFilter == PluginTypeFilter::Instruments, FilterPillHit::TypeInst, 2, row1Y);

    // Row 2 — format + favorites (secondary axis)
    drawPill("VST3", m_formatFilter == PluginFormatFilter::VST3, FilterPillHit::FormatVST3, 0, row2Y, 4);
    drawPill("CLAP", m_formatFilter == PluginFormatFilter::CLAP, FilterPillHit::FormatCLAP, 1, row2Y, 4);
    drawPill("Faves", m_showFavoritesOnly, FilterPillHit::Fav, 2, row2Y, 4);
    drawPill("Recent", m_showRecentOnly, FilterPillHit::Recent, 3, row2Y, 4);
}

void PluginBrowserPanel::renderPluginList(NUIRenderer& renderer) {
    auto bounds = getBounds();
    float listTop = bounds.y + CONTENT_TOP_PAD + HEADER_BAR_HEIGHT + FILTER_BAR_HEIGHT + 4.0f;
    float listHeight = bounds.height - CONTENT_TOP_PAD - HEADER_BAR_HEIGHT - FILTER_BAR_HEIGHT - 4.0f;

    renderer.setClipRect({bounds.x + 8.0f, listTop, bounds.width - 12.0f, listHeight});

    // Rebuild star rects each render
    m_favoriteRects.assign(m_filteredPlugins.size(), NUIRect{});

    float yOffset = listTop - m_scrollOffset;

    for (size_t i = 0; i < m_filteredPlugins.size(); ++i) {
        if (yOffset + ROW_HEIGHT > listTop && yOffset < listTop + listHeight) {
            renderPluginRow(renderer, m_filteredPlugins[i], static_cast<int>(i), yOffset);
        }
        yOffset += ROW_HEIGHT;
    }

    if (m_filteredPlugins.empty() && !m_scanning) {
        float centerY = listTop + listHeight * 0.5f;
        const bool hasCatalog = !m_allPlugins.empty();
        const std::string title = hasCatalog ? "No matches" : "No plugins found";
        const std::string hint = hasCatalog ? "Adjust filters or search" : "Use Scan above to discover plugins";
        renderer.drawTextCentered(title, {bounds.x + 12.0f, centerY - 16.0f, bounds.width - 24.0f, 18.0f},
                                  13.0f, Colors::textPrimary().withAlpha(0.85f));
        renderer.drawTextCentered(hint, {bounds.x + 12.0f, centerY + 4.0f, bounds.width - 24.0f, 16.0f},
                                  10.0f, Colors::textSecondary().withAlpha(0.52f));
    }

    const float contentHeight = static_cast<float>(m_filteredPlugins.size()) * ROW_HEIGHT;
    const float maxScroll = std::max(0.0f, contentHeight - listHeight);
    if (maxScroll > 0.0f) {
        const float trackY = listTop + 4.0f;
        const float trackH = std::max(0.0f, listHeight - 8.0f);
        const float thumbH = std::max(24.0f, trackH * (listHeight / contentHeight));
        const float travel = std::max(0.0f, trackH - thumbH);
        const float thumbY = trackY + travel * std::clamp(m_scrollOffset / maxScroll, 0.0f, 1.0f);
        const float scrollbarX = bounds.right() - 7.0f;
        renderer.fillRoundedRect({scrollbarX, trackY, 2.0f, trackH}, 1.0f, Colors::pillInactiveBg());
        renderer.fillRoundedRect({scrollbarX, thumbY, 2.0f, thumbH}, 1.0f,
                                 Colors::textSecondary().withAlpha(0.42f));
    }

    renderer.clearClipRect();
}

void PluginBrowserPanel::renderPluginRow(NUIRenderer& renderer,
                                            const PluginListItem& plugin,
                                            int index, float yOffset) {
    auto bounds = getBounds();
    NUIRect rowRect = {bounds.x + 10, yOffset + 2.0f, bounds.width - 20, ROW_HEIGHT - 4.0f};

    // Row background
    if (index == m_selectedIndex) {
        renderer.fillRect(rowRect, NUIThemeManager::getInstance().getColor("surfaceRaised")); // selection is a fill, never an edge
    } else if (index == m_hoveredIndex) {
        renderer.fillRect(rowRect, NUIThemeManager::getInstance().getColor("surfaceTertiary"));
    }

    // Favourite heart (for hit-testing)
    float heartX = rowRect.x + 4;
    float heartY = rowRect.y + (rowRect.height - 14) * 0.5f;
    float heartSize = 14.0f;
    m_favoriteRects[index] = {heartX, heartY, heartSize, heartSize};

    if (plugin.isFavorite || index == m_hoveredRow)
        PaletteDraw::icon(renderer, plugin.isFavorite ? Glyphs::kHeart : Glyphs::kHeartLine, {heartX + 1.0f, heartY + 1.0f, 12.0f, 12.0f},
                          plugin.isFavorite ? Colors::favorite() : Colors::favoriteGhost());

    // Type swatch: a 4 px bar in the type's colour (the same swatch language as the Arsenal rows and the pattern list).
    float dotX = rowRect.x + 22;
    NUIColor dotColor = Colors::textDisabled().withAlpha(0.3f);
    if (plugin.typeName == "Effect") dotColor = Colors::typeEffect;
    else if (plugin.typeName == "Instrument") dotColor = Colors::typeInstrument;
    else if (plugin.typeName == "Analyzer") dotColor = Colors::typeAnalyzer;
    else if (plugin.typeName == "MIDI") dotColor = Colors::typeMidi;
    if (Skin::dark()) dotColor = NUIThemeManager::getInstance().getColor("textMuted"); // colour is for the music: the tag says the type
    renderer.fillRect({dotX, rowRect.y + (rowRect.height - 24.0f) * 0.5f, 4.0f, 24.0f}, dotColor);

    // Type tag at the right edge (INST, FX, ...), flat; the format badge sits to its left.
    float contentRightEdge = rowRect.right() - 8.0f;
    {
        const char* tag = plugin.typeName == "Instrument" ? "INST" : plugin.typeName == "Effect" ? "FX"
                        : plugin.typeName == "Analyzer" ? "ANALYZER" : plugin.typeName == "MIDI" ? "MIDI" : "";
        if (*tag) {
            const float tw = renderer.measureText(tag, 9.0f).width;
            const NUIRect tagRect = {rowRect.right() - tw - 14.0f - 6.0f, rowRect.y + (rowRect.height - 16.0f) * 0.5f, tw + 14.0f, 16.0f};
            if (Skin::dark()) renderer.fillRoundedRect(tagRect, 4.0f, NUIThemeManager::getInstance().getColor("surfaceTertiary"));
            else renderer.fillRect(tagRect, NUIThemeManager::getInstance().getColor("surfaceTertiary"));
            renderer.drawText(tag, {tagRect.x + 7.0f, tagRect.y + 2.5f}, 9.0f, dotColor);
            contentRightEdge = tagRect.x - 8.0f;
        }
    }

    // Format badge (right-aligned) — only for third-party formats. Internal
    // plugins are the default, so tagging every one of them just adds noise;
    // skipping "Int" declutters the list and gives the name more room.
    const bool external = (plugin.formatStr != "Int" && !plugin.formatStr.empty());
    if (external) {
        std::string badgeLabel = "VST3";
        NUIColor badgeBg = Colors::badgeVst3Bg();
        NUIColor badgeText = Colors::badgeVst3Text();
        if (plugin.formatStr.find("CLAP") != std::string::npos) {
            badgeLabel = "CLAP";
            badgeBg = Colors::badgeClapBg;
            badgeText = Colors::badgeClapText;
        }
        float badgeLabelW = renderer.measureText(badgeLabel, 9.0f).width;
        NUIRect badgeRect = {contentRightEdge - (badgeLabelW + 12.0f),
                             rowRect.y + (rowRect.height - 16.0f) * 0.5f,
                             badgeLabelW + 12.0f, 16.0f};
        if (Skin::dark()) {
            badgeText = NUIThemeManager::getInstance().getColor("textSecondary");
            renderer.fillRoundedRect(badgeRect, 4.0f, NUIThemeManager::getInstance().getColor("timelineBed"));
        } else renderer.fillRect(badgeRect, badgeBg);
        renderer.drawText(badgeLabel, {badgeRect.x + (badgeRect.width - badgeLabelW) * 0.5f, badgeRect.y + 2.5f}, 9.0f, badgeText);
        contentRightEdge = badgeRect.x - 8.0f;
    }

    // Name
    const bool activeRow = (index == m_selectedIndex);
    float nameX = dotX + 14;
    const float nameMaxW = contentRightEdge - nameX;
    std::string name = fitText(renderer, plugin.name, 13.0f, nameMaxW);
    renderer.drawText(name, {nameX, rowRect.y + 5.0f}, 13.0f,
                      activeRow ? Colors::textPrimary() : Colors::textPrimary().withAlpha(0.90f));

    // Vendor · type (muted, second line)
    float vendorMaxW = contentRightEdge - nameX;
    std::string vendorMeta = plugin.vendor;
    vendorMeta = fitText(renderer, vendorMeta, 10.0f, vendorMaxW);
    renderer.drawText(vendorMeta, {nameX, rowRect.y + 20.0f}, 10.0f, Colors::textSecondary().withAlpha(0.58f));
}

void PluginBrowserPanel::renderScanProgress(NUIRenderer& renderer) {
    auto bounds = getBounds();
    float listTop = bounds.y + CONTENT_TOP_PAD + HEADER_BAR_HEIGHT + FILTER_BAR_HEIGHT + 4.0f;

    renderer.fillRect({bounds.x, listTop, bounds.width,
                       bounds.height - CONTENT_TOP_PAD - HEADER_BAR_HEIGHT - FILTER_BAR_HEIGHT - 4.0f},
                      Colors::panelBackground().withAlpha(0.82f));

    float barWidth = bounds.width - 40;
    float barX = bounds.x + 20;
    float barY = listTop + 60;

    renderer.fillRoundedRect({barX, barY, barWidth, 6}, 3.0f, Colors::pillInactiveBg());
    renderer.fillRoundedRect({barX, barY, std::max(6.0f, barWidth * m_scanProgress), 6}, 3.0f, Colors::accentPrimary());

    std::string status = m_scanStatus.empty() ? "Scanning plugins..." : m_scanStatus;
    status = fitText(renderer, status, 12.0f, barWidth);
    renderer.drawText(status, {barX, barY - 22}, 12.0f, Colors::textPrimary().withAlpha(0.9f));
}

bool PluginBrowserPanel::onMouseEvent(const NUIMouseEvent& event) {
    // Early exit if not visible - don't lock mutex or consume events
    if (!isVisible() || !isEnabled()) return false;

    std::lock_guard<std::recursive_mutex> lock(m_uiMutex);
    auto bounds = getBounds();
    float mx = event.position.x;
    float my = event.position.y;
    const bool insideBounds = bounds.contains(event.position);

    if (event.button == NUIMouseButton::None && !m_isPressed) {
        const float rowsTop = bounds.y + CONTENT_TOP_PAD + HEADER_BAR_HEIGHT + FILTER_BAR_HEIGHT + 4.0f;
        const int row = insideBounds && my >= rowsTop ? hitTestRow(static_cast<int>(my)) : -1;
        const bool starred = row >= 0 && row < static_cast<int>(m_favoriteRects.size()) && row < static_cast<int>(m_filteredPlugins.size());
        showHints(event, {{starred ? m_favoriteRects[static_cast<size_t>(row)] : NUIRect{}, "Favourite\nKeeps it one click away"},
                          {insideBounds ? getScanButtonRect() : NUIRect{}, "Scan\nLooks for new plugins on this computer"}});
    }

    // Click handling
    if (event.pressed && event.button == NUIMouseButton::Left) {
        // Filter pill clicks
        for (size_t i = 0; i < m_filterPillHits.size(); ++i) {
            if (m_filterPillHits[i].bounds.contains(event.position)) {
                m_searchFocused = false;
                switch (m_filterPillHits[i].type) {
                    case FilterPillHit::TypeAll:
                        m_typeFilter = PluginTypeFilter::All;
                        m_formatFilter = PluginFormatFilter::All;
                        m_showFavoritesOnly = false;
                        m_showRecentOnly = false;
                        break;
                    case FilterPillHit::TypeFX:
                        m_typeFilter = (m_typeFilter == PluginTypeFilter::Effects) ? PluginTypeFilter::All : PluginTypeFilter::Effects;
                        break;
                    case FilterPillHit::TypeInst:
                        m_typeFilter = (m_typeFilter == PluginTypeFilter::Instruments) ? PluginTypeFilter::All : PluginTypeFilter::Instruments;
                        break;
                    case FilterPillHit::FormatVST3:
                        m_formatFilter = (m_formatFilter == PluginFormatFilter::VST3) ? PluginFormatFilter::All : PluginFormatFilter::VST3;
                        break;
                    case FilterPillHit::FormatCLAP:
                        m_formatFilter = (m_formatFilter == PluginFormatFilter::CLAP) ? PluginFormatFilter::All : PluginFormatFilter::CLAP;
                        break;
                    case FilterPillHit::Fav:
                        m_showFavoritesOnly = !m_showFavoritesOnly;
                        break;
                    case FilterPillHit::Recent:
                        m_showRecentOnly = !m_showRecentOnly;
                        break;
                    default:
                        break;
                }
                applyFilters();
                repaint();
                return true;
            }
        }

        // Plugin list clicks (Press down)
        float listTop = bounds.y + CONTENT_TOP_PAD + HEADER_BAR_HEIGHT + FILTER_BAR_HEIGHT + 4.0f;
        if (insideBounds && my >= listTop) {
            int rowIndex = hitTestRow(static_cast<int>(my));
            if (rowIndex >= 0 && rowIndex < static_cast<int>(m_filteredPlugins.size())) {
                // The list takes keyboard focus so arrows/Enter navigate it.
                setFocused(true);
                // Check star hit first
                if (rowIndex < static_cast<int>(m_favoriteRects.size()) && m_favoriteRects[rowIndex].contains(mx, my)) {
                    toggleFavorite(m_filteredPlugins[rowIndex].id);
                    repaint();
                    return true;
                }
                m_searchFocused = false;
                repaint();
                // Initiate potential drag or click
                m_isPressed = true;
                m_pressedIndex = rowIndex;
                m_dragStartPos = event.position;
                return true;
            }
        }

        // Scan button (ignore if already scanning)
        NUIRect scanBtn = getScanButtonRect();
        if (insideBounds &&
            mx >= scanBtn.x && mx < scanBtn.x + scanBtn.width &&
            my >= scanBtn.y && my < scanBtn.y + scanBtn.height) {
            if (!m_scanning && m_onScanRequested) {
                m_onScanRequested();
            }
            return true;
        }
        if (insideBounds) {
            m_searchFocused = false;
            repaint();
        }
    }
    // Handle Release (Click)
    else if (event.released && event.button == NUIMouseButton::Left) {
        if (m_isPressed) {
            // Was a click
            if (m_pressedIndex >= 0 && m_pressedIndex < static_cast<int>(m_filteredPlugins.size())) {
                // Single click: select AND request load immediately (no double-click required).
                // Copy the clicked item first: the selection callback is free to change the filter, which rebuilds
                // m_filteredPlugins and resets m_pressedIndex, and the load must still be of the plugin clicked.
                const PluginListItem clicked = m_filteredPlugins[m_pressedIndex];
                m_selectedIndex = m_pressedIndex;
                if (m_onPluginSelected) {
                    m_onPluginSelected(clicked);
                }
                requestLoad(clicked);
            }
            m_isPressed = false;
            m_pressedIndex = -1;
            return true;
        }
    }
    // Handle Drag
    else if (!event.pressed && !event.released) { // Mouse Move
        if (m_isPressed) {
            float dx = event.position.x - m_dragStartPos.x;
            float dy = event.position.y - m_dragStartPos.y;
            float dist = std::sqrt(dx*dx + dy*dy);

            if (dist > 5.0f) {
                // Start Drag
                if (m_pressedIndex >= 0 && m_pressedIndex < static_cast<int>(m_filteredPlugins.size())) {
                    const auto& plugin = m_filteredPlugins[m_pressedIndex];

                    AestraUI::DragData data;
                    data.type = AestraUI::DragDataType::Plugin;
                    data.displayName = plugin.name;
                    data.sourceClipIdString = plugin.id;
                    data.customData = plugin;

                    AestraUI::NUIDragDropManager::getInstance().beginDrag(data, m_dragStartPos, this);

                    // Consume interaction
                    m_isPressed = false;
                    m_pressedIndex = -1;
                    return true;
                }
            }
        }
    }

    // Hover tracking
    float listTop = bounds.y + CONTENT_TOP_PAD + HEADER_BAR_HEIGHT + FILTER_BAR_HEIGHT + 4.0f;
    if (insideBounds && my >= listTop) {
        m_hoveredIndex = hitTestRow(static_cast<int>(my));
        m_hoveredRow = m_hoveredIndex;
    } else {
        m_hoveredIndex = -1;
        m_hoveredRow = -1;
    }

    // Scroll handling
    if (insideBounds && event.wheelDelta != 0.0f) {
        float listHeight = bounds.height - CONTENT_TOP_PAD - HEADER_BAR_HEIGHT - FILTER_BAR_HEIGHT - 4.0f;
        float contentHeight = m_filteredPlugins.size() * ROW_HEIGHT;
        float maxScroll = std::max(0.0f, contentHeight - listHeight);
        m_targetScrollOffset -= event.wheelDelta * kWheelNotchPx;
        if (m_targetScrollOffset < 0.0f) m_targetScrollOffset = 0.0f;
        if (m_targetScrollOffset > maxScroll) m_targetScrollOffset = maxScroll;
        repaint();
        return true;
    }

    // Consume event if mouse is within our bounds to prevent click-through
    return insideBounds;
}

bool PluginBrowserPanel::onKeyEvent(const NUIKeyEvent& event) {
    if (!isVisible() || !event.pressed) return false;

    std::lock_guard<std::recursive_mutex> lock(m_uiMutex);

    // List keyboard navigation (spec item 4): the focused list answers
    // arrows + Enter through the same selection model as mouse clicks, so
    // filtering, callbacks, and visuals stay unified. Focus never leaves.
    if (isFocused()) {
        if (event.keyCode == NUIKeyCode::Up) {
            moveSelection(-1);
            return true;
        }
        if (event.keyCode == NUIKeyCode::Down) {
            moveSelection(1);
            return true;
        }
        if (event.keyCode == NUIKeyCode::Enter) {
            activateSelected();
            return true;
        }
        if (event.keyCode == NUIKeyCode::Escape) {
            setFocused(false);
            repaint();
            return true;
        }
    }

    if (!m_searchFocused) return false;

    if (event.keyCode == NUIKeyCode::Escape) {
        m_searchFocused = false;
        setFocused(false);
        repaint();
        return true;
    }
    if (event.keyCode == NUIKeyCode::Backspace || event.keyCode == NUIKeyCode::Delete) {
        if (!m_searchQuery.empty()) {
            m_searchQuery.pop_back();
            applyFilters();
            repaint();
        }
        return true;
    }
    if (event.keyCode == NUIKeyCode::Enter) {
        m_searchFocused = false;
        setFocused(false);
        repaint();
        return true;
    }

    if (event.character >= 32 && event.character <= 126) {
        m_searchQuery.push_back(event.character);
        applyFilters();
        repaint();
        return true;
    }
    return false;
}

void PluginBrowserPanel::onFocusLost() {
    NUIComponent::onFocusLost();
    m_searchFocused = false;
    repaint();
}

void PluginBrowserPanel::onUpdate(double deltaTime) {
    float diff = m_targetScrollOffset - m_scrollOffset;
    if (std::abs(diff) > 0.5f) {
        m_scrollOffset += diff * std::min(1.0f, static_cast<float>(deltaTime * 15.0));
        repaint();
    } else {
        if (m_scrollOffset != m_targetScrollOffset) {
            m_scrollOffset = m_targetScrollOffset;
            repaint();
        }
    }
}

void PluginBrowserPanel::setPluginList(const std::vector<PluginListItem>& plugins) {
    std::lock_guard<std::recursive_mutex> lock(m_uiMutex);
    m_allPlugins = plugins;
    for (auto& p : m_allPlugins) {
        p.isFavorite = m_favoritesSet.count(p.id) > 0;
    }
    applyFilters();
}

void PluginBrowserPanel::setTypeFilter(PluginTypeFilter filter) {
    m_typeFilter = filter;
    applyFilters();
}

void PluginBrowserPanel::setFormatFilter(PluginFormatFilter filter) {
    m_formatFilter = filter;
    applyFilters();
}

void PluginBrowserPanel::setShowFavoritesOnly(bool show) {
    m_showFavoritesOnly = show;
    applyFilters();
}

void PluginBrowserPanel::setSearchQuery(const std::string& query) {
    m_searchQuery = query;
    applyFilters();
}

void PluginBrowserPanel::applyFilters() {
    std::string selectedId;
    if (m_selectedIndex >= 0 && m_selectedIndex < static_cast<int>(m_filteredPlugins.size())) {
        selectedId = m_filteredPlugins[m_selectedIndex].id;
    }

    m_filteredPlugins.clear();

    for (const auto& p : m_allPlugins) {
        // Type filter
        bool passType = true;
        if (m_typeFilter == PluginTypeFilter::Effects) {
            passType = (p.typeName == "Effect");
        } else if (m_typeFilter == PluginTypeFilter::Instruments) {
            passType = (p.typeName == "Instrument");
        }
        if (!passType) continue;

        // Format filter
        bool passFormat = true;
        if (m_formatFilter == PluginFormatFilter::VST3) {
            passFormat = (p.formatStr == "VST3");
        } else if (m_formatFilter == PluginFormatFilter::CLAP) {
            passFormat = (p.formatStr.find("CLAP") != std::string::npos);
        }
        if (!passFormat) continue;

        // Favorites filter
        if (m_showFavoritesOnly && !p.isFavorite) continue;
        if (m_showRecentOnly && recentRank(p.id) < 0) continue;

        // Search filter
        if (!m_searchQuery.empty()) {
            std::string lowerQuery = m_searchQuery;
            std::transform(lowerQuery.begin(), lowerQuery.end(), lowerQuery.begin(), ::tolower);

            std::string lowerName = p.name;
            std::transform(lowerName.begin(), lowerName.end(), lowerName.begin(), ::tolower);

            std::string lowerVendor = p.vendor;
            std::transform(lowerVendor.begin(), lowerVendor.end(), lowerVendor.begin(), ::tolower);

            if (lowerName.find(lowerQuery) == std::string::npos &&
                lowerVendor.find(lowerQuery) == std::string::npos) {
                continue;
            }
        }

        m_filteredPlugins.push_back(p);
    }
    if (m_showRecentOnly) { // most recently loaded first
        std::stable_sort(m_filteredPlugins.begin(), m_filteredPlugins.end(),
                         [this](const PluginListItem& a, const PluginListItem& b) { return recentRank(a.id) < recentRank(b.id); });
    }

    m_selectedIndex = -1;
    if (!selectedId.empty()) {
        for (size_t i = 0; i < m_filteredPlugins.size(); ++i) {
            if (m_filteredPlugins[i].id == selectedId) {
                m_selectedIndex = static_cast<int>(i);
                break;
            }
        }
    }

    // Indices refer to the previous filtered view. Do not let a quick filter
    // change turn the first click on a different row into a false double-click.
    m_lastClickIndex = -1;
    m_lastClickTime = 0.0;
    m_hoveredIndex = -1;
    m_hoveredRow = -1;
    m_isPressed = false;
    m_pressedIndex = -1;
    m_scrollOffset = 0.0f;
    m_targetScrollOffset = 0.0f;
}

const PluginListItem* PluginBrowserPanel::getSelectedPlugin() const {
    if (m_selectedIndex >= 0 && m_selectedIndex < static_cast<int>(m_filteredPlugins.size())) {
        return &m_filteredPlugins[m_selectedIndex];
    }
    return nullptr;
}

void PluginBrowserPanel::selectPlugin(const std::string& id) {
    for (size_t i = 0; i < m_filteredPlugins.size(); ++i) {
        if (m_filteredPlugins[i].id == id) {
            m_selectedIndex = static_cast<int>(i);
            return;
        }
    }
}

void PluginBrowserPanel::clearSelection() {
    m_selectedIndex = -1;
}

void PluginBrowserPanel::moveSelection(int delta) {
    const int count = static_cast<int>(m_filteredPlugins.size());
    if (count <= 0) {
        return;
    }
    int next;
    if (m_selectedIndex < 0) {
        next = (delta < 0) ? count - 1 : 0;
    } else {
        next = std::clamp(m_selectedIndex + delta, 0, count - 1);
    }
    if (next == m_selectedIndex) {
        return;
    }
    m_selectedIndex = next;
    if (m_onPluginSelected) {
        m_onPluginSelected(m_filteredPlugins[m_selectedIndex]);
    }
    ensureSelectionVisible();
    repaint();
}

void PluginBrowserPanel::activateSelected() {
    if (m_selectedIndex >= 0 && m_selectedIndex < static_cast<int>(m_filteredPlugins.size())) {
        requestLoad(m_filteredPlugins[m_selectedIndex]);
        repaint();
    }
}

void PluginBrowserPanel::ensureSelectionVisible() {
    if (m_selectedIndex < 0) {
        return;
    }
    const auto bounds = getBounds();
    const float listHeight = bounds.height - CONTENT_TOP_PAD - HEADER_BAR_HEIGHT - FILTER_BAR_HEIGHT - 4.0f;
    const float contentHeight = static_cast<float>(m_filteredPlugins.size()) * ROW_HEIGHT;
    const float maxScroll = std::max(0.0f, contentHeight - listHeight);
    const float rowTop = static_cast<float>(m_selectedIndex) * ROW_HEIGHT;
    const float rowBottom = rowTop + ROW_HEIGHT;
    float target = m_targetScrollOffset;
    if (rowTop < target) {
        target = rowTop;
    } else if (rowBottom > target + listHeight) {
        target = rowBottom - listHeight;
    }
    m_targetScrollOffset = std::clamp(target, 0.0f, maxScroll);
}

void PluginBrowserPanel::setOnPluginSelected(std::function<void(const PluginListItem&)> callback) {
    m_onPluginSelected = std::move(callback);
}

void PluginBrowserPanel::setOnPluginLoadRequested(std::function<void(const PluginListItem&)> callback) {
    m_onPluginLoadRequested = std::move(callback);
}

void PluginBrowserPanel::setOnScanRequested(std::function<void()> callback) {
    m_onScanRequested = std::move(callback);
}

void PluginBrowserPanel::setScanning(bool scanning, float progress) {
    std::lock_guard<std::recursive_mutex> lock(m_uiMutex);
    m_scanning = scanning;
    m_scanProgress = progress;
}

void PluginBrowserPanel::setScanStatus(const std::string& status) {
    std::lock_guard<std::recursive_mutex> lock(m_uiMutex);
    m_scanStatus = status;
}

NUIRect PluginBrowserPanel::getScanButtonRect() const {
    auto bounds = getBounds();
    return {bounds.right() - 58.0f, bounds.y + CONTENT_TOP_PAD + 12.0f, 46.0f, 20.0f};
}

int PluginBrowserPanel::hitTestRow(int y) const {
    auto bounds = getBounds();
    float listTop = bounds.y + CONTENT_TOP_PAD + HEADER_BAR_HEIGHT + FILTER_BAR_HEIGHT + 4.0f;

    if (y < listTop) return -1;

    int row = static_cast<int>((y - listTop + m_scrollOffset) / ROW_HEIGHT);
    if (row < 0 || row >= static_cast<int>(m_filteredPlugins.size())) {
        return -1;
    }
    return row;
}

// ============================================================================
// EffectChainRack Implementation
// ============================================================================

EffectChainRack::EffectChainRack() {
    setId("EffectChainRack");

    for (auto& slot : m_slots) {
        slot.name = "Empty";
        slot.isEmpty = true;
        slot.bypassed = false;
    }
    m_bypassOverride.fill(-1);
}

EffectChainRack::~EffectChainRack() {
    // Torn down mid-drag: cancel the capture so the bridge never routes to a
    // dangling owner and the cursor is never stranded hidden.
    if (m_platformBridge && m_platformBridge->isCursorCaptureOwner(this)) {
        m_platformBridge->cancelCursorCapture();
    }
    // The menu is a child of the root, so nothing else takes it down with us, and
    // its items capture this rack.
    closeContextMenu();
}

void EffectChainRack::onRender(NUIRenderer& renderer) {
    auto bounds = getBounds();
    const auto& theme = NUIThemeManager::getInstance().getCurrentTheme();

    // Design Spec, "Panels: inspector": the chain sits in a sunk well.
    if (!Skin::dark()) Depth::bed(renderer, bounds, 8.0f);

    // Clip to the rack, inside whatever clip it is drawn in: the renderer holds one clip, not a stack, so setting
    // our own and clearing it afterwards let the rack paint above a scrolled inspector (owner, 13 Dec 2026).
    renderer.setClipRect(m_outerClip ? intersectRects(bounds, *m_outerClip) : bounds);

    const int visible = visibleSlotCount();
    for (int i = 0; i < visible; ++i) {
        renderSlot(renderer, i, bounds.y + wellInset() + i * rowHeight() - m_scrollOffset);
    }

    if (m_outerClip) renderer.setClipRect(*m_outerClip);
    else renderer.clearClipRect();

    // Render Drag Ghost
    if (m_isDraggingReorder && m_draggingSlotIndex >= 0) {
        float ghostY = m_currentMousePos.y - (rowHeight() * 0.5f);
        renderSlot(renderer, m_draggingSlotIndex, ghostY);
    }

}

void EffectChainRack::renderSlot(NUIRenderer& renderer, int index, float yOffset) {
    NUIRect slotRect = slotRectForTop(yOffset);
    const auto& theme = NUIThemeManager::getInstance().getCurrentTheme();

    const auto& slot = m_slots[index];
    const bool isHovered = (index == m_hoveredSlot);

    // Design Spec, "Panels: inspector": a filled slot is a flat row, an empty one a quiet row; no outlines.
    const bool isBeingDragged = (m_isDraggingReorder && index == m_draggingSlotIndex);
    const float slotMid = slotRect.y + slotRect.height * 0.5f;
    const NUIColor muted = theme.textMuted;

    if (slot.isEmpty && !isBeingDragged) {
        // An empty insert is a quiet row with the same bounds as a filled one, not a hole in the chain; hover
        // lifts it the way it lifts a filled insert. The single trailing empty row is the rack's call to action,
        // so it is always labelled. Spare slots exposed during a reorder drag only name themselves on hover.
        const bool isAddRow = (index == lastPopulatedSlot() + 1);
        if (Skin::dark()) Depth::bed(renderer, slotRect, 8.0f);
        else renderer.fillRoundedRect(slotRect, 6.0f, isHovered ? theme.surfaceRaised : theme.surfaceTertiary);
        if (isAddRow || isHovered) {
            const NUIColor ink = isHovered ? theme.textPrimary : muted;
            const float px = slotRect.x + 14.0f;
            renderer.drawLine({px - 4.5f, slotMid}, {px + 4.5f, slotMid}, 1.5f, ink);
            renderer.drawLine({px, slotMid - 4.5f}, {px, slotMid + 4.5f}, 1.5f, ink);
            renderer.drawText("Add an effect", {slotRect.x + 26.0f, renderer.labelTop(slotMid, theme.fontSizeS, slotMid - theme.fontSizeS * 0.62f)}, theme.fontSizeS, ink);
        }
        return;
    }

    if (Skin::dark()) {
        if (isHovered || isBeingDragged) Depth::key(renderer, slotRect, 8.0f);
        else Depth::card(renderer, slotRect, 8.0f, false);
    }
    else renderer.fillRoundedRect(slotRect, 6.0f, (isHovered || isBeingDragged) ? theme.surfaceRaised : theme.surfaceTertiary);
    if (slot.pendingRemoval) {
        renderer.strokeRoundedRect(slotRect, 6.0f, 2.0f, NUIThemeManager::getInstance().getColor("error").withAlpha(0.8f));
    }

    // Chain order, then the power key (the plugin header's key), then the name.
    char numBuf[8];
    std::snprintf(numBuf, sizeof(numBuf), "%d", index + 1);
    if (!Skin::dark()) renderer.drawTextCentered(numBuf, {slotRect.x + 2.0f, slotRect.y, 16.0f, slotRect.height}, theme.fontSizeMicro, muted);

    if (slot.stopped) {
        drawStoppedSlot(renderer, slotRect, slot);
        return;
    }

    const bool on = !slot.bypassed;
    const NUIRect key = powerKeyRect(slotRect);
    if (Skin::dark()) Depth::toggle(renderer, key, on);
    else {
        renderer.fillRoundedRect(key, buttonRadius(key.height), on ? theme.primary : theme.surfaceRaised);
        const NUIColor glyph = on ? theme.textOnPrimary : muted;
        const NUIPoint c = key.center();
        constexpr int kSeg = 12;
        NUIPoint pts[kSeg + 1];
        for (int i = 0; i <= kSeg; ++i) {
            const float t = -0.75f * 3.14159f + 1.5f * 3.14159f * (static_cast<float>(i) / kSeg); // from the top left, round the bottom, to the top right
            pts[i] = {c.x + std::sin(t) * 3.6f, c.y + 0.6f + std::cos(t) * 3.6f};
        }
        renderer.drawPolyline(pts, kSeg + 1, 1.5f, glyph);
        renderer.drawLine({c.x, c.y - 4.6f}, {c.x, c.y - 0.2f}, 1.5f, glyph);
    }

    const bool autoFaulted = slot.bypassed && slot.nonFiniteOutputFault;
    const float knobSize = 18.0f;
    const float knobX = slotRect.right() - knobSize - 4.0f;
    const char* status = autoFaulted ? "Output fault" : (slot.bypassed ? "Bypassed" : nullptr);
    const float statusW = status ? renderer.measureText(status, theme.fontSizeMicro).width : 0.0f;
    if (status) {
        renderer.drawText(status, {knobX - 6.0f - statusW, renderer.labelTop(slotMid, theme.fontSizeMicro, slotMid - theme.fontSizeMicro * 0.62f)}, theme.fontSizeMicro,
                          autoFaulted ? NUIThemeManager::getInstance().getColor("warning") : muted);
    }
    const float textX = key.right() + 8.0f;
    const float textW = std::max(0.0f, knobX - 6.0f - (status ? statusW + 8.0f : 0.0f) - textX);
    renderer.drawText(fitText(renderer, slot.name, theme.fontSizeS, textW), {textX, renderer.labelTop(slotMid, theme.fontSizeS, slotMid - theme.fontSizeS * 0.62f)},
                      theme.fontSizeS, slot.bypassed ? muted : theme.textPrimary);

    // Dry/wet: a quiet arc at the row's end (drag it).
    const NUIRect knobRect{knobX, slotMid - knobSize * 0.5f, knobSize, knobSize};
    auto drawArc = [&](float startAngle, float endAngle, const NUIColor& col) {
        const NUIPoint center = knobRect.center();
        const float radius = knobSize * 0.5f - 3.0f;
        constexpr int kArc = 16;
        NUIPoint pts[kArc + 1];
        for (int i = 0; i <= kArc; ++i) {
            const float ang = startAngle + (endAngle - startAngle) * (static_cast<float>(i) / kArc);
            pts[i] = {center.x + std::cos(ang) * radius, center.y + std::sin(ang) * radius};
        }
        renderer.drawPolyline(pts, kArc + 1, 2.0f, col);
    };
    const float startAng = 0.75f * 3.14159f;
    const float range = 1.5f * 3.14159f;
    drawArc(startAng, startAng + range, theme.backgroundPrimary);
    drawArc(startAng, startAng + range * slot.dryWet, on ? theme.textSecondary : muted.withAlpha(0.5f));
}

// A crashed plugin (owner's pick, 26 Dec 2026): an amber mark where the power key was, and a button that says what it does.
void EffectChainRack::drawStoppedSlot(NUIRenderer& renderer, const NUIRect& slotRect, const EffectSlotInfo& slot) {
    const auto& theme = NUIThemeManager::getInstance().getCurrentTheme();
    const NUIColor ink = NUIThemeManager::getInstance().getColor("textOnStatus");
    const NUIRect mark = powerKeyRect(slotRect);
    const NUIPoint c = mark.center();
    renderer.fillRoundedRect(mark, buttonRadius(mark.height), NUIThemeManager::getInstance().getColor("warning"));
    renderer.drawLine({c.x, c.y - 4.5f}, {c.x, c.y + 1.0f}, 2.0f, ink);
    renderer.fillRoundedRect({c.x - 1.1f, c.y + 2.8f, 2.2f, 2.2f}, 1.1f, ink);

    const NUIRect button = restartRect(slotRect);
    const bool hot = button.contains(m_currentMousePos.x, m_currentMousePos.y);
    renderer.fillRoundedRect(button, buttonRadius(button.height), hot ? theme.primary : theme.surfaceRaised);
    renderer.drawTextCentered("Restart", button, theme.fontSizeS, hot ? theme.textOnPrimary : theme.textPrimary);

    const float x = mark.right() + 8.0f;
    renderer.drawText(fitText(renderer, slot.name, theme.fontSizeS, std::max(0.0f, button.x - 8.0f - x)),
                      {x, slotRect.y + slotRect.height * 0.5f - theme.fontSizeS * 0.62f}, theme.fontSizeS, theme.textSecondary);
}

NUIRect EffectChainRack::slotRectForTop(float slotY) const {
    auto bounds = getBounds();
    return {bounds.x + wellInset(), slotY, bounds.width - 2.0f * wellInset(), rowHeight() - rowGap()};
}

NUIRect EffectChainRack::getSlotBounds(int index) const {
    auto bounds = getBounds();
    return slotRectForTop(bounds.y + wellInset() + index * rowHeight() - m_scrollOffset);
}

bool EffectChainRack::onMouseEvent(const NUIMouseEvent& event) {
    if (!isVisible() || !isEnabled()) return false;

    m_currentMousePos = event.position;

    auto bounds = getBounds();

    // Early exit if mouse is outside our bounds and not dragging
    // Need to allow events if we are capturing mouse (like dragging knob or slot)
    bool isCapturing = (m_activeKnobSlot != -1 || m_draggingSlotIndex != -1);
    if (!bounds.contains(event.position) && !isCapturing) {
        if (m_hoveredSlot != -1) {
            m_hoveredSlot = -1;
            repaint();
        }
        return false;
    }

    // Wheel support (Scroll)
    if (std::abs(event.wheelDelta) > 0.001f && m_activeKnobSlot == -1) {
        m_scrollOffset -= event.wheelDelta * kWheelNotchPx;

        // Clamp against the rows actually drawn, not MAX_SLOTS. Bounding by ten
        // rows let the offset run past the compact row set, and hitTestSlot then
        // rejected the blank area — the rack looked empty until you scrolled back.
        float contentHeight = heightForRows(visibleSlotCount());
        float viewHeight = getBounds().height;
        m_scrollOffset = std::clamp(m_scrollOffset, 0.0f, std::max(0.0f, contentHeight - viewHeight));

        repaint();
        return true;
    }

    float my = event.position.y;
    float mx = event.position.x;

    // Update hover
    m_hoveredSlot = hitTestSlot(my);

    // Hit Testing Helpers
    auto isOverKnob = [&](int index) {
        if (index < 0) return false;
        NUIRect slotRect = getSlotBounds(index);
        float knobX = slotRect.x + slotRect.width - 22.0f;
        return (mx >= knobX - 2 && mx <= knobX + 22) && std::fabs(my - (slotRect.y + slotRect.height * 0.5f)) <= 12.0f;
    };

    auto isOverBypass = [&](int index) {
        if (index < 0) return false;
        NUIRect slotRect = getSlotBounds(index);
        const NUIRect k = powerKeyRect(slotRect);
        return NUIRect{k.x - 3.0f, k.y - 3.0f, k.width + 6.0f, k.height + 6.0f}.contains(mx, my);
    };

    // RELEASED Event Handling (Must be checked before general Drag handling to allow drops)
    if (event.released && event.button == NUIMouseButton::Left) {
        if (m_activeKnobSlot != -1) {
            if (m_platformBridge) {
                // Restore at the dry/wet knob center of the released slot.
                NUIRect slotRect = getSlotBounds(m_activeKnobSlot);
                m_platformBridge->endCursorCapture(
                    static_cast<int>(slotRect.x + slotRect.width - 22.0f + 9.0f),
                    static_cast<int>(slotRect.y + slotRect.height * 0.5f));
            }
            m_activeKnobSlot = -1;
            if (m_onSlotMixFinished) m_onSlotMixFinished();
            return true;
        }

        // Handle Reorder Drop or Click
        if (m_isDraggingReorder && m_draggingSlotIndex != -1) {
             // Fix: Must account for scroll offset to map visual position back to slot index
             float contentY = event.position.y - (bounds.y + wellInset()) + m_scrollOffset;
             int currentTarget = static_cast<int>(contentY / rowHeight());

             if (currentTarget >= 0 && currentTarget < MAX_SLOTS && currentTarget != m_draggingSlotIndex) {
                 if (m_onSlotMoveRequested) {
                     m_onSlotMoveRequested(m_draggingSlotIndex, currentTarget);
                 }
             }
        }
        else {
             // Single Click Action
             // Do nothing (User requested Double Click to open)
        }

        m_draggingSlotIndex = -1;
        m_isDraggingReorder = false;
        // The rack shows every numbered slot while a reorder is in flight and
        // collapses back to the populated rows the moment it ends, so a scroll
        // offset that was legal during the drag can now point past the content.
        clampScrollToContent();
        repaint();
        return true;
    }

    // ONGOING DRAG Handling
    // If we are in dragging mode, consume events (Move/Drag)
    if (m_draggingSlotIndex != -1) {
        // Slot Reorder Drag Check
        m_currentMousePos = event.position;
        float dist = std::abs(event.position.y - m_dragStartPos.y);
        if (dist > 5.0f && !m_isDraggingReorder) {
            m_isDraggingReorder = true;
        }

        // Allow Move/Drag/None buttons to update the drag
        if (event.type == NUIMouseEventType::Drag || event.button == NUIMouseButton::Left || event.button == NUIMouseButton::None) {
             repaint();
             return true;
        }
    }

    // KNOB DRAG Handling
    if (m_activeKnobSlot != -1) {
        // Service-owned frame delta; keep the original diagonal semantics
        // (right and/or up = increase). Shift = fine, matching the app-wide rule.
        const float dragDelta = event.delta.x + (-event.delta.y);

        float sensitivity = 0.005f;
        if (event.modifiers & NUIModifiers::Shift) sensitivity *= 0.25f;

        float newValue = std::clamp(m_slots[m_activeKnobSlot].dryWet + dragDelta * sensitivity, 0.0f, 1.0f);

        if (std::abs(newValue - m_slots[m_activeKnobSlot].dryWet) > 0.001f) {
            m_slots[m_activeKnobSlot].dryWet = newValue;
            if (m_onSlotMixChanged) {
                m_onSlotMixChanged(m_activeKnobSlot, newValue);
            }
            repaint();
        }
        return true;
    }

    // CLICK (PRESSED) Event Handling
    int slotIdx = hitTestSlot(my);

    if (event.pressed && event.button == NUIMouseButton::Left) {
        if (slotIdx >= 0 && slotIdx < MAX_SLOTS) {
             // A crashed plugin's row has no knob and no power key; the rest of it still drags and opens the menu.
             if (!m_slots[slotIdx].isEmpty && m_slots[slotIdx].stopped) {
                 if (restartRect(getSlotBounds(slotIdx)).contains(mx, my)) {
                     if (m_onSlotRestartRequested) m_onSlotRestartRequested(slotIdx);
                 } else {
                     m_draggingSlotIndex = slotIdx;
                     m_dragStartPos = event.position;
                 }
                 return true;
             }
             // 1. Knob Hit Test (non-empty slots only; an empty slot's knob
             // region must not swallow the add-effect click below).
             if (!m_slots[slotIdx].isEmpty && isOverKnob(slotIdx)) {
                 // A double-click puts the insert back to fully wet, the way every
                 // other knob in the kit returns to its default. Paired here as well
                 // as trusting the platform flag (house pattern, NUIDoubleClick.h).
                 // Two presses on the SAME knob (the tracker alone cannot tell slots apart); the platform's flag
                 // already pairs presses by position.
                 const bool again = m_knobClickTracker.registerPress() && slotIdx == m_knobClickSlot;
                 m_knobClickSlot = slotIdx;
                 if (again || event.doubleClick) {
                     if (m_slots[slotIdx].dryWet != kDefaultDryWet) {
                         m_slots[slotIdx].dryWet = kDefaultDryWet;
                         if (m_onSlotMixChanged) m_onSlotMixChanged(slotIdx, kDefaultDryWet);
                         if (m_onSlotMixFinished) m_onSlotMixFinished();
                     }
                     repaint();
                     return true;
                 }
                 m_activeKnobSlot = slotIdx;
                 if (m_platformBridge) {
                     m_platformBridge->beginCursorCapture(
                         this, NUICursorRestorePolicy::GrabOrigin, // the pointer comes back exactly where it was pressed (owner, 13 Dec 2026)
                         static_cast<int>(event.position.x), static_cast<int>(event.position.y));
                 }
                 return true;
             }
             // 2. Bypass Hit Test (non-empty slots only).
             else if (!m_slots[slotIdx].isEmpty && isOverBypass(slotIdx)) {
                 bool newState = !m_slots[slotIdx].bypassed;
                 m_slots[slotIdx].bypassed = newState;
                 m_bypassOverride[slotIdx] = newState ? 1 : 0;
                 if (m_onSlotBypassToggled) m_onSlotBypassToggled(slotIdx, newState);
                 repaint();
                 return true;
             }
             // 3. Slot Click (Selection / Drag Start)
             else {
                 // Empty slot: add an effect on a single click. Reset any in-flight
                 // gesture so a paired release can't swallow it or fire twice.
                 if (m_slots[slotIdx].isEmpty) {
                     m_activeKnobSlot = -1;
                     m_draggingSlotIndex = -1;
                     m_isDraggingReorder = false;
                     m_lastClickSlot = -1;
                     if (m_onAddPluginRequested) m_onAddPluginRequested(slotIdx);
                     return true;
                 }

                 // Non-empty slot: double-click opens it; single press starts drag.
                 // The tracker alone cannot tell rows apart, so both presses must land on the same one.
                 const bool isDoubleClick = m_rowClickTracker.registerPress() && slotIdx == m_lastClickSlot;
                 m_lastClickSlot = slotIdx;

                  if (isDoubleClick) {
                     if (m_onSlotClicked) m_onSlotClicked(slotIdx);
                     m_lastClickSlot = -1; // Reset to avoid triple-click issues
                 } else {
                     // Single click - Prepare for Drag
                     m_draggingSlotIndex = slotIdx;
                     m_dragStartPos = event.position;
                  }
                  return true;
              }
        }
    }
    else if (event.pressed && event.button == NUIMouseButton::Right) {
         if (slotIdx >= 0 && slotIdx < MAX_SLOTS && !m_slots[slotIdx].isEmpty) {
            // Close existing menu properly if it exists
            closeContextMenu();

            m_contextMenu = std::make_shared<NUIContextMenu>();

            // REPLACE ACTION: pick a different plugin for this slot and keep the chain's order,
            // so swapping an insert does not mean delete-then-add in two steps.
            m_contextMenu->addItem("Replace...", [this, slotIdx]() {
                if (m_onSlotReplaceRequested) m_onSlotReplaceRequested(slotIdx);
                repaint();
            });

            // BYPASS ACTION
            bool currentBypass = m_slots[slotIdx].bypassed;
            m_contextMenu->addItem(currentBypass ? "Enable" : "Bypass", [this, slotIdx, currentBypass]() {
                bool newState = !currentBypass;
                m_slots[slotIdx].bypassed = newState;
                m_bypassOverride[slotIdx] = newState ? 1 : 0;
                if (m_onSlotBypassToggled) {
                    m_onSlotBypassToggled(slotIdx, newState);
                }
                repaint();
            });

            // DELETE ACTION. It destroys the insert, so it reads in the error colour, last behind a divider.
            m_contextMenu->addSeparator();
            m_contextMenu->addItem("Delete", [this, slotIdx]() {
                if (m_onSlotRemoveRequested) {
                    m_onSlotRemoveRequested(slotIdx);
                } else {
                    Aestra::Log::warning("[Rack] m_onSlotRemoveRequested is NULL! Callback not bound.");
                }
            });

            // ADD TO ROOT (The only robust way to handle context menus to avoid clipping and coordinate hell)
            NUIComponent* root = this;
            while (root->getParent()) {
                root = root->getParent();
            }

            if (root) {
                root->addChild(m_contextMenu);
                // NUIContextMenu::showAt calls setPosition.
                // Since we are adding to Root, Absolute Position == Relative Position.
                // So passing event.position (Absolute) is correct.
                m_contextMenu->showAt(event.position);
                root->repaint(); // Ensure root repaints to show the new overlay
            } else {
                // Fallback (Should never happen in valid hierarchy)
                addChild(m_contextMenu);
                m_contextMenu->showAt(event.position);
            }

            repaint();
            return true;
        }
    }

    // If we are hovering a valid slot, consume the event to prevent 'fall-through' to parent
    // which might think we are hovering "Add Send" or other overlapped widgets.
    if (m_hoveredSlot != -1) {
        return true;
    }

    return false;
}




void EffectChainRack::setSlot(int index, const EffectSlotInfo& info) {
    if (index >= 0 && index < MAX_SLOTS) {
        // The mixer inspector re-syncs every slot every frame; an identical slot must not
        // repaint (SPEC 3 §4). Compared after the bypass override, which is what is drawn.
        const EffectSlotInfo before = m_slots[index];
        m_slots[index] = info;

        // Apply Override Logic
        if (m_bypassOverride[index] != -1) {
            bool forcedState = (m_bypassOverride[index] == 1);

            // If backend matches override, we are synced -> Clear override
            if (info.bypassed == forcedState) {
                m_bypassOverride[index] = -1;
            } else {
                // Otherwise force UI to keep user choice
                m_slots[index].bypassed = forcedState;
            }
        }
        const EffectSlotInfo& after = m_slots[index];
        if (after.name == before.name && after.bypassed == before.bypassed && after.isEmpty == before.isEmpty &&
            after.dryWet == before.dryWet && after.pendingRemoval == before.pendingRemoval &&
            after.nonFiniteOutputFault == before.nonFiniteOutputFault && after.stopped == before.stopped) {
            return;
        }
        // Removing a plugin shrinks the drawn row set, which can leave the
        // offset scrolled past the last row that still exists.
        clampScrollToContent();
        repaint();
    }
}

void EffectChainRack::clampScrollToContent() {
    const float contentHeight = heightForRows(visibleSlotCount());
    const float viewHeight = getBounds().height;
    m_scrollOffset = std::clamp(m_scrollOffset, 0.0f, std::max(0.0f, contentHeight - viewHeight));
}

const EffectChainRack::EffectSlotInfo& EffectChainRack::getSlot(int index) const {
    static EffectSlotInfo empty;
    if (index >= 0 && index < MAX_SLOTS) {
        return m_slots[index];
    }
    return empty;
}

void EffectChainRack::setOnSlotClicked(std::function<void(int)> callback) {
    m_onSlotClicked = std::move(callback);
}

void EffectChainRack::setOnSlotMoveRequested(std::function<void(int, int)> callback) {
    m_onSlotMoveRequested = std::move(callback);
}

void EffectChainRack::setOnSlotBypassToggled(std::function<void(int, bool)> callback) {
    m_onSlotBypassToggled = std::move(callback);
}

void EffectChainRack::setOnSlotRemoveRequested(std::function<void(int)> callback) {
    m_onSlotRemoveRequested = std::move(callback);
}

void EffectChainRack::setOnSlotReplaceRequested(std::function<void(int)> callback) {
    m_onSlotReplaceRequested = std::move(callback);
}

void EffectChainRack::closeContextMenu() {
    if (!m_contextMenu) return;
    if (auto* parent = m_contextMenu->getParent()) parent->removeChild(m_contextMenu);
    removeChild(m_contextMenu);
    m_contextMenu.reset();
}

void EffectChainRack::setOnAddPluginRequested(std::function<void(int)> callback) {
    m_onAddPluginRequested = std::move(callback);
}

void EffectChainRack::setOnSlotMixChanged(std::function<void(int, float)> callback) {
    m_onSlotMixChanged = std::move(callback);
}

int EffectChainRack::lastPopulatedSlot() const {
    for (int i = MAX_SLOTS - 1; i >= 0; --i) {
        if (!m_slots[i].isEmpty) {
            return i;
        }
    }
    return -1;
}

int EffectChainRack::visibleSlotCount() const {
    // A reorder drag needs every numbered target available as a drop site.
    // The initial ten, or further if the chain has grown past them: not all 64.
    if (m_isDraggingReorder) {
        return std::min(MAX_SLOTS, std::max(INITIAL_SLOTS, lastPopulatedSlot() + 2));
    }
    // Populated slots, plus exactly one "+ Add insert" row.
    return std::min(MAX_SLOTS, lastPopulatedSlot() + 2);
}

int EffectChainRack::hitTestSlot(float y) const {
    auto bounds = getBounds();
    float relativeY = y - bounds.y - wellInset() + m_scrollOffset;
    if (relativeY < 0.0f) {
        return -1;
    }

    int index = static_cast<int>(std::floor(relativeY / rowHeight()));
    // Only rows that are actually drawn are hittable — otherwise clicking the
    // blank area below the rack silently targeted an invisible slot.
    if (index >= 0 && index < visibleSlotCount()) {
        return index;
    }
    return -1;
}

} // namespace AestraUI

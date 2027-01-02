// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "UIMixerPluginDropdown.h"
#include "../Core/NUISkin.h"
#include "../Graphics/NUIDepth.h"

#include "../../AestraCore/include/AestraLog.h"
#include "Helpers/PopupPlacement.h"
#include "Helpers/TextFit.h"
#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "NUIWheel.h"
#include "PaletteDraw.h"
#include "PluginKindIcons.h"
#include "SlotText.h"

#include <algorithm>

namespace AestraUI {

using Aestra::Components::PaletteRow;
using Aestra::Components::PluginFamily;

namespace {

std::string displayName(const PluginFamily& f) {
    return f.variants.size() > 1 ? f.name + " " + f.variants[f.defaultVariant].label : f.name;
}

} // namespace

UIMixerPluginDropdown::UIMixerPluginDropdown() {
    cacheThemeColors();
    setVisible(false);

    // Real text input — same pattern as the library search bar in FileBrowser.
    m_searchInput = std::make_shared<NUITextInput>();
    m_searchInput->setPlaceholderText("Find an effect...");
    m_searchInput->setShowPlaceholderWhenFocused(true);
    m_searchInput->setBackgroundVisible(false);
    m_searchInput->setBorderWidth(0.0f);
    m_searchInput->setTextColor(m_textPrimary);
    m_searchInput->setPlaceholderColor(m_textMuted);
    m_searchInput->setPadding(8.0f);
    m_searchInput->setMaxLength(512);
    m_searchInput->setBorderRadius(4.0f);
    m_searchInput->setOnTextChange([this](const std::string& text) {
        m_searchQuery = text;
        rebuildRows();
        repaint();
    });
    m_searchInput->setOnEscapeKey([this]() { dismiss(); });
    // The keyboard never leaves the search field: arrows move the selection, Return inserts it, Tab opens the
    // full list.
    m_searchInput->setOnArrowKey([this](int direction) { moveSelection(direction); });
    m_searchInput->setOnReturnKey([this]() { activateSelected(); });
    m_searchInput->setOnTabKey([this]() { requestFullList(); });
    addChild(m_searchInput);
}

void UIMixerPluginDropdown::cacheThemeColors() {
    auto& theme = NUIThemeManager::getInstance();
    m_bg = theme.getColor("backgroundPrimary");
    m_bgSecondary = theme.getColor("backgroundSecondary");
    m_border = theme.getColor("border").withAlpha(0.50f);
    m_divider = theme.getColor("borderSubtle").withAlpha(0.50f);
    m_textPrimary = theme.getColor("textPrimary");
    m_textSecondary = theme.getColor("textSecondary");
    m_textMuted = theme.getColor("textMuted");
    m_accent = theme.getColor("primary");
    m_rowHover = theme.getColor("surfaceRaised");
    m_chip = theme.getColor("surfaceTertiary");
    if (Skin::dark()) m_bg = m_bgSecondary; // it floats, so it is a panel, not the ground
}

void UIMixerPluginDropdown::setPluginEntries(std::vector<Aestra::Components::MixerPluginEntry> entries) {
    m_families = Aestra::Components::buildPluginPalette(std::move(entries));
    rebuildRows();
}

void UIMixerPluginDropdown::rebuildRows() {
    const Aestra::Components::PalettePicks picks = m_picks.read ? m_picks.read() : Aestra::Components::PalettePicks{};
    m_rows = Aestra::Components::buildPaletteRows(m_families, m_searchQuery, picks);
    // The best match is ready for Enter: type three letters, press Return.
    m_selectedRow = -1;
    for (size_t i = 0; i < m_rows.size(); ++i) {
        if (m_rows[i].type == PaletteRow::Type::Item) {
            m_selectedRow = static_cast<int>(i);
            break;
        }
    }
    m_hoveredRow = -1;
    m_scrollOffset = 0.0f;
}

void UIMixerPluginDropdown::showAt(const NUIRect& triggerRect, float panelBottomY, float panelTopY) {
    // Defensive: if the catalog is empty when the user opens the dropdown
    // (the setup-time refresh ran before the async plugin scan completed),
    // ask the host to republish. The menu stays open and fills in place once
    // the republished setPluginEntries() arrives on the UI thread.
    if (m_families.empty() && onRequestRefresh) {
        AESTRA_LOG_WARNING("[UIMixerPluginDropdown] open with an empty catalog; requesting refresh");
        onRequestRefresh();
    }
    // A fixed height: the list changes as you type, the box under your eye does not.
    // The full height when the panel has room; in a short panel, what it has (the list shrinks, the footer stays).
    const float totalH = std::min(kHeight, std::max(SEARCH_H + FOOTER_H + ROW_H, panelBottomY - panelTopY - 8.0f));
    float x = triggerRect.x;
    float y = triggerRect.bottom() + 4.0f;
    m_openUpward = false;

    if (y + totalH > panelBottomY) {
        y = triggerRect.y - totalH - 4.0f;
        m_openUpward = true;
        // Panels clip their children: a flipped box that pokes above the
        // panel top is invisible. Pin it inside the panel instead — a menu
        // may overlap the trigger, but it must be on screen.
        const float minTop = panelTopY + 4.0f;
        if (y < minTop) {
            y = minTop;
        }
    }

    openAt(x, y, totalH);
}

void UIMixerPluginDropdown::showBeside(const NUIRect& triggerRect, float viewTopY, float viewBottomY) {
    if (m_families.empty() && onRequestRefresh) {
        AESTRA_LOG_WARNING("[UIMixerPluginDropdown] open with an empty catalog; requesting refresh");
        onRequestRefresh();
    }
    const float totalH = std::min(kHeight, std::max(SEARCH_H + FOOTER_H + ROW_H, viewBottomY - viewTopY - 8.0f));
    m_openUpward = false;
    openAt(triggerRect.x, PopupPlacement::besideY(triggerRect.y, totalH, viewTopY, viewBottomY), totalH);
}

void UIMixerPluginDropdown::openAt(float x, float y, float totalH) {
    setBounds(NUIRect{x, y, kWidth, totalH});
    m_searchInput->setBounds(NUIRect{x + 32.0f, y + 4.0f, kWidth - 80.0f, SEARCH_H - 8.0f});
    // Clear the model before updating the child input: setText() emits the
    // input callback synchronously.
    m_searchQuery.clear();
    m_searchInput->setText("");
    m_open = true;
    setPopupOverlayOpen(this, true);
    setVisible(true);
    m_hoveredFooter = false;
    rebuildRows(); // picks may have changed since the last open
    m_searchInput->setFocused(true);
    repaint();
}

void UIMixerPluginDropdown::hide() {
    if (!m_open)
        return;
    m_open = false;
    setPopupOverlayOpen(this, false);
    setVisible(false);
    setFocused(false);
    m_hoveredRow = -1;
    m_hoveredFooter = false;
}

void UIMixerPluginDropdown::dismiss() {
    hide();
    if (onDismissed)
        onDismissed();
}

void UIMixerPluginDropdown::moveSelection(int direction) {
    if (!m_open || m_rows.empty())
        return;
    const int count = static_cast<int>(m_rows.size());
    int next = m_selectedRow < 0 ? (direction < 0 ? count : -1) : m_selectedRow;
    do {
        next += direction < 0 ? -1 : 1;
        if (next < 0 || next >= count)
            return; // clamped at the ends
    } while (m_rows[static_cast<size_t>(next)].type != PaletteRow::Type::Item);
    m_selectedRow = next;
    m_hoveredRow = -1; // the keyboard owns the highlight until the pointer moves
    scrollRowIntoView(next);
    repaint();
}

void UIMixerPluginDropdown::activateSelected() {
    if (m_open && m_selectedRow >= 0)
        insertRow(m_selectedRow);
}

void UIMixerPluginDropdown::insertRow(int rowIndex) {
    if (rowIndex < 0 || rowIndex >= static_cast<int>(m_rows.size()))
        return;
    const auto& row = m_rows[static_cast<size_t>(rowIndex)];
    if (row.type != PaletteRow::Type::Item)
        return;
    const auto& family = m_families[static_cast<size_t>(row.family)];
    const std::string pluginId = family.defaultId();
    const std::string pluginName = displayName(family);
    auto selected = onPluginSelected;
    auto record = m_picks.recordUse;
    dismiss();
    if (record)
        record(pluginId);
    if (selected)
        selected(pluginId, pluginName);
}

bool UIMixerPluginDropdown::offersScan() const {
    if (!m_open)
        return false;
    for (const auto& r : m_rows)
        if (r.type == PaletteRow::Type::Item)
            return false;
    return !m_searchQuery.empty() || m_families.empty();
}

void UIMixerPluginDropdown::requestScan() {
    if (m_scan.scanning || !onScanRequested)
        return;
    onScanRequested();
}

void UIMixerPluginDropdown::requestFullList() {
    if (!m_open)
        return;
    const std::string query = m_searchQuery;
    auto browse = onBrowseAllRequested;
    dismiss();
    if (browse)
        browse(query);
}

float UIMixerPluginDropdown::rowHeight(const PaletteRow& row) const {
    switch (row.type) {
    case PaletteRow::Type::Header:
        return HEADER_H;
    case PaletteRow::Type::Hint:
        return HINT_H;
    case PaletteRow::Type::Item:
        break;
    }
    return ROW_H;
}

std::vector<DropdownScroll::Span> UIMixerPluginDropdown::spans() const {
    std::vector<DropdownScroll::Span> out;
    out.reserve(m_rows.size());
    float y = 4.0f; // breathing room under the search divider
    for (const auto& r : m_rows) {
        out.push_back({y, rowHeight(r)});
        y += rowHeight(r);
    }
    return out;
}

float UIMixerPluginDropdown::listViewportH() const {
    return std::max(0.0f, getBounds().height - SEARCH_H - FOOTER_H);
}

float UIMixerPluginDropdown::contentHeight() const {
    const auto s = spans();
    return s.empty() ? 0.0f : s.back().y + s.back().h + 4.0f;
}

void UIMixerPluginDropdown::scrollRowIntoView(int rowIndex) {
    const auto s = spans();
    if (rowIndex < 0 || rowIndex >= static_cast<int>(s.size()))
        return;
    // The first plugin of a section brings its header into view with it.
    float top = s[static_cast<size_t>(rowIndex)].y;
    float h = s[static_cast<size_t>(rowIndex)].h;
    if (rowIndex > 0 && m_rows[static_cast<size_t>(rowIndex - 1)].type == PaletteRow::Type::Header) {
        top = s[static_cast<size_t>(rowIndex - 1)].y;
        h += s[static_cast<size_t>(rowIndex - 1)].h;
    }
    m_scrollOffset = DropdownScroll::ensureVisible(m_scrollOffset, top, h, contentHeight(), listViewportH());
}

int UIMixerPluginDropdown::hitTestRow(const NUIPoint& p) const {
    const auto b = getBounds();
    if (!b.contains(p))
        return -1;
    const int hit = DropdownScroll::hitTest(spans(), p.y - (b.y + SEARCH_H), m_scrollOffset, listViewportH());
    if (hit < 0 || m_rows[static_cast<size_t>(hit)].type != PaletteRow::Type::Item)
        return -1;
    return hit;
}

bool UIMixerPluginDropdown::hitTestFooter(const NUIPoint& p) const {
    const auto b = getBounds();
    const float fy = b.bottom() - FOOTER_H;
    return p.y >= fy && p.y < b.bottom() && p.x >= b.x && p.x < b.right();
}

void UIMixerPluginDropdown::renderItem(NUIRenderer& renderer, const PaletteRow& row, const NUIRect& rect, bool hot) {
    const auto& family = m_families[static_cast<size_t>(row.family)];
    if (hot && Skin::dark())
        Depth::key(renderer, {rect.x, rect.y + 1.0f, rect.width, rect.height - 2.0f}, 7.0f);
    else if (hot)
        renderer.fillRoundedRect(rect, 6.0f, m_rowHover);
    constexpr float kFont = 13.0f;
    constexpr float kMetaFont = 11.0f;
    const float midY = rect.y + rect.height * 0.5f;

    PaletteDraw::icon(renderer, pluginKindIconSvg(family.kind), {rect.x + 8.0f, midY - 8.0f, 16.0f, 16.0f},
                      hot ? m_accent : m_textMuted);

    // Right side first, so the name knows how much room it has: with a search, the kind as a chip (why it
    // matched is often the kind); without, the maker.
    float right = rect.right() - 8.0f;
    if (!m_searchQuery.empty()) {
        const char* kind = Aestra::Components::pluginKindLabel(family.kind);
        const float w = renderer.measureText(kind, kMetaFont).width + 12.0f;
        const NUIRect chip{right - w, midY - 9.0f, w, 18.0f};
        renderer.fillRoundedRect(chip, 4.0f, m_chip);
        renderer.drawTextCentered(kind, chip, kMetaFont, m_textSecondary);
        right = chip.x - 8.0f;
    } else if (!family.maker.empty()) {
        const std::string maker = TextFit::fitToWidth(
            family.maker, 96.0f, [&](const std::string& s) { return renderer.measureText(s, kMetaFont).width; });
        const float w = renderer.measureText(maker, kMetaFont).width;
        renderer.drawText(maker, {right - w, SlotText::slotTextY(renderer, rect, kMetaFont)}, kMetaFont, m_textMuted);
        right -= w + 8.0f;
    }
    // How many builds the row stands for: "x12" (the variant is chosen in the full list; the finder inserts
    // the default).
    if (family.variants.size() > 1) {
        const std::string n = "x" + std::to_string(family.variants.size());
        const float w = renderer.measureText(n, 10.0f).width + 10.0f;
        const NUIRect pill{right - w, midY - 8.0f, w, 16.0f};
        renderer.fillRoundedRect(pill, 4.0f, m_chip);
        renderer.drawTextCentered(n, pill, 10.0f, m_textSecondary);
        right = pill.x - 8.0f;
    }

    // The name, with the part that matched the search in the accent.
    const float nameX = rect.x + 32.0f;
    const std::string name = TextFit::fitToWidth(family.name, std::max(0.0f, right - nameX), [&](const std::string& s) {
        return renderer.measureText(s, kFont).width;
    });
    const float ty = SlotText::slotTextY(renderer, rect, kFont);
    const size_t visible = name.size() == family.name.size() ? name.size() : name.size() - 3; // before the "..."
    if (row.matchLength == 0 || row.matchStart >= visible) {
        renderer.drawText(name, {nameX, ty}, kFont, m_textPrimary);
        return;
    }
    const size_t end = std::min(row.matchStart + row.matchLength, visible);
    const std::string before = name.substr(0, row.matchStart);
    const std::string match = name.substr(row.matchStart, end - row.matchStart);
    const std::string after = name.substr(end);
    float x = nameX;
    renderer.drawText(before, {x, ty}, kFont, m_textPrimary);
    x += renderer.measureText(before, kFont).width;
    renderer.drawText(match, {x, ty}, kFont, m_accent);
    x += renderer.measureText(match, kFont).width;
    renderer.drawText(after, {x, ty}, kFont, m_textPrimary);
}

void UIMixerPluginDropdown::onRender(NUIRenderer& renderer) {
    // The open finder draws in the root overlay pass, above every panel.
    // Renders that never start at a root keep the inline draw (the mixer's
    // own manual paint call still works off-root).
    if (!popupOverlayPassActive())
        renderPopupOverlay(renderer);
}

void UIMixerPluginDropdown::renderPopupOverlay(NUIRenderer& renderer) {
    if (!m_open)
        return;
    const auto b = getBounds();
    if (b.isEmpty())
        return;

    if (Skin::dark()) {
        Depth::floatingCard(renderer, b, RADIUS, m_bg, 1.5f);
        Depth::bed(renderer, {b.x + 7.0f, b.y + 6.0f, b.width - 14.0f, SEARCH_H - 12.0f}, 8.0f);
    } else {
        renderer.fillRoundedRect(b, RADIUS, m_bg);
    }
    renderer.setClipRect(b);

    // Search: the glass, the field, and the way out.
    PaletteDraw::icon(renderer, PaletteDraw::kSearchSvg, {b.x + 12.0f, b.y + SEARCH_H * 0.5f - 7.0f, 14.0f, 14.0f},
                      m_textMuted);
    renderChildren(renderer);
    PaletteDraw::keyCap(renderer, "Esc", b.right() - (Skin::dark() ? 15.0f : 12.0f), b.y + SEARCH_H * 0.5f, m_chip, m_textSecondary);
    if (!Skin::dark()) renderer.drawLine({b.x, b.y + SEARCH_H}, {b.right(), b.y + SEARCH_H}, 1.0f, m_divider);

    // The list.
    const float listTop = b.y + SEARCH_H;
    const float listH = listViewportH();
    m_scrollOffset = DropdownScroll::clampOffset(m_scrollOffset, contentHeight(), listH);
    const auto s = spans();
    renderer.setClipRect(NUIRect{b.x, listTop, b.width, listH});
    for (size_t i = 0; i < m_rows.size(); ++i) {
        const auto& row = m_rows[i];
        const NUIRect rect{b.x + 6.0f, listTop + s[i].y - m_scrollOffset, b.width - 12.0f, s[i].h};
        if (rect.bottom() < listTop || rect.y > listTop + listH)
            continue;
        switch (row.type) {
        case PaletteRow::Type::Header: {
            const NUIRect label{rect.x + 6.0f, rect.y + 6.0f, rect.width, rect.height - 6.0f};
            renderer.drawText(row.text, {label.x, SlotText::slotTextY(renderer, label, 10.5f)}, 10.5f, m_textMuted);
            break;
        }
        case PaletteRow::Type::Hint:
            renderer.drawTextCentered(row.text, rect, 12.0f, m_textMuted);
            break;
        case PaletteRow::Type::Item:
            renderItem(renderer, row, rect,
                       static_cast<int>(i) == m_hoveredRow || static_cast<int>(i) == m_selectedRow);
            break;
        }
    }
    m_scanLink = {};
    if (offersScan()) {
        // Nothing for this search: say so, and offer the way to more (a plugin installed since the last scan).
        const std::string msg =
            m_searchQuery.empty() ? "No effects found yet" : "Nothing matches \"" + m_searchQuery + "\"";
        const float midY = listTop + listH * 0.42f;
        renderer.drawTextCentered(msg, NUIRect{b.x, midY - 22.0f, b.width, 20.0f}, 13.0f, m_textSecondary);
        const std::string offer = scanOfferText();
        const float w = renderer.measureText(offer, 12.5f).width + 20.0f;
        m_scanLink = {b.x + (b.width - w) * 0.5f, midY + 2.0f, w, 26.0f};
        if (!m_scan.scanning && m_hoveredScanLink)
            renderer.fillRoundedRect(m_scanLink, 6.0f, m_chip);
        renderer.drawTextCentered(offer, m_scanLink, 12.5f, m_scan.scanning ? m_textMuted : m_accent);
    }
    renderer.setClipRect(b);

    // Slim indicator, same idiom as the plugin browser's list (2 px rail + thumb).
    const float trackY = listTop + 4.0f;
    const float trackH = std::max(0.0f, listH - 8.0f);
    const auto t = DropdownScroll::thumb(m_scrollOffset, contentHeight(), listH, trackH);
    if (t.height > 0.0f) {
        const float barX = b.right() - 5.0f;
        renderer.fillRoundedRect(NUIRect{barX, trackY, 2.0f, trackH}, 1.0f, m_divider);
        renderer.fillRoundedRect(NUIRect{barX, trackY + t.top, 2.0f, t.height}, 1.0f, m_textMuted.withAlpha(0.6f));
    }

    // Footer: the way to everything, and its key.
    const float fy = b.bottom() - FOOTER_H;
    const NUIRect footer{b.x, fy, b.width, FOOTER_H};
    if (m_hoveredFooter && Skin::dark())
        Depth::key(renderer, {footer.x + 6.0f, footer.y + 4.0f, footer.width - 12.0f, footer.height - 9.0f}, 7.0f);
    else if (m_hoveredFooter)
        renderer.fillRect(footer, m_chip);
    renderer.drawLine({b.x, fy}, {b.right(), fy}, 1.0f, m_divider);
    const char* label = m_searchQuery.empty() ? "Browse everything" : "See all results";
    renderer.drawText(label, {b.x + 14.0f, SlotText::slotTextY(renderer, footer, 12.5f)}, 12.5f,
                      m_hoveredFooter ? m_textPrimary : m_textSecondary);
    const float capX =
        PaletteDraw::keyCap(renderer, "Tab", b.right() - 12.0f, fy + FOOTER_H * 0.5f, m_chip, m_textSecondary);
    const std::string count = std::to_string(m_families.size());
    const float cw = renderer.measureText(count, 11.0f).width;
    renderer.drawText(count, {capX - 8.0f - cw, SlotText::slotTextY(renderer, footer, 11.0f)}, 11.0f, m_textMuted);

    renderer.clearClipRect();
    renderer.strokeRoundedRect(b, RADIUS, 1.0f, m_border);
}

NUIRect UIMixerPluginDropdown::popupOverlayBounds() const {
    return m_open ? getBounds() : NUIRect{};
}

bool UIMixerPluginDropdown::onMouseEvent(const NUIMouseEvent& event) {
    if (!m_open)
        return false;
    const auto b = getBounds();

    if (event.pressed && !b.contains(event.position)) { // a click outside dismisses
        dismiss();
        return true;
    }
    if (!b.contains(event.position))
        return false;

    // Wheel over the dropdown scrolls its list and is consumed here, so it
    // never reaches the mixer's horizontal channel scroll underneath.
    if (event.wheelDelta != 0.0f) {
        m_scrollOffset = DropdownScroll::applyWheel(m_scrollOffset, event.wheelDelta, kWheelNotchPx, contentHeight(),
                                                    listViewportH());
        m_hoveredRow = hitTestRow(event.position);
        if (m_hoveredRow >= 0)
            m_selectedRow = m_hoveredRow; // one lit row: the one under the pointer, as when the pointer moves
        repaint();
        return true;
    }

    // Hover first, so the search field cannot swallow it. A pointer over a row takes the highlight from the
    // keyboard selection, so there is only ever one lit row.
    const int row = hitTestRow(event.position);
    if (row != m_hoveredRow) {
        m_hoveredRow = row;
        if (row >= 0)
            m_selectedRow = row;
        repaint();
    }
    const bool overScan = m_scanLink.contains(event.position);
    if (overScan != m_hoveredScanLink) {
        m_hoveredScanLink = overScan;
        repaint();
    }
    const bool footer = hitTestFooter(event.position);
    if (footer != m_hoveredFooter) {
        m_hoveredFooter = footer;
        repaint();
    }

    if (m_searchInput && m_searchInput->isVisible() && m_searchInput->getBounds().contains(event.position)) {
        if (m_searchInput->onMouseEvent(event))
            return true;
    }

    if (event.pressed && event.button == NUIMouseButton::Left) {
        if (hitTestFooter(event.position)) {
            requestFullList();
            return true;
        }
        if (offersScan() && m_scanLink.contains(event.position)) { // the rect is from the last render
            requestScan();
            return true;
        }
        if (const int pressed = hitTestRow(event.position); pressed >= 0) { // the live position, not stale hover
            insertRow(pressed);
            return true;
        }
    }
    return true; // consume events while open
}

bool UIMixerPluginDropdown::onKeyEvent(const NUIKeyEvent& event) {
    if (!m_open)
        return false;
    if (event.pressed && event.keyCode == NUIKeyCode::Escape) {
        dismiss();
        return true;
    }
    return false;
}

} // namespace AestraUI

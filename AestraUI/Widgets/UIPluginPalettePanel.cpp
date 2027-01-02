// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "UIPluginPalettePanel.h"
#include "../Core/NUISkin.h"
#include "../Graphics/NUIDepth.h"
#include "../Graphics/ButtonShape.h"

#include "Helpers/TextFit.h"
#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "NUIWheel.h"
#include "PaletteDraw.h"
#include "../Core/NUIGlyphs.h"
#include "PluginKindIcons.h"
#include "SlotText.h"

#include <algorithm>

namespace AestraUI {

using Aestra::Components::PaletteFilter;
using Aestra::Components::PluginFamily;
using Aestra::Components::PluginKind;

namespace {

std::string fit(NUIRenderer& renderer, const std::string& text, float width, float font) {
    return TextFit::fitToWidth(text, width, [&](const std::string& s) { return renderer.measureText(s, font).width; });
}

const char* formatLabel(const std::string& format) {
    return format == "Internal" ? "Aestra" : format.c_str();
}

} // namespace

UIPluginPalettePanel::UIPluginPalettePanel() {
    setId("UIPluginPalettePanel");
    cacheThemeColors();
    setVisible(false);
    m_searchInput = std::make_shared<NUITextInput>();
    m_searchInput->setPlaceholderText("Search name, maker or kind");
    m_searchInput->setShowPlaceholderWhenFocused(true);
    m_searchInput->setBackgroundVisible(false);
    m_searchInput->setBorderWidth(0.0f);
    m_searchInput->setTextColor(m_text);
    m_searchInput->setPlaceholderColor(m_muted);
    m_searchInput->setPadding(6.0f);
    m_searchInput->setMaxLength(512);
    m_searchInput->setOnTextChange([this](const std::string& text) {
        m_query = text;
        refilter(false);
        repaint();
    });
    m_searchInput->setOnEscapeKey([this]() { close(); });
    m_searchInput->setOnArrowKey([this](int direction) { moveSelection(direction); });
    m_searchInput->setOnReturnKey([this]() { insertSelected(); });
    addChild(m_searchInput);
}

void UIPluginPalettePanel::cacheThemeColors() {
    auto& theme = NUIThemeManager::getInstance();
    m_scrim = NUIColor(0.0f, 0.0f, 0.0f, 0.55f); // black: a theme colour blends into the surfaces it should dim
    m_bg = theme.getColor("backgroundPrimary");
    m_well = theme.getColor("backgroundSecondary");
    m_border = theme.getColor("border").withAlpha(0.6f);
    m_divider = theme.getColor("borderSubtle").withAlpha(0.6f);
    m_text = theme.getColor("textPrimary");
    m_text2 = theme.getColor("textSecondary");
    m_muted = theme.getColor("textMuted");
    m_accent = theme.getColor("primary");
    m_accentInk = theme.getColor("textOnPrimary");
    m_selEdge = theme.getColor("selectionEdge");
    m_row = theme.getColor("surfaceTertiary");
    m_raised = theme.getColor("surfaceRaised");
    if (Skin::dark()) m_bg = m_well; // it floats, so it is a panel, not the ground
}

void UIPluginPalettePanel::open(std::vector<Aestra::Components::MixerPluginEntry> catalog, const std::string& query,
                                Aestra::Components::PaletteInsertTarget target) {
    m_families = Aestra::Components::buildPluginPalette(std::move(catalog));
    m_target = std::move(target);
    m_filter = {};
    m_query = query;
    m_open = true;
    if (auto* parent = getParent())
        setBounds(parent->getBounds());
    layoutBox();
    refreshPicks();
    m_searchInput->setText(query); // emits the change callback, which refilters
    refilter(false);
    setVisible(true);
    setPopupOverlayOpen(this, true);
    bringToFront();
    m_searchInput->setFocused(true);
    repaint();
}

void UIPluginPalettePanel::close() {
    if (!m_open)
        return;
    m_open = false;
    m_searchInput->setFocused(false);
    setPopupOverlayOpen(this, false);
    setVisible(false);
    auto closed = onClosed;
    if (closed)
        closed();
}

void UIPluginPalettePanel::setCatalog(std::vector<Aestra::Components::MixerPluginEntry> catalog) {
    // Keep the selected plugin by name and maker: indices move when the catalog grows.
    const auto* f = current();
    const std::string name = f ? f->name : std::string(), maker = f ? f->maker : std::string();
    const std::string variant = m_variant;
    m_families = Aestra::Components::buildPluginPalette(std::move(catalog));
    refilter(false);
    for (size_t i = 0; f && i < m_visible.size(); ++i) {
        const auto& g = m_families[static_cast<size_t>(m_visible[i])];
        if (g.name == name && g.maker == maker) {
            m_selected = static_cast<int>(i);
            const bool stillThere =
                std::any_of(g.variants.begin(), g.variants.end(),
                            [&](const Aestra::Components::PluginVariant& v) { return v.label == variant; });
            m_variant = stillThere ? variant : g.variants[g.defaultVariant].label;
            scrollSelectedIntoView();
            break;
        }
    }
    repaint();
}

void UIPluginPalettePanel::requestScan() {
    if (m_scan.scanning || !onScanRequested)
        return;
    onScanRequested();
}

void UIPluginPalettePanel::refreshPicks() {
    m_picks = readPicks ? readPicks() : Aestra::Components::PalettePicks{};
}

void UIPluginPalettePanel::setFilter(PaletteFilter filter) {
    m_filter = std::move(filter);
    refilter(true);
    repaint();
}

void UIPluginPalettePanel::refilter(bool keepSelection) {
    const int keep = (keepSelection && current()) ? m_visible[static_cast<size_t>(m_selected)] : -1;
    m_visible = Aestra::Components::filterPalette(m_families, m_query, m_filter, m_picks);
    m_selected = m_visible.empty() ? -1 : 0;
    if (keep >= 0) {
        const auto it = std::find(m_visible.begin(), m_visible.end(), keep);
        if (it != m_visible.end())
            m_selected = static_cast<int>(it - m_visible.begin());
    }
    if (!keepSelection)
        m_scroll = 0.0f;
    // The same plugin still selected keeps the variant chosen for it (starring re-filters); a new one starts on
    // its default.
    const bool same = keep >= 0 && current() && m_visible[static_cast<size_t>(m_selected)] == keep;
    if (const auto* f = current(); f && !same)
        m_variant = f->variants[f->defaultVariant].label;
    m_hovered = -1;
}

const PluginFamily* UIPluginPalettePanel::current() const {
    if (m_selected < 0 || m_selected >= static_cast<int>(m_visible.size()))
        return nullptr;
    return &m_families[static_cast<size_t>(m_visible[static_cast<size_t>(m_selected)])];
}

std::string UIPluginPalettePanel::currentVariantId() const {
    const auto* f = current();
    if (!f)
        return {};
    for (const auto& v : f->variants)
        if (v.label == m_variant)
            return v.id;
    return f->defaultId();
}

void UIPluginPalettePanel::selectVariant(const std::string& label) {
    m_variant = label;
    repaint();
}

void UIPluginPalettePanel::moveSelection(int direction) {
    if (m_visible.empty())
        return;
    const int next = std::clamp(m_selected + (direction < 0 ? -1 : 1), 0, static_cast<int>(m_visible.size()) - 1);
    if (next == m_selected)
        return;
    m_selected = next;
    if (const auto* f = current())
        m_variant = f->variants[f->defaultVariant].label;
    scrollSelectedIntoView();
    repaint();
}

void UIPluginPalettePanel::insertSelected() {
    const auto* f = current();
    if (!f)
        return;
    const std::string id = currentVariantId();
    const std::string name = f->variants.size() > 1 ? f->name + " " + m_variant : f->name;
    auto insert = m_target.insert;
    auto record = recordUse;
    close();
    if (record)
        record(id);
    if (insert)
        insert(id, name);
}

void UIPluginPalettePanel::toggleFavoriteSelected() {
    const auto* f = current();
    if (!f || !setFavorite)
        return;
    // Starring marks the variant in view (twelve starred LSP equalizers would flood the library's Favorites);
    // unstarring clears every starred variant, since any one of them makes the plugin a favorite.
    const bool star = !Aestra::Components::isFavoriteFamily(*f, m_picks);
    std::vector<std::string> ids;
    if (star)
        ids.push_back(currentVariantId());
    else
        for (const auto& v : f->variants)
            ids.push_back(v.id);
    setFavorite(ids, star);
    refreshPicks();
    refilter(true); // the Favorites chip may now hide or show it
    repaint();
}

// ---------------------------------------------------------------- layout

void UIPluginPalettePanel::layoutBox() {
    const NUIRect b = getBounds();
    const float w = std::min(kMaxW, b.width - 48.0f), h = std::min(kMaxH, b.height - 48.0f);
    m_box = {std::round(b.x + (b.width - w) * 0.5f), std::round(b.y + (b.height - h) * 0.5f), w, h};
    m_close = {m_box.right() - 40.0f, m_box.y + (TOP_H - 28.0f) * 0.5f, 28.0f, 28.0f};
    const float searchX = m_box.x + 196.0f;
    const float searchW = std::min(440.0f, m_close.x - 16.0f - searchX);
    m_searchInput->setBounds({searchX + 28.0f, m_box.y + (TOP_H - 32.0f) * 0.5f, searchW - 32.0f, 32.0f});
}

void UIPluginPalettePanel::layoutChips(NUIRenderer& renderer) {
    m_chips.clear();
    using Kind = Chip::Kind;
    m_chips.push_back({Kind::Scope,
                       "Favorites",
                       static_cast<int>(PaletteFilter::Scope::Favorites),
                       {},
                       {},
                       m_filter.scope == PaletteFilter::Scope::Favorites});
    m_chips.push_back({Kind::Scope,
                       "Recent",
                       static_cast<int>(PaletteFilter::Scope::Recent),
                       {},
                       {},
                       m_filter.scope == PaletteFilter::Scope::Recent});
    for (PluginKind k : Aestra::Components::kindsPresent(m_families))
        m_chips.push_back({Kind::PluginKind,
                           Aestra::Components::pluginKindLabel(k),
                           static_cast<int>(k),
                           {},
                           {},
                           m_filter.kind && *m_filter.kind == k});
    std::vector<std::string> makers = Aestra::Components::makersPresent(m_families);

    // Wrap into at most kMaxChipRows lines (CodeRabbit, #1512: with enough makers the chips pushed the list to zero
    // height); a wider gap between the three groups. Makers that do not fit get no chip: a muted note says how many,
    // and their names still match a search. The active maker always keeps its chip.
    constexpr int kMaxChipRows = 3;
    const float left = m_box.x + 16.0f, right = m_box.right() - 16.0f, top = m_box.y + TOP_H + 10.0f;
    float x = left, y = top;
    int row = 0;
    Kind group = Kind::Scope;
    constexpr float kChipPad = 10.0f; // PaletteDraw::chipWidth's default side padding
    auto place = [&](Chip& c, float reserve) {
        float w = PaletteDraw::chipWidth(renderer, c.label, 12.0f);
        float gx = x + (c.kind != group ? 10.0f : 0.0f);
        int r = row;
        float gy = y;
        if (gx + w + reserve > right) {
            gx = left;
            gy += CHIP_H + 6.0f;
            ++r;
        }
        if (r >= kMaxChipRows)
            return false;
        if (gx + w > right) {
            // Wider than a whole row (CodeRabbit, #1512: maker names come from plugin metadata, uncapped): the
            // label shortens to fit. Only the label: a maker chip filters by c.maker, the whole name.
            c.label = fit(renderer, c.label, right - gx - 2.0f * kChipPad, 12.0f);
            w = PaletteDraw::chipWidth(renderer, c.label, 12.0f);
        }
        group = c.kind;
        x = gx + w + 6.0f;
        y = gy;
        row = r;
        c.rect = {gx, gy, w, CHIP_H};
        return true;
    };
    for (auto& c : m_chips)
        place(c, 0.0f); // scopes and kinds: a handful, always fit
    m_makersNote.clear();
    for (size_t i = 0; i < makers.size(); ++i) {
        Chip c{Kind::Maker, makers[i], 0, makers[i], {}, m_filter.maker == makers[i]};
        const size_t rest = makers.size() - i - 1;
        const float reserve =
            rest > 0
                ? renderer.measureText("+" + std::to_string(rest + 1) + " makers: type a name", 11.5f).width + 10.0f
                : 0.0f;
        if (!place(c, i + 1 < makers.size() ? reserve : 0.0f)) {
            // Out of rows. The active maker, if still to come, takes the last placed maker chip's place.
            const auto active =
                std::find(makers.begin() + static_cast<std::ptrdiff_t>(i), makers.end(), m_filter.maker);
            m_makersNote = "+" + std::to_string(makers.size() - i) + " makers: type a name";
            if (!m_filter.maker.empty() && active != makers.end() && !m_chips.empty() &&
                m_chips.back().kind == Kind::Maker) {
                // Bounded like any chip, leaving the note its room after it on the same row.
                Chip& last = m_chips.back();
                const float noteRoom = renderer.measureText(m_makersNote, 11.5f).width + 10.0f;
                last.maker = *active;
                last.label = fit(renderer, *active, right - noteRoom - last.rect.x - 2.0f * kChipPad, 12.0f);
                last.on = true;
                last.rect.width = PaletteDraw::chipWidth(renderer, last.label, 12.0f);
                x = last.rect.right() + 6.0f;
            }
            m_makersNoteAt = {x + 4.0f, y};
            break;
        }
        m_chips.push_back(c);
    }
    float chipsBottom = top - 10.0f;
    for (const auto& c : m_chips)
        chipsBottom = std::max(chipsBottom, c.rect.bottom());
    chipsBottom += 10.0f;
    m_list = {m_box.x, chipsBottom, m_box.width - DETAIL_W, m_box.bottom() - chipsBottom};
    m_detail = {m_list.right(), chipsBottom, DETAIL_W, m_list.height};
}

int UIPluginPalettePanel::rowAt(const NUIPoint& p) const {
    if (!m_list.contains(p))
        return -1;
    const float y = p.y - m_list.y - 4.0f + m_scroll;
    if (y < 0.0f)
        return -1;
    const int i = static_cast<int>(y / ROW_H);
    return i < static_cast<int>(m_visible.size()) ? i : -1;
}

void UIPluginPalettePanel::scrollSelectedIntoView() {
    if (m_selected < 0)
        return;
    m_scroll =
        DropdownScroll::ensureVisible(m_scroll, 4.0f + m_selected * ROW_H, ROW_H, contentHeight(), m_list.height);
}

// ---------------------------------------------------------------- render

void UIPluginPalettePanel::onRender(NUIRenderer& renderer) {
    // The open panel draws in the root overlay pass, above every panel.
    // Renders that never start at a root keep the inline draw.
    if (!popupOverlayPassActive())
        renderPopupOverlay(renderer);
}

void UIPluginPalettePanel::renderPopupOverlay(NUIRenderer& renderer) {
    if (!m_open)
        return;
    const NUIRect host = getParent() ? getParent()->getBounds() : getBounds();
    const NUIRect self = getBounds();
    if (host.x != self.x || host.y != self.y || host.width != self.width || host.height != self.height) {
        setBounds(host); // the window was resized while open
        layoutBox();
    }
    renderer.fillRect(getBounds(), m_scrim);
    if (Skin::dark()) Depth::floatingCard(renderer, m_box, RADIUS, m_bg, 2.0f);
    else renderer.fillRoundedRect(m_box, RADIUS, m_bg);
    layoutChips(renderer);

    // Top bar: what this is, how much there is, the search, the way out.
    const NUIRect top{m_box.x, m_box.y, m_box.width, TOP_H};
    renderer.drawText("Find an effect", {m_box.x + 18.0f, SlotText::slotTextY(renderer, top, 15.0f)}, 15.0f, m_text);
    const float titleW = renderer.measureText("Find an effect", 15.0f).width;
    const std::string count = m_scan.scanning
                                  ? "Scanning " + std::to_string(Aestra::Components::scanPercent(m_scan)) + "%"
                                  : std::to_string(m_families.size()) + " plugins";
    renderer.drawText(fit(renderer, count, 170.0f - titleW, 12.0f),
                      {m_box.x + 26.0f + titleW, SlotText::slotTextY(renderer, top, 12.0f)}, 12.0f,
                      m_scan.scanning ? m_accent : m_muted);
    const NUIRect field = m_searchInput->getBounds();
    const NUIRect fieldWell{field.x - 28.0f, field.y, field.width + 32.0f, field.height};
    if (Skin::dark()) {
        Depth::bed(renderer, fieldWell, 8.0f);
    } else {
        renderer.fillRoundedRect(fieldWell, 8.0f, m_well);
        renderer.strokeRoundedRect(fieldWell, 8.0f, 1.0f, m_divider);
    }
    PaletteDraw::icon(renderer, PaletteDraw::kSearchSvg, {fieldWell.x + 10.0f, fieldWell.y + 9.0f, 14.0f, 14.0f},
                      m_muted);
    renderChildren(renderer);
    PaletteDraw::icon(renderer, PaletteDraw::kCloseSvg, {m_close.x + 7.0f, m_close.y + 7.0f, 14.0f, 14.0f}, m_text2);
    renderer.drawLine({m_box.x, m_box.y + TOP_H}, {m_box.right(), m_box.y + TOP_H}, 1.0f, m_divider);

    renderChips(renderer);
    renderer.drawLine({m_box.x, m_list.y}, {m_box.right(), m_list.y}, 1.0f, m_divider);
    renderList(renderer);
    renderer.drawLine({m_detail.x, m_detail.y}, {m_detail.x, m_detail.bottom()}, 1.0f, m_divider);
    renderDetail(renderer);

    renderer.strokeRoundedRect(m_box, RADIUS, 1.0f, m_border);
}

NUIRect UIPluginPalettePanel::popupOverlayBounds() const {
    return m_open ? getBounds() : NUIRect{};
}

void UIPluginPalettePanel::renderChips(NUIRenderer& renderer) {
    for (const auto& c : m_chips) {
        if (Skin::dark()) { // the chosen filter is a key, the others lie in their wells
            if (c.on) Depth::key(renderer, c.rect, buttonRadius(CHIP_H));
            else Depth::bed(renderer, c.rect, buttonRadius(CHIP_H));
            renderer.drawTextCentered(c.label, c.rect, 12.0f, c.on ? m_text : m_text2);
            continue;
        }
        if (c.on) {
            PaletteDraw::chip(renderer, c.rect, c.label, 12.0f, m_accent, m_accentInk, CHIP_H * 0.5f);
            continue;
        }
        renderer.fillRoundedRect(c.rect, buttonRadius(CHIP_H), m_well);
        renderer.strokeRoundedRect(c.rect, buttonRadius(CHIP_H), 1.0f, m_divider);
        renderer.drawTextCentered(c.label, c.rect, 12.0f, m_text2);
    }
    if (!m_makersNote.empty()) {
        const NUIRect noteRow{m_makersNoteAt.x, m_makersNoteAt.y, 400.0f, CHIP_H};
        renderer.drawText(m_makersNote, {noteRow.x, SlotText::slotTextY(renderer, noteRow, 11.5f)}, 11.5f, m_muted);
    }
}

void UIPluginPalettePanel::renderList(NUIRenderer& renderer) {
    m_scroll = DropdownScroll::clampOffset(m_scroll, contentHeight(), m_list.height);
    renderer.setClipRect(m_list);
    for (int i = 0; i < static_cast<int>(m_visible.size()); ++i) {
        const NUIRect row{m_list.x + 6.0f, m_list.y + 4.0f + i * ROW_H - m_scroll, m_list.width - 12.0f, ROW_H};
        if (row.bottom() < m_list.y || row.y > m_list.bottom())
            continue;
        const auto& f = m_families[static_cast<size_t>(m_visible[static_cast<size_t>(i)])];
        const bool hot = i == m_selected || i == m_hovered;
        if (Skin::dark()) {
            const NUIRect plate{row.x, row.y + 1.0f, row.width, row.height - 2.0f};
            if (i == m_selected) Depth::key(renderer, plate, 7.0f);
            else if (hot) renderer.fillRoundedRect(plate, 7.0f, m_row);
        } else if (hot) {
            renderer.fillRoundedRect(row, 6.0f, i == m_selected ? m_raised : m_row);
        }
        const float midY = row.y + row.height * 0.5f;
        PaletteDraw::icon(renderer, pluginKindIconSvg(f.kind), {row.x + 10.0f, midY - 8.0f, 16.0f, 16.0f},
                          Skin::dark() ? (hot ? m_text : m_text2) : NUIColor::fromHex(pluginKindHue(f.kind)));
        float right = row.right() - 10.0f;
        if (!f.maker.empty()) {
            const std::string maker = fit(renderer, f.maker, 120.0f, 11.5f);
            const float w = renderer.measureText(maker, 11.5f).width;
            renderer.drawText(maker, {right - w, SlotText::slotTextY(renderer, row, 11.5f)}, 11.5f, m_muted);
            right -= w + 10.0f;
        }
        if (f.variants.size() > 1) {
            const std::string n = "x" + std::to_string(f.variants.size());
            const float w = PaletteDraw::chipWidth(renderer, n, 10.0f, 5.0f);
            PaletteDraw::chip(renderer, {right - w, midY - 8.0f, w, 16.0f}, n, 10.0f, m_row, m_text2);
            right -= w + 8.0f;
        }
        if (Aestra::Components::isFavoriteFamily(f, m_picks)) {
            PaletteDraw::icon(renderer, Glyphs::kHeart, {right - 12.0f, midY - 6.0f, 12.0f, 12.0f}, m_text2);
            right -= 20.0f;
        }
        const float nameX = row.x + 36.0f;
        renderer.drawText(fit(renderer, f.name, right - nameX, 13.0f),
                          {nameX, SlotText::slotTextY(renderer, row, 13.0f)}, 13.0f, m_text);
    }
    m_scanLink = {};
    if (m_visible.empty()) {
        const char* msg = m_filter.scope == PaletteFilter::Scope::Favorites && m_query.empty()
                              ? "No favorites yet. Star a plugin on the right to keep it here."
                              : "Nothing here. Clear a chip or the search.";
        const float midY = m_list.y + m_list.height * 0.42f;
        renderer.drawTextCentered(msg, {m_list.x, midY - 22.0f, m_list.width, 20.0f}, 13.0f, m_text2);
        // A plugin installed since the last scan is not missing, only unscanned.
        const std::string offer = Aestra::Components::scanOfferText(m_scan);
        const float w = renderer.measureText(offer, 12.5f).width + 20.0f;
        m_scanLink = {m_list.x + (m_list.width - w) * 0.5f, midY + 2.0f, w, 26.0f};
        renderer.drawTextCentered(offer, m_scanLink, 12.5f, m_scan.scanning ? m_muted : m_accent);
    }
    renderer.clearClipRect();
    const auto t = DropdownScroll::thumb(m_scroll, contentHeight(), m_list.height, m_list.height - 8.0f);
    if (t.height > 0.0f) {
        renderer.fillRoundedRect({m_list.right() - 5.0f, m_list.y + 4.0f + t.top, 2.0f, t.height}, 1.0f,
                                 m_muted.withAlpha(0.6f));
    }
}

void UIPluginPalettePanel::renderDetail(NUIRenderer& renderer) {
    m_variantButtons.clear();
    m_insertButton = {};
    m_favoriteButton = {};
    const auto* f = current();
    const float x = m_detail.x + 18.0f, w = m_detail.width - 36.0f;
    float y = m_detail.y + 18.0f;
    if (!f) {
        const NUIRect tile{x, y, w, 84.0f};
        if (Skin::dark()) Depth::bed(renderer, tile, 8.0f);
        else renderer.fillRoundedRect(tile, 8.0f, m_well);
        PaletteDraw::icon(renderer, PaletteDraw::kSearchSvg, {tile.x + w * 0.5f - 14.0f, tile.y + 28.0f, 28.0f, 28.0f},
                          m_muted);
        renderer.drawText("Pick a plugin to see its variants.", {x, tile.bottom() + 14.0f}, 12.5f, m_muted);
        return;
    }
    const NUIColor hue = Skin::dark() ? m_text : NUIColor::fromHex(pluginKindHue(f->kind)); // colour is the music's in the new look
    const NUIRect tile{x, y, w, 84.0f};
    if (Skin::dark()) Depth::bed(renderer, tile, 8.0f);
    else renderer.fillRoundedRect(tile, 8.0f, hue.withAlpha(0.10f));
    PaletteDraw::icon(renderer, pluginKindIconSvg(f->kind), {tile.x + w * 0.5f - 18.0f, tile.y + 24.0f, 36.0f, 36.0f},
                      hue);
    y = tile.bottom() + 16.0f;
    renderer.drawText(fit(renderer, f->name, w, 17.0f), {x, y}, 17.0f, m_text);
    y += 26.0f;
    const std::string by =
        (f->maker.empty() ? std::string() : f->maker + " · ") + Aestra::Components::pluginKindLabel(f->kind);
    renderer.drawText(fit(renderer, by, w, 12.5f), {x, y}, 12.5f, m_text2);
    y += 28.0f;

    if (f->variants.size() > 1) {
        renderer.drawText(Skin::label("VARIANT"), {x, y}, 10.5f, m_muted);
        y += 18.0f;
        float vx = x;
        for (const auto& v : f->variants) {
            const float bw = PaletteDraw::chipWidth(renderer, v.label, 12.0f, 8.0f);
            if (vx + bw > x + w) {
                vx = x;
                y += 30.0f;
            }
            const NUIRect r{vx, y, bw, 24.0f};
            const bool on = v.label == m_variant;
            if (Skin::dark() && on) Depth::key(renderer, r, 6.0f);
            else if (Skin::dark()) Depth::bed(renderer, r, 6.0f);
            else renderer.fillRoundedRect(r, 6.0f, m_row);
            if (on && !Skin::dark())
                renderer.strokeRoundedRect(r, 6.0f, 1.0f, m_accent);
            renderer.drawTextCentered(v.label, r, 12.0f, on ? m_text : m_text2);
            m_variantButtons.emplace_back(r, v.label);
            vx += bw + 6.0f;
        }
        y += 36.0f;
    }
    float fx = x;
    for (const auto& fmt : f->formats) {
        const std::string label = formatLabel(fmt);
        const float bw = PaletteDraw::chipWidth(renderer, label, 10.5f, 6.0f);
        const NUIRect r{fx, y, bw, 18.0f};
        renderer.strokeRoundedRect(r, 4.0f, 1.0f, fmt == "Internal" ? m_selEdge : m_divider);
        renderer.drawTextCentered(label, r, 10.5f, fmt == "Internal" ? m_accent : m_muted);
        fx += bw + 6.0f;
    }

    // The action, at the foot: insert where the finder was opened, and the star.
    const float by2 = m_detail.bottom() - 18.0f - 34.0f;
    m_favoriteButton = {x + w - 34.0f, by2, 34.0f, 34.0f};
    m_insertButton = {x, by2, w - 42.0f, 34.0f};
    if (Skin::dark()) Depth::lightKey(renderer, m_insertButton, buttonRadius(m_insertButton.height));
    else renderer.fillRoundedRect(m_insertButton, buttonRadius(m_insertButton.height), m_accent);
    const std::string label = m_target.label.empty() ? "Insert" : m_target.label;
    renderer.drawTextCentered(fit(renderer, label, m_insertButton.width - 16.0f, 13.0f), m_insertButton, 13.0f,
                              m_accentInk);
    const bool fav = Aestra::Components::isFavoriteFamily(*f, m_picks);
    if (Skin::dark()) Depth::key(renderer, m_favoriteButton, buttonRadius(m_favoriteButton.height));
    else renderer.fillRoundedRect(m_favoriteButton, buttonRadius(m_favoriteButton.height), m_raised);
    PaletteDraw::icon(renderer, fav ? Glyphs::kHeart : Glyphs::kHeartLine,
                      {m_favoriteButton.x + 10.0f, m_favoriteButton.y + 10.0f, 14.0f, 14.0f}, fav ? m_text : m_muted);
}

// ---------------------------------------------------------------- input

bool UIPluginPalettePanel::onMouseEvent(const NUIMouseEvent& event) {
    if (!m_open)
        return false;
    const NUIPoint p = event.position;

    if (event.pressed && !m_box.contains(p)) { // the scrim: a click outside closes
        close();
        return true;
    }
    if (event.wheelDelta != 0.0f && m_list.contains(p)) {
        m_scroll =
            DropdownScroll::applyWheel(m_scroll, event.wheelDelta, kWheelNotchPx, contentHeight(), m_list.height);
        m_hovered = rowAt(p);
        repaint();
        return true;
    }
    const int row = rowAt(p);
    if (row != m_hovered) {
        m_hovered = row;
        repaint();
    }
    if (m_searchInput->getBounds().contains(p) && m_searchInput->onMouseEvent(event))
        return true;
    if (!event.pressed || event.button != NUIMouseButton::Left)
        return true; // modal: nothing reaches below

    if (m_close.contains(p)) {
        close();
        return true;
    }
    if (m_scanLink.contains(p)) {
        requestScan();
        return true;
    }
    for (const auto& c : m_chips) {
        if (!c.rect.contains(p))
            continue;
        PaletteFilter f = m_filter;
        switch (c.kind) {
        case Chip::Kind::Scope: {
            const auto scope = static_cast<PaletteFilter::Scope>(c.value);
            f.scope = f.scope == scope ? PaletteFilter::Scope::All : scope;
            break;
        }
        case Chip::Kind::PluginKind:
            if (f.kind && *f.kind == static_cast<PluginKind>(c.value))
                f.kind.reset();
            else
                f.kind = static_cast<PluginKind>(c.value);
            break;
        case Chip::Kind::Maker:
            f.maker = f.maker == c.maker ? std::string() : c.maker;
            break;
        }
        setFilter(std::move(f));
        return true;
    }
    for (const auto& [r, label] : m_variantButtons) {
        if (r.contains(p)) {
            selectVariant(label);
            return true;
        }
    }
    if (m_insertButton.contains(p)) {
        insertSelected();
        return true;
    }
    if (m_favoriteButton.contains(p)) {
        toggleFavoriteSelected();
        return true;
    }
    if (row >= 0) {
        // Paired here as well as trusting the platform flag (house pattern, NUIDoubleClick.h), and only on the
        // same row: a fast click on two rows is two selections.
        const bool twice = (m_doubleClick.registerPress() || event.doubleClick) && row == m_lastPressedRow;
        m_lastPressedRow = row;
        if (twice && row == m_selected) {
            insertSelected();
            return true;
        }
        if (row != m_selected) {
            m_selected = row;
            if (const auto* f = current())
                m_variant = f->variants[f->defaultVariant].label;
        }
        repaint();
    }
    return true;
}

bool UIPluginPalettePanel::onKeyEvent(const NUIKeyEvent& event) {
    if (!m_open)
        return false;
    if (event.pressed && event.keyCode == NUIKeyCode::Escape) {
        close();
        return true;
    }
    m_searchInput->onKeyEvent(event);
    return true; // modal: no key reaches the mixer underneath
}

} // namespace AestraUI

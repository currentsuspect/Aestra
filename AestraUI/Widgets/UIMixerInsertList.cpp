// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "UIMixerInsertList.h"
#include "DrawnMarks.h"
#include "../Graphics/NUIDepth.h"
#include "SlotText.h"

#include "NUIRenderer.h"
#include "NUIThemeSystem.h"

#include <algorithm>
#include <cmath>

namespace AestraUI {

namespace {
constexpr float kFont = 10.0f;
constexpr float kRadius = 5.0f;
constexpr float kDotSize = 6.0f;
} // namespace

float UIMixerInsertList::heightForRows(int rowCount) {
    const int rows = std::clamp(rowCount, 1, kMaxRows);
    return rows * kRowH + kPad * 2.0f;
}

int UIMixerInsertList::visibleRowCapacity() const {
    return std::max(1, static_cast<int>(std::floor((getBounds().height - kPad * 2.0f) / kRowH)));
}

NUIRect UIMixerInsertList::drawnRowsBounds() const {
    const NUIRect b = getBounds();
    // The rows onRender draws: one invitation row for an empty chain; otherwise the inserts that fit, plus "+N more"
    // when they do not. With room for only one row, the count rides inside that row ("+9" at its right): a second
    // row under it fell outside the list, onto the strip's pan control (QA, 19 Dec 2026).
    const int count = static_cast<int>(m_rows.size());
    const int capacity = visibleRowCapacity();
    const bool overflow = count > capacity;
    const bool inlineCount = overflow && capacity < 2;
    const int shown = overflow ? std::max(1, capacity - 1) : count;
    const int drawn = m_rows.empty() ? 1 : shown + (overflow && !inlineCount ? 1 : 0);
    return {b.x, b.y + kPad, b.width, (drawn - 1) * kRowH + kChipH};
}

NUIRect UIMixerInsertList::addRect() const {
    const NUIRect b = getBounds();
    const int count = static_cast<int>(m_rows.size());
    if (count >= visibleRowCapacity())
        return {}; // full (or overflowing): adding is through the inspector
    // "+ insert" and a few px around it, centred in the first free row. Before the first paint, the words' usual width.
    constexpr float kAround = 6.0f;
    const float w = std::min(b.width, (m_inviteW > 0.0f ? m_inviteW : 40.0f) + kAround * 2.0f);
    return {b.x + (b.width - w) * 0.5f, b.y + kPad + count * kRowH, w, kChipH};
}

bool UIMixerInsertList::hits(const NUIPoint& p) const {
    if (!m_rows.empty() && drawnRowsBounds().contains(p))
        return true;
    const NUIRect add = addRect();
    return !add.isEmpty() && add.contains(p);
}

void UIMixerInsertList::setRows(std::vector<Row> rows) {
    const bool same = rows.size() == m_rows.size() &&
                      std::equal(rows.begin(), rows.end(), m_rows.begin(), [](const Row& a, const Row& b) {
                          return a.name == b.name && a.bypassed == b.bypassed && a.slot == b.slot && a.stopped == b.stopped;
                      });
    if (same)
        return;
    m_rows = std::move(rows);
    if (m_rows.empty())
        NUIComponent::hideRemoteTooltip(this);
    repaint();
    if (onInvalidateRequested)
        onInvalidateRequested();
}

void UIMixerInsertList::setStatusText(std::string text) {
    if (text == m_status)
        return;
    m_status = std::move(text);
    repaint();
    if (onInvalidateRequested)
        onInvalidateRequested();
}

void UIMixerInsertList::onRender(NUIRenderer& renderer) {
    const auto b = getBounds();
    if (b.isEmpty())
        return;
    auto& theme = NUIThemeManager::getInstance();
    const NUIRect r{std::floor(b.x) + 0.5f, std::floor(b.y) + 0.5f, std::max(1.0f, std::floor(b.width) - 1.0f),
                    std::max(1.0f, std::floor(b.height) - 1.0f)};
    const NUIColor textPrimary = theme.getColor("textPrimary");
    const NUIColor textSecondary = theme.getColor("textSecondary");
    const NUIColor accent = theme.getColor(Skin::dark() ? "success" : "selected"); // in the new look "selected" is a grey, and a working insert read as off
    const NUIColor accentText = theme.getColor("accentText");

    // Design Spec, Mixer (board p-mixer2, locked): an insert is a flat 20px chip, surfaceTertiary, radius 5, with a 6px
    // primary dot and the name in 10px. An empty chain is one quiet "+ insert" row in textMuted, no fill.
    if (m_rows.empty()) {
        const NUIRect row{r.x, r.y, r.width, kChipH};
        const char* invite = renderer.measureText("+ insert", kFont).width <= row.width - 10.0f ? "+ insert" : "+";
        // Centred in its 20px row by the renderer's own metrics, on the baseline a filled chip's name uses.
        const float w = renderer.measureText(invite, kFont).width;
        m_inviteW = w;
        if (Skin::dark()) Depth::bed(renderer, row, kRadius);
        if (m_hoverAdd)
            renderer.fillRoundedRect(addRect(), kRadius, theme.getColor("hover")); // only the part that answers
        if (Skin::dark()) Marks::centredLabel(renderer, invite, row, kFont, m_hoverAdd ? textPrimary : theme.getColor("textMuted"));
        else renderer.drawText(invite, {std::round(row.x + (row.width - w) * 0.5f), SlotText::slotTextY(renderer, row, kFont)},
                          kFont, m_hoverAdd ? textPrimary : theme.getColor("textMuted"));
        return;
    }

    const int capacity = visibleRowCapacity();
    const bool overflow = static_cast<int>(m_rows.size()) > capacity;
    const bool inlineCount = overflow && capacity < 2; // one row of room: "+N" inside it, never a row below the list
    const int shown = overflow ? std::max(1, capacity - 1) : static_cast<int>(m_rows.size());

    float y = r.y + kPad;
    for (int i = 0; i < shown; ++i) {
        const Row& row = m_rows[static_cast<size_t>(i)];
        const float alpha = row.bypassed ? 0.38f : 1.0f;
        const NUIRect chip{r.x, y, r.width, kChipH};
        if (Skin::dark()) Depth::key(renderer, chip, kRadius, m_hovered);
        else renderer.fillRoundedRect(chip, kRadius, theme.getColor(m_hovered ? "surfaceRaised" : "surfaceTertiary"));
        // A dot per insert: lit when it is processing, dim when bypassed.
        const NUIRect dot{chip.x + 5.0f, chip.y + (kChipH - kDotSize) * 0.5f, kDotSize, kDotSize};
        const NUIColor amber = theme.getColor("warning");
        renderer.fillRoundedRect(dot, kDotSize * 0.5f, row.stopped ? amber : row.bypassed ? textSecondary.withAlpha(0.35f) : accent);

        const float textX = dot.right() + 4.0f;
        float rightInset = 5.0f;
        std::string status;
        if (i == 0 && !m_status.empty()) {
            status = m_status;
            rightInset += renderer.measureText(status, 8.5f).width + 4.0f;
        }
        std::string more;
        if (inlineCount && i == shown - 1) {
            more = "+" + std::to_string(static_cast<int>(m_rows.size()) - shown);
            rightInset += renderer.measureText(more, kFont).width + 4.0f;
        }
        const float avail = std::max(1.0f, chip.right() - textX - rightInset);
        std::string name = row.name;
        bool cut = false;
        while (name.size() > 1 && renderer.measureText(name, kFont).width > avail) {
            // Drop exactly one whole UTF-8 character (accents, CJK and emoji are multi-byte).
            size_t at = name.size() - 1;
            while (at > 0 && (static_cast<unsigned char>(name[at]) & 0xC0) == 0x80) --at;
            name.resize(at);
            cut = true;
        }
        if (cut)
            name += "\xE2\x80\xA6";
        const float textY = SlotText::slotTextY(renderer, chip, kFont);
        renderer.drawText(name, {textX, textY}, kFont, row.stopped ? amber : textPrimary.withAlpha(alpha));
        if (row.bypassed) {
            const float w = std::min(avail, renderer.measureText(name, kFont).width);
            renderer.fillRect(NUIRect{textX, y + kChipH * 0.5f, w, 1.0f}, textSecondary.withAlpha(0.45f));
        }
        if (!status.empty()) {
            renderer.drawText(status, {chip.right() - rightInset + 4.0f, SlotText::slotTextY(renderer, chip, 8.5f)}, 8.5f,
                              accentText);
        }
        if (!more.empty()) {
            const float mw = renderer.measureText(more, kFont).width;
            renderer.drawText(more, {chip.right() - 5.0f - mw, SlotText::slotTextY(renderer, chip, kFont)}, kFont,
                              theme.getColor("textMuted"));
        }
        y += kRowH;
    }
    if (overflow && !inlineCount) {
        const int hidden = static_cast<int>(m_rows.size()) - shown;
        renderer.drawText("+" + std::to_string(hidden) + " more",
                          {r.x + 5.0f, SlotText::slotTextY(renderer, NUIRect{r.x, y, r.width, kChipH}, kFont)}, kFont,
                          theme.getColor("textMuted"));
        return;
    }
    // The next free row says "+ insert", so adding is always in the same place: under the last insert.
    if (shown < capacity) {
        const NUIRect row{r.x, y, r.width, kChipH};
        m_inviteW = renderer.measureText("+ insert", kFont).width;
        if (Skin::dark()) Depth::bed(renderer, row, kRadius);
        if (m_hoverAdd)
            renderer.fillRoundedRect(addRect(), kRadius, theme.getColor("hover"));
        if (Skin::dark()) Marks::centredLabel(renderer, "+ insert", row, kFont, m_hoverAdd ? textPrimary : theme.getColor("textMuted"));
        else renderer.drawText("+ insert", {std::round(row.x + (row.width - m_inviteW) * 0.5f), SlotText::slotTextY(renderer, row, kFont)},
                          kFont, m_hoverAdd ? textPrimary : theme.getColor("textMuted"));
    }
}

bool UIMixerInsertList::onMouseEvent(const NUIMouseEvent& event) {
    if (!isVisible() || !isEnabled())
        return false;
    const auto b = getBounds();
    const bool inside = hits(event.position);
    if (event.button == NUIMouseButton::None) {
        const bool onAdd = !addRect().isEmpty() && addRect().contains(event.position);
        const bool onRows = inside && !onAdd;
        if (onRows != m_hovered || onAdd != m_hoverAdd) {
            const bool wasAdd = m_hoverAdd;
            m_hovered = onRows;
            m_hoverAdd = onAdd;
            if (m_hoverAdd && !wasAdd)
                NUIComponent::showRemoteTooltip("Add insert", {addRect().center().x, addRect().bottom() + 8.0f}, this);
            else if (!m_hoverAdd)
                NUIComponent::hideRemoteTooltip(this);
            repaint();
        }
        return false;
    }
    if (event.pressed && event.button == NUIMouseButton::Left && inside) {
        m_pressed = true;
        return true;
    }
    if (event.released && event.button == NUIMouseButton::Left) {
        const bool fire = m_pressed && inside;
        m_pressed = false;
        if (!fire)
            return false;
        // A drawn insert row opens that insert; "+ insert" (and "+N more") adds or shows the chain.
        const int row = static_cast<int>(std::floor((event.position.y - b.y - kPad) / kRowH));
        const int capacity = visibleRowCapacity();
        const bool overflow = static_cast<int>(m_rows.size()) > capacity;
        const int shown = overflow ? std::max(1, capacity - 1) : static_cast<int>(m_rows.size());
        if (row >= 0 && row < shown && onRowClicked)
            onRowClicked(m_rows[static_cast<size_t>(row)].slot >= 0 ? m_rows[static_cast<size_t>(row)].slot : row);
        else if (onClicked)
            onClicked();
        return true;
    }
    return false;
}

} // namespace AestraUI

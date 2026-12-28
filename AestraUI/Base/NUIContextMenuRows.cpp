// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The menu system's rows (owner-approved 12 Dec 2026, canvas CE4TaD83 #artboard-Menus): each kind of row's height,
// the fixed label line, group names, choice rows and shortcut keycaps. NUIContextMenu.cpp keeps the menu itself; this
// file keeps what a row looks like, so neither grows past the file-size cap.
#include "NUIContextMenu.h"
#include "NUIRenderer.h"
#include "NUISegmentedControl.h"
#include "NUIThemeSystem.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <vector>

namespace AestraUI {

namespace {
constexpr float kRuleHeight = 9.0f;         // the one line, before the risky action (rule 7)
constexpr float kHeaderHeight = 24.0f;      // a group's name, with air above it (rule 1)
constexpr float kFirstHeaderHeight = 18.0f; // the first group's name sits closer to the card's edge
constexpr float kChoiceHeight = 34.0f;      // a row of chips (rule 2)
constexpr float kChoiceTrackHeight = 24.0f;

std::vector<std::string> shortcutKeys(const std::string& shortcut) {
    std::vector<std::string> keys;
    std::string key;
    for (char c : shortcut) {
        if (c == '+' && !key.empty()) {
            keys.push_back(key);
            key.clear();
        } else {
            key += c;
        }
    }
    if (!key.empty()) keys.push_back(key);
    return keys;
}
} // namespace

float NUIContextMenu::rowHeight(int index) const
{
    const auto item = getItem(index);
    if (!item || !item->isVisible()) return 0.0f;
    switch (item->getType()) {
    case NUIContextMenuItem::Type::Separator:
        return kRuleHeight;
    case NUIContextMenuItem::Type::Choice:
        return kChoiceHeight;
    case NUIContextMenuItem::Type::Header:
        for (int i = 0; i < index; ++i)
            if (const auto before = getItem(i); before && before->isVisible()) return kHeaderHeight;
        return kFirstHeaderHeight;
    default:
        return itemHeight_;
    }
}

float NUIContextMenu::labelX(const NUIRect& row) const
{
    return row.x + itemPadding_ + 4.0f + iconSize_ + itemPadding_ * 0.5f; // rule 3: past the fixed state gutter
}

// A chip is as wide as the widest step needs, so a row's chips are even (as the segmented switch's are).
float NUIContextMenu::choiceWidth(NUIRenderer* renderer, const std::shared_ptr<NUIContextMenuItem>& item) const
{
    if (!item || item->getChoices().empty()) return 0.0f;
    const float fs = NUIThemeManager::getInstance().getCurrentTheme().fontSizeS;
    float widest = 0.0f;
    for (const auto& c : item->getChoices())
        widest = std::max(widest, renderer ? renderer->measureText(c, fs).width : c.size() * fs * 0.62f);
    const float chip = std::max(26.0f, std::ceil(widest) + 16.0f);
    return chip * static_cast<float>(item->getChoices().size()) + 6.0f;
}

NUIRect NUIContextMenu::choiceTrack(int index) const
{
    const auto item = getItem(index);
    const NUIRect row = getItemRect(index);
    const float w = choiceWidth(nullptr, item);
    return NUIRect(row.right() - 6.0f - w, row.y + (row.height - kChoiceTrackHeight) * 0.5f, w, kChoiceTrackHeight);
}

int NUIContextMenu::choiceAt(int index, float x) const
{
    const auto item = getItem(index);
    if (!item || item->getChoices().empty()) return -1;
    const NUIRect track = choiceTrack(index);
    if (x < track.x + 3.0f || x >= track.right() - 3.0f) return -1;
    const float chip = (track.width - 6.0f) / static_cast<float>(item->getChoices().size());
    return std::clamp(static_cast<int>((x - track.x - 3.0f) / chip), 0, static_cast<int>(item->getChoices().size()) - 1);
}

float NUIContextMenu::shortcutWidth(NUIRenderer& renderer, const std::string& shortcut) const
{
    const float fs = NUIThemeManager::getInstance().getCurrentTheme().fontSizeXS;
    float w = 0.0f;
    for (const auto& key : shortcutKeys(shortcut)) w += renderer.measureText(key, fs).width + 8.0f + 2.0f;
    return std::max(0.0f, w - 2.0f);
}

// Rule 4: a shortcut is its keys, each on its own small cap, against the row's right edge.
float NUIContextMenu::noteWidth(NUIRenderer& renderer, const std::string& note) const
{
    return std::ceil(renderer.measureText(note, NUIThemeManager::getInstance().getCurrentTheme().fontSizeXS).width);
}

void NUIContextMenu::drawNote(NUIRenderer& renderer, const std::string& note, const NUIRect& row, const NUIColor& ink)
{
    const float fs = NUIThemeManager::getInstance().getCurrentTheme().fontSizeXS;
    const float x = std::round(row.right() - itemPadding_ - noteWidth(renderer, note));
    renderer.drawText(note, NUIPoint(x, std::round(renderer.calculateTextY(row, fs))), fs, ink);
}

void NUIContextMenu::drawShortcut(NUIRenderer& renderer, const std::string& shortcut, const NUIRect& row,
                                  const NUIColor& ink)
{
    auto& tm = NUIThemeManager::getInstance();
    const float fs = tm.getCurrentTheme().fontSizeXS;
    const auto keys = shortcutKeys(shortcut);
    float x = row.right() - itemPadding_;
    for (auto it = keys.rbegin(); it != keys.rend(); ++it) {
        const float w = std::ceil(renderer.measureText(*it, fs).width) + 8.0f;
        const NUIRect cap(std::round(x - w), std::round(row.y + (row.height - 16.0f) * 0.5f), w, 16.0f);
        renderer.fillRoundedRect(cap, 3.0f, tm.getColor("backgroundPrimary"));
        renderer.drawTextCentered(*it, cap, fs, ink);
        x -= w + 2.0f;
    }
}

std::string NUIContextMenu::headerCaps(std::string text)
{
    for (auto& c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}

void NUIContextMenu::drawHeader(NUIRenderer& renderer, const std::shared_ptr<NUIContextMenuItem>& item, int index)
{
    const NUIRect row = getItemRect(index);
    const std::string caps = headerCaps(item->getText());
    auto& tm = NUIThemeManager::getInstance();
    const float fs = tm.getCurrentTheme().fontSizeXS;
    const NUIRect line(row.x, row.bottom() - 16.0f, row.width, 14.0f); // the name sits on the rows it names
    renderer.drawText(caps, NUIPoint(labelX(row), std::round(renderer.calculateTextY(line, fs))), fs,
                      tm.getColor("textMuted"));
}

void NUIContextMenu::drawChoice(NUIRenderer& renderer, const std::shared_ptr<NUIContextMenuItem>& item, int index)
{
    const NUIRect row = getItemRect(index);
    auto& tm = NUIThemeManager::getInstance();
    const auto& props = tm.getCurrentTheme();
    const bool hot = index == hoveredItemIndex_ && item->isEnabled();
    const float fs = props.fontSizeM;
    renderer.drawText(item->getText(), NUIPoint(labelX(row), std::round(renderer.calculateTextY(row, fs))), fs,
                      !item->isEnabled() ? props.textDisabled : hot ? props.textPrimary : props.textSecondary);
    const int chosen = item->getChosen();
    const size_t lit = chosen >= 0 ? static_cast<size_t>(chosen) : static_cast<size_t>(-1); // none lit until chosen
    NUISegmentedControl::paintPill(renderer, choiceTrack(index), item->getChoices(),
                                   static_cast<float>(std::max(0, chosen)), lit, hot ? hoveredChoice_ : -1,
                                   item->isEnabled());
}


// Scrolling a list of your own things (menu rule 6: only those scroll), by whole rows.
float NUIContextMenu::maximumScrollOffset() const
{
    if (!scrollable_) return 0.0f;
    return std::max(0.0f, calculateContentHeight() - getBounds().height);
}

void NUIContextMenu::clampScrollOffset()
{
    scrollOffset_ = std::clamp(scrollOffset_, 0.0f, maximumScrollOffset());
}

void NUIContextMenu::ensureItemVisible(int index)
{
    if (!scrollable_ || index < 0 || index >= getItemCount()) return;
    const NUIRect itemRect = getItemRect(index);
    const NUIRect bounds = getBounds();
    if (itemRect.y < bounds.y) {
        scrollOffset_ -= bounds.y - itemRect.y;
    } else if (itemRect.bottom() > bounds.bottom()) {
        scrollOffset_ += itemRect.bottom() - bounds.bottom();
    }
    clampScrollOffset();
}

} // namespace AestraUI

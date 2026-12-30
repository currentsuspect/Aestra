// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "../Core/NUISkin.h"
#include "UIMixerHeader.h"

#include "NUIThemeSystem.h"
#include "NUIRenderer.h"

#include <algorithm>
#include <cmath>

namespace AestraUI {

namespace {
    constexpr float CHIP_W = 4.0f;
    constexpr float PAD_X = 6.0f;
}

UIMixerHeader::UIMixerHeader()
{
    cacheThemeColors();
}

void UIMixerHeader::cacheThemeColors()
{
    auto& theme = NUIThemeManager::getInstance();
    m_text = theme.getColor("textPrimary");
    m_textSecondary = theme.getColor("textSecondary");
    m_selectedText = theme.getColor(Skin::dark() ? "textPrimary" : "textOnPrimary"); // the new look selects with a lighter card; // on the solid name plate (owner, 22 Dec 2026)
}

NUIColor UIMixerHeader::colorFromARGB(uint32_t argb)
{
    const float a = ((argb >> 24) & 0xFF) / 255.0f;
    const float r = ((argb >> 16) & 0xFF) / 255.0f;
    const float g = ((argb >> 8) & 0xFF) / 255.0f;
    const float b = (argb & 0xFF) / 255.0f;
    return {r, g, b, a};
}

void UIMixerHeader::setTrackName(std::string name)
{
    if (m_name == name) return;
    m_name = std::move(name);
    repaint();
}

void UIMixerHeader::setRouteName(std::string route)
{
    if (m_route == route) return;
    m_route = std::move(route);
    repaint();
}

void UIMixerHeader::setTrackColor(uint32_t argb)
{
    if (m_trackColorArgb == argb) return;
    m_trackColorArgb = argb;
    repaint();
}

void UIMixerHeader::setTrackColorIndex(int index)
{
    if (m_colorIndex == index) return;
    m_colorIndex = index;
    setTrackColor(paletteIndexToARGB(index));
}

void UIMixerHeader::setSelected(bool selected)
{
    if (m_selected == selected) return;
    m_selected = selected;
    repaint();
}

void UIMixerHeader::setMuted(bool muted)
{
    if (m_muted == muted) return;
    m_muted = muted;
    repaint();
}

void UIMixerHeader::setIsMaster(bool isMaster)
{
    if (m_isMaster == isMaster) return;
    m_isMaster = isMaster;
    repaint();
}

namespace {
// A name that does not fit ends in an ellipsis instead of running into its neighbours (Narrow strips are 44 px).
std::string fitText(NUIRenderer& renderer, const std::string& text, float fontSize, float maxWidth)
{
    if (text.empty() || renderer.measureText(text, fontSize).width <= maxWidth) return text;
    std::string cut = text;
    while (cut.size() > 1 && renderer.measureText(cut + "\xE2\x80\xA6", fontSize).width > maxWidth) {
        cut.pop_back();
        while (!cut.empty() && (static_cast<unsigned char>(cut.back()) & 0xC0) == 0x80) cut.pop_back(); // keep UTF-8 whole
    }
    return cut + "\xE2\x80\xA6";
}
} // namespace

void UIMixerHeader::onRender(NUIRenderer& renderer)
{
    auto bounds = getBounds();
    
    // Safety check for invalid bounds
    if (bounds.width <= 0 || bounds.height <= 0) return;

    m_tagRect = {};
    // The selected strip's name plate is the solid highlight every list uses; the strip draws it edge to edge.

    // Design Spec, Mixer (board p-mixer2, locked): no plate. The name is textPrimary, centred, on the strip's Wash
    // (the track's colour fading down from the top); the tag under it is muted.
    const NUIColor ink = m_selected ? m_selectedText : m_text;
    const NUIColor routeInk = m_selected && !Skin::dark() ? m_selectedText.withAlpha(0.85f) : NUIThemeManager::getInstance().getColor("textMuted");

    NUIRect textRect{
        bounds.x + (m_compact ? 1.0f : PAD_X),
        bounds.y + 2.0f,
        bounds.width - ((m_compact ? 1.0f : PAD_X) * 2),
        bounds.height - 4.0f
    };

    const float nameFont = 12.0f;
    const float routeFont = 8.5f;

    if (m_isMaster) {
        // Width and placement already identify the master strip. Avoid a
        // redundant MAIN BUS / MASTER / Output text stack.
        constexpr float MASTER_NAME_H = 15.0f;
        constexpr float MASTER_ROUTE_H = 10.0f;
        constexpr float STACK_GAP = 1.0f;
        const float stackH = MASTER_NAME_H +
                             (m_route.empty() ? 0.0f : STACK_GAP + MASTER_ROUTE_H);
        const float stackY = textRect.y + std::max(0.0f, (textRect.height - stackH) * 0.5f);
        renderer.drawTextCentered(Skin::label(m_name),
                                  {textRect.x, stackY, textRect.width, MASTER_NAME_H},
                                  nameFont,
                                  ink);
        if (!m_route.empty()) {
            NUIRect routeRect{textRect.x,
                              stackY + MASTER_NAME_H + STACK_GAP,
                              textRect.width, MASTER_ROUTE_H};
            renderer.drawTextCentered(m_route, routeRect, routeFont, routeInk);
        }
        return;
    }

    if (m_compact) {
        // Narrow strip (44 px): a short name in a small face, split over two lines when it has a space, each
        // line cut with an ellipsis only as a last resort. "Channel 12" reads "Ch 12".
        std::string name = m_name;
        if (name.rfind("Channel ", 0) == 0) name = "Ch " + name.substr(8);
        constexpr float font = 9.0f;
        std::string first = name, second;
        if (renderer.measureText(first, font).width > textRect.width) {
            const size_t split = name.find_last_of(' ');
            if (split != std::string::npos && split > 0) {
                first = name.substr(0, split);
                second = name.substr(split + 1);
            }
        }
        const float lineH = 11.0f;
        const float tagH = (second.empty() && !m_route.empty()) ? 9.0f : 0.0f;
        const float stack = lineH * (second.empty() ? 1.0f : 2.0f) + tagH;
        float y = textRect.y + std::max(0.0f, (textRect.height - stack) * 0.5f);
        renderer.drawTextCentered(fitText(renderer, first, font, textRect.width), {textRect.x, y, textRect.width, lineH}, font, ink);
        y += lineH;
        if (!second.empty()) {
            renderer.drawTextCentered(fitText(renderer, second, font, textRect.width), {textRect.x, y, textRect.width, lineH}, font, ink);
        } else if (!m_route.empty()) {
            m_tagRect = {textRect.x, y, textRect.width, 9.0f};
            renderer.drawTextCentered(fitText(renderer, m_route, 8.0f, textRect.width), m_tagRect, 8.0f, routeInk);
        }
        return;
    }

    constexpr float TRACK_NAME_H = 13.0f;
    constexpr float TRACK_ROUTE_H = 9.0f;
    constexpr float TRACK_GAP = 1.5f;
    const float stackH = m_route.empty()
        ? TRACK_NAME_H
        : (TRACK_NAME_H + TRACK_GAP + TRACK_ROUTE_H);
    const float stackY = textRect.y + std::max(0.0f, (textRect.height - stackH) * 0.5f) - 0.5f;

    NUIRect nameRect{textRect.x, stackY, textRect.width, TRACK_NAME_H};
    const std::string shown = fitText(renderer, m_name, nameFont, nameRect.width);
    // 700 weight: the renderer has one weight, so the name is struck twice, half a pixel apart. Both strikes share one
    // snapped origin: drawTextCentered() rounds x, so centring each on its own moved the second by 0 or 1 px and
    // neighbouring strips came out thin or smeared depending on the name's width.
    const NUIPoint at{std::round(nameRect.x + (nameRect.width - renderer.measureText(shown, nameFont).width) * 0.5f),
                      std::round(renderer.calculateTextY(nameRect, nameFont))};
    renderer.drawText(shown, at, nameFont, ink);
    if (!Skin::dark()) renderer.drawText(shown, {at.x + 0.5f, at.y}, nameFont, ink); // the new look's names are not bold

    if (!m_route.empty()) {
        NUIRect routeRect{textRect.x, stackY + TRACK_NAME_H + TRACK_GAP, textRect.width, TRACK_ROUTE_H};
        m_tagRect = routeRect;
        renderer.drawTextCentered(m_route, routeRect, routeFont, routeInk);
    }
}

bool UIMixerHeader::onMouseEvent(const NUIMouseEvent& event)
{
    if (!isVisible() || !isEnabled()) return false;
    if (!getBounds().contains(event.position)) return false;

    if (event.pressed && event.button == NUIMouseButton::Left && onTagClicked && m_tagRect.contains(event.position)) {
        onTagClicked();
        return true;
    }
    if (event.pressed && event.button == NUIMouseButton::Left && m_doubleClick.press(event.position, event.doubleClick) &&
        !m_isMaster && onRenameRequested) {
        onRenameRequested();
        return true;
    }

    if (event.pressed && event.button == NUIMouseButton::Right) {
        showMenu(event.position);
        return true;
    }

    return false;
}

void UIMixerHeader::showMenu(const NUIPoint& at)
{
    if (!m_colorMenu) {
        m_colorMenu = std::make_shared<NUIContextMenu>();
        m_colorMenu->setCloseOnSelection(true);
    }
    m_colorMenu->clear();
    if (!m_isMaster && onRenameRequested) {
        m_colorMenu->addItem("Rename", [this]() { if (onRenameRequested) onRenameRequested(); });
        m_colorMenu->addSeparator();
    }

    for (int k = 0; k < ASSIGNABLE_COUNT; ++k) {
        const int i = ASSIGNABLE_ORDER[k]; // the legacy violet slots are not offered
        const bool selected = (i == m_colorIndex);
        m_colorMenu->addRadioItem(PALETTE_NAMES[i], "color", selected, [this, i]() {
            m_colorIndex = i;
            m_trackColorArgb = paletteIndexToARGB(i);
            repaint();
            if (onColorChanged) onColorChanged(i);
        });
    }

    if (!m_isMaster && onDeleteRequested) {
        m_colorMenu->addSeparator();
        auto remove = std::make_shared<NUIContextMenuItem>("Delete channel");
        remove->setDestructive(true);
        remove->setOnClick([this]() { if (onDeleteRequested) onDeleteRequested(); });
        m_colorMenu->addItem(remove);
    }

    NUIComponent* root = this;
    while (root->getParent()) root = root->getParent();
    root->addChild(m_colorMenu);
    m_colorMenu->showAt(at);
    root->repaint();
}

} // namespace AestraUI

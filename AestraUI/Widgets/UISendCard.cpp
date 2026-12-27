// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "UISendCard.h"

#include "../Graphics/NUIDepth.h"
#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "SlotText.h"
#include "UIMixerSendList.h"

#include <cmath>
#include <vector>

namespace AestraUI {

namespace {
constexpr float kPadX = 8.0f, kPadY = 8.0f, kRow = 24.0f, kGap = 6.0f;
constexpr float kLabelW = 46.0f; // the level bar's own label column (UIParamBar)
constexpr float kFont = 10.0f;
} // namespace

float UISendCard::heightFor(bool sidechain) {
    const int rows = sidechain ? 4 : 5;
    return kPadY * 2.0f + kRow * static_cast<float>(rows) + kGap * static_cast<float>(rows - 1);
}

UISendCard::UISendCard() {
    m_level = std::make_shared<UIParamBar>(UIParamBar::Look::Row);
    m_level->setTooltip("Send level\nHow much goes to the other channel");
    m_level->setLabel("Level");
    m_level->setRange(kMinDb, 12.0f, 0.0f);
    m_level->setFormatter([](float db) { return UIMixerSendList::formatLevel(db <= kMinDb ? -90.0f : db) + " dB"; });
    const auto gainOf = [](float db) { return db <= kMinDb ? 0.0f : std::pow(10.0f, db / 20.0f); };
    m_level->onValueChanged = [this, gainOf](float db) {
        if (onLevel) onLevel(gainOf(db), false);
    };
    m_level->onValueCommitted = [this, gainOf](float db) {
        if (onLevel) onLevel(gainOf(db), true);
    };
    addChild(m_level);

    m_tap = std::make_shared<NUISegmentedControl>(std::vector<std::string>{"Pre", "Post"});
    m_tap->setOnSelectionChanged([this](size_t i) {
        if (onTap) onTap(i == 1);
    });
    addChild(m_tap);

    m_kind = std::make_shared<NUISegmentedControl>(std::vector<std::string>{"Audio", "Sidechain"});
    m_kind->setOnSelectionChanged([this](size_t i) {
        if (onKind) onKind(i == 1);
    });
    addChild(m_kind);
}

void UISendCard::setState(const State& state) {
    m_state = state;
    m_level->setValue(state.gain <= 0.001f ? kMinDb : 20.0f * std::log10(state.gain));
    m_tap->syncSelectedIndex(state.postFader ? 1 : 0);
    m_kind->syncSelectedIndex(state.sidechain ? 1 : 0);
    layout();
}

void UISendCard::layout() {
    const auto b = getBounds();
    const float x = b.x + kPadX, w = std::max(1.0f, b.width - kPadX * 2.0f);
    const float cx = x + kLabelW, cw = std::max(1.0f, w - kLabelW);
    float y = b.y + kPadY;
    m_field = {cx, y, cw, kRow};
    y += kRow + kGap;
    m_level->setVisible(!m_state.sidechain);
    if (!m_state.sidechain) {
        m_level->setBounds(NUIRect{x, y, w, kRow});
        y += kRow + kGap;
    }
    m_tap->setBounds(NUIRect{cx, y, cw, kRow});
    y += kRow + kGap;
    m_kind->setBounds(NUIRect{cx, y, cw, kRow});
    y += kRow + kGap;
    m_remove = {x, y, w, kRow};
}

void UISendCard::onRender(NUIRenderer& renderer) {
    const auto b = getBounds();
    if (b.isEmpty()) return;
    layout();
    auto& tm = NUIThemeManager::getInstance();
    const auto& th = tm.getCurrentTheme();
    const NUIColor label = th.textSecondary;
    Depth::bed(renderer, b, Depth::Radius::medium);

    auto name = [&](const char* text, const NUIRect& row) {
        renderer.drawText(text, {b.x + kPadX, SlotText::slotTextY(renderer, row, kFont)}, kFont, label);
    };
    name("To", m_field);
    name("Tap", m_tap->getBounds());
    name("Use", m_kind->getBounds());

    // The destination is a button that opens the list: its colour, its name, a chevron.
    Depth::ObjectLook look;
    look.base = m_fieldHovered ? NUIColor::lerp(th.surfaceRaised, th.textPrimary, 0.06f) : th.surfaceRaised;
    look.lightTop = 0.12f;
    look.shadeBottom = 0.14f;
    Depth::object(renderer, m_field, buttonRadius(m_field.height), look);
    const float cy = m_field.y + m_field.height * 0.5f;
    renderer.fillRoundedRect({m_field.x + 9.0f, cy - 4.0f, 8.0f, 8.0f}, 2.0f, m_state.color);
    const float room = m_field.width - 24.0f - 24.0f;
    std::string shown = m_state.destination;
    if (renderer.measureText(shown, 11.0f).width > room) {
        while (!shown.empty() && renderer.measureText(shown + "\xE2\x80\xA6", 11.0f).width > room) shown.pop_back();
        shown += "\xE2\x80\xA6";
    }
    renderer.drawText(shown, {m_field.x + 23.0f, SlotText::slotTextY(renderer, m_field, 11.0f)}, 11.0f, th.textPrimary);
    const float ax = m_field.right() - 14.0f;
    renderer.drawLine({ax - 3.5f, cy - 1.5f}, {ax, cy + 2.0f}, 1.4f, th.textSecondary);
    renderer.drawLine({ax, cy + 2.0f}, {ax + 3.5f, cy - 1.5f}, 1.4f, th.textSecondary);

    const NUIColor danger = tm.getColor("error");
    if (m_removeHovered) Depth::hoverFill(renderer, m_remove, Depth::Radius::medium, danger.withAlpha(0.14f));
    renderer.drawTextCentered("Remove send", m_remove, 10.5f, danger);

    renderChildren(renderer);
}

void UISendCard::onMouseLeave() {
    if (m_fieldHovered || m_removeHovered) {
        m_fieldHovered = m_removeHovered = false;
        repaint();
    }
    NUIComponent::onMouseLeave();
}

bool UISendCard::onMouseEvent(const NUIMouseEvent& event) {
    if (!isVisible() || !isEnabled()) return false;
    for (const std::shared_ptr<NUIComponent>& child : {std::shared_ptr<NUIComponent>(m_level), std::shared_ptr<NUIComponent>(m_tap),
                                                       std::shared_ptr<NUIComponent>(m_kind)})
        if (child->isVisible() && child->onMouseEvent(event)) return true;
    const bool onField = m_field.contains(event.position), onRemoveRow = m_remove.contains(event.position);
    if (event.button == NUIMouseButton::None) {
        if (onField != m_fieldHovered || onRemoveRow != m_removeHovered) {
            m_fieldHovered = onField;
            m_removeHovered = onRemoveRow;
            repaint();
        }
        return false;
    }
    if (event.pressed && event.button == NUIMouseButton::Left) {
        if (onField && onPickDestination) onPickDestination(m_field);
        else if (onRemoveRow && onRemove) onRemove();
    }
    return getBounds().contains(event.position);
}

} // namespace AestraUI

// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "UnitNameLabel.h"
#include "NUIThemeSystem.h"
#include "NUIRenderer.h"
#include "AestraLog.h"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace AestraUI {

namespace {
std::string fitText(NUIRenderer& renderer, const std::string& text, float fontSize, float maxWidth) {
    if (text.empty() || renderer.measureText(text, fontSize).width <= maxWidth) {
        return text;
    }

    constexpr const char* ellipsis = "...";
    std::string fitted = text;
    while (!fitted.empty() && renderer.measureText(fitted + ellipsis, fontSize).width > maxWidth) {
        // Drop exactly one whole UTF-8 character ("·" and emoji are multi-byte): cut at the last code point's start.
        size_t cut = fitted.size() - 1;
        while (cut > 0 && (static_cast<unsigned char>(fitted[cut]) & 0xC0) == 0x80) --cut;
        fitted.resize(cut);
    }
    return fitted.empty() ? ellipsis : fitted + ellipsis;
}
} // namespace

UnitNameLabel::UnitNameLabel(const std::string& name, Aestra::Audio::UnitType type)
    : m_unitName(name), m_unitType(type) {
}

void UnitNameLabel::setUnitName(const std::string& name) {
    if (m_unitName == name) {
        return;
    }
    m_unitName = name;
    repaint();
}

void UnitNameLabel::setUnitType(Aestra::Audio::UnitType type) {
    if (m_unitType == type) {
        return;
    }
    m_unitType = type;
    repaint();
}

// Vertical placement from the font's own metrics, centred on this label (which the row centres): the name alone
// centres its cap height; with the type line, the block from the name's cap line to the type line's baseline is
// centred. Fixed tops (+3 / +19) left the pair about 2 px low beside the M / S keys.
float UnitNameLabel::nameLineTop(const NUIRenderer& renderer) const {
    const auto bounds = getBounds();
    const float centreY = bounds.y + bounds.height * 0.5f;
    if (m_compact) return std::round(renderer.calculateOpticalTextY(centreY, kNameSize));
    const auto nm = renderer.getFontMetrics(kNameSize);
    const auto tm = renderer.getFontMetrics(kTypeSize);
    const float capLine = nm.ascent - nm.capHeight; // the name's cap line, below its line top
    const float baseline = kLineStep + tm.ascent;   // the type line's baseline, below the name's line top
    return std::round(centreY - (capLine + baseline) * 0.5f);
}

float UnitNameLabel::nameCapCentreY(const NUIRenderer& renderer) const {
    const auto nm = renderer.getFontMetrics(kNameSize);
    return nameLineTop(renderer) + nm.ascent - nm.capHeight * 0.5f;
}

void UnitNameLabel::onRender(NUIRenderer& renderer) {
    if (m_isRenaming && m_textInput) {
        renderChildren(renderer);
        return;
    }

    auto& theme = NUIThemeManager::getInstance();
    auto bounds = getBounds();

    const std::string displayName = fitText(renderer, (m_stopped && m_compact ? "Stopped: " : "") + (m_unitName.empty() ? "Unit" : m_unitName),
                                            13.0f, std::max(0.0f, bounds.width - 20.0f));

    NUIRect clip = bounds;
    clip.y = std::max(bounds.y, m_bandTop);
    clip.height = std::min(bounds.bottom(), m_bandBottom) - clip.y;
    if (clip.height <= 0.0f) return;
    renderer.setClipRect(clip);

    const float nameTop = nameLineTop(renderer);
    const float typeTop = nameTop + kLineStep;

    renderer.drawText(displayName,
                      NUIPoint(bounds.x + 10.0f, nameTop),
                      kNameSize,
                      m_stopped && m_compact && !m_litRow ? theme.getColor("warning") : m_ink.set ? m_ink.name : theme.getColor("textPrimary"));

    m_restartRect = {};
    if (m_stopped && !m_compact) {
        const NUIColor ink = m_litRow && m_ink.set ? m_ink.name : theme.getColor("textPrimary");
        const float x = bounds.x + 10.0f;
        renderer.drawText("Stopped", {x, typeTop}, kTypeSize, m_litRow ? ink : theme.getColor("warning"));
        const float dotX = x + renderer.measureText("Stopped ", kTypeSize).width;
        renderer.drawText("\xc2\xb7", {dotX, typeTop}, kTypeSize, ink);
        const float wordX = dotX + renderer.measureText("\xc2\xb7", kTypeSize).width + 6.0f; // room for the pill under the pointer
        const float wordW = renderer.measureText("Restart", kTypeSize).width;
        m_restartRect = {wordX - 4.0f, typeTop - 2.0f, wordW + 8.0f, kTypeSize + 6.0f};
        if (m_restartHot) renderer.fillRoundedRect(m_restartRect, m_restartRect.height * 0.5f, ink.withAlpha(0.18f));
        renderer.drawText("Restart", {wordX, typeTop}, kTypeSize, ink);
        renderer.clearClipRect();
        return;
    }

    if (m_compact) {
        // Compact representation: name only. The type line returns at Full
        // density (responsive contract: available width -> density ->
        // representation).
        renderer.clearClipRect();
        return;
    }

    std::string typeLabel;
    switch (m_unitType) {
    case Aestra::Audio::UnitType::Sampler:
        typeLabel = "Sampler";
        break;
    case Aestra::Audio::UnitType::PitchedSampler:
        typeLabel = "808";
        break;
    case Aestra::Audio::UnitType::Instrument:
        typeLabel = "MIDI";
        break;
    case Aestra::Audio::UnitType::Audio:
        typeLabel = "Audio";
        break;
    default:
        typeLabel = "Sampler";
        break;
    }

    renderer.drawText(typeLabel,
                      NUIPoint(bounds.x + 10.0f, typeTop),
                      kTypeSize,
                      m_ink.set ? m_ink.kind : theme.getColor("textSecondary"));
    if (m_role.known()) {
        // The role follows the type: "Sampler · Drums · Kick". Read from the name it is quiet; chosen by the user it
        // is a little brighter, so a guess and a decision never look the same.
        // One space before the dot, as between the role's own parts (two spaces here made the first gap wider).
        const float typeW = renderer.measureText(typeLabel + " ", kTypeSize).width;
        // Same right margin as the name: the line ends in "..." instead of running under the M key.
        const std::string role = fitText(renderer, "\xc2\xb7 " + Aestra::Audio::roleLabel(m_role), kTypeSize,
                                         std::max(0.0f, bounds.width - 20.0f - typeW));
        renderer.drawText(role,
                          NUIPoint(bounds.x + 10.0f + typeW, typeTop), kTypeSize,
                          m_role.source == Aestra::Audio::RoleSource::User ? (m_ink.set ? m_ink.kind : theme.getColor("textSecondary")) : (m_ink.set ? m_ink.kindGuess : theme.getColor("textMuted")));
    }
    renderer.clearClipRect();
}

bool UnitNameLabel::onMouseEvent(const NUIMouseEvent& event) {
    if (m_isRenaming && m_textInput) {
        if (m_textInput->onMouseEvent(event))
            return true;
    }

    const bool hot = !m_restartRect.isEmpty() && m_restartRect.contains(event.position);
    if (hot != m_restartHot) {
        m_restartHot = hot;
        repaint();
    }
    if (!containsPoint(event.position))
        return false;

    if (hot && event.pressed && event.button == NUIMouseButton::Left) {
        if (m_onRestart) m_onRestart();
        return true;
    }

    if (event.pressed && event.button == NUIMouseButton::Left) {
        auto now = std::chrono::steady_clock::now();
        long long nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
        bool isDoubleClick = (nowMs - m_lastClickTimeMs < 400) || event.doubleClick;
        m_lastClickTimeMs = nowMs;

        if (isDoubleClick) {
            if (m_onOpenEditor)
                m_onOpenEditor();
            return true;
        }
    }

    // Right-click falls through to UnitRow, whose row context menu already
    // offers Rename (a label-local menu shown here was positioned in
    // row-local coordinates and never appeared on screen).
    return false;
}

bool UnitNameLabel::onKeyEvent(const NUIKeyEvent& event) {
    if (m_isRenaming && m_textInput)
        return m_textInput->onKeyEvent(event);
    return false;
}

void UnitNameLabel::beginRename() {
    if (m_isRenaming && m_textInput)
        return;

    m_isRenaming = true;

    m_textInput = std::make_shared<NUITextInput>(m_unitName);
    m_textInput->setBounds(getBounds());
    m_textInput->setTextColor(NUIThemeManager::getInstance().getColor("textPrimary"));
    m_textInput->setBackgroundColor(NUIThemeManager::getInstance().getColor("inputBgDefault"));
    m_textInput->setBorderColor(NUIThemeManager::getInstance().getColor("inputBorderFocus"));
    m_textInput->setBorderWidth(1.0f);
    m_textInput->setBorderRadius(3.0f);
    m_textInput->setFocusedBorderColor(NUIThemeManager::getInstance().getColor("accentPrimary"));

    m_textInput->setOnReturnKey([this]() { commitRename(); });
    m_textInput->setOnEscapeKey([this]() { cancelRename(); });
    m_textInput->setOnFocusLost([this]() { commitRename(); });

    addChild(m_textInput);
    m_textInput->setFocused(true);
    m_textInput->setCaretPosition(static_cast<int>(m_unitName.length()));
    m_textInput->selectAll();
}

void UnitNameLabel::commitRename() {
    if (!m_isRenaming)
        return;

    std::string newName = m_textInput ? m_textInput->getText() : m_unitName;
    m_isRenaming = false;

    if (m_textInput) {
        removeChild(m_textInput);
        m_textInput.reset();
    }

    if (!newName.empty() && newName != m_unitName) {
        m_unitName = newName;
        if (m_onRename)
            m_onRename(newName);
    }

    repaint();
}

void UnitNameLabel::cancelRename() {
    if (!m_isRenaming)
        return;

    m_isRenaming = false;
    if (m_textInput) {
        removeChild(m_textInput);
        m_textInput.reset();
    }

    repaint();
}

} // namespace AestraUI

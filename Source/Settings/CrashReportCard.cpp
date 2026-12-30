// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "CrashReportCard.h"

#include <algorithm>
#include <cmath>

namespace Aestra {

namespace HS = AestraUI::HistorySheet;
using AestraUI::NUIRect;

namespace {
constexpr float kPadX = 24.0f, kTitleSize = 16.0f, kBodySize = 12.0f, kReportSize = 11.0f, kInset = 10.0f;
const char* const kTitle = "Aestra closed by itself last time";
const char* const kMessage = "Send a report, so it can be fixed? It says where Aestra stopped, what kind of computer this is and the end of the "
                             "log. Your song and its sounds are not in it. The log can show the names of files.";
} // namespace

void CrashReportCard::show(std::string report, bool hasDump, std::function<void(bool)> onAnswer) {
    m_message = kMessage;
    if (hasDump) m_message += " It also holds a small memory dump, which can contain pieces of what Aestra was working on.";
    m_report = std::move(report);
    m_onAnswer = std::move(onAnswer);
    m_reportWrappedAt = -1.0f;
    m_scroll = 0.0f;
    m_hovered = m_pressed = None;
    m_open = false;
    m_visible = true;
    setVisible(true);
}

void CrashReportCard::answer(bool send) {
    m_visible = false;
    setVisible(false);
    if (auto callback = std::move(m_onAnswer)) callback(send);
}

void CrashReportCard::layout(AestraUI::NUIRenderer* renderer) {
    const NUIRect window = getBounds();
    const float width = std::min(m_open ? 760.0f : 520.0f, std::max(280.0f, window.width - 32.0f));
    const float textW = width - kPadX * 2.0f;
    if (renderer) {
        m_titleLines = HS::wrap(*renderer, kTitle, textW - 32.0f, kTitleSize);
        m_messageLines = HS::wrap(*renderer, m_message, textW, kBodySize);
        if (m_open && m_reportWrappedAt != textW) {
            m_reportLines = HS::wrap(*renderer, m_report, textW - kInset * 2.0f, kReportSize);
            m_reportWrappedAt = textW;
        }
    }
    const std::vector<HS::Answer> answers{{"Send report", HS::ButtonKind::Primary}, {seeLabel(), HS::ButtonKind::Secondary}, {"Don't send", HS::ButtonKind::Quiet}};
    const float titleH = HS::lineHeight(kTitleSize) * static_cast<float>(m_titleLines.size());
    const float messageH = 8.0f + HS::lineHeight(kBodySize) * static_cast<float>(m_messageLines.size());
    const float answersArea = 20.0f + HS::answersHeight(width, answers) + 20.0f;
    const float fixed = 24.0f + titleH + messageH + answersArea;
    const float room = std::max(0.0f, window.height - 32.0f - fixed - 16.0f);
    const float reportH = m_open ? std::min(360.0f, room) : 0.0f;
    const float height = fixed + (m_open ? 16.0f + reportH : 0.0f);
    m_card = {std::round(window.x + (window.width - width) * 0.5f), std::round(window.y + std::max(0.0f, window.height - height) * 0.5f), width, height};
    m_reportRect = m_open ? NUIRect{m_card.x + kPadX, m_card.y + 24.0f + titleH + messageH + 16.0f, textW, reportH} : NUIRect{};
    float answersH = 0.0f;
    const auto rects = HS::layoutAnswers(m_card, m_card.bottom() - 20.0f, answers, answersH);
    m_controls = {rects[0], rects[1], rects[2], HS::closeRect(m_card)};
    scrollTo(m_scroll);
}

void CrashReportCard::scrollTo(float y) {
    const float all = HS::lineHeight(kReportSize) * static_cast<float>(m_reportLines.size()) + kInset * 2.0f;
    m_scroll = std::clamp(y, 0.0f, std::max(0.0f, all - m_reportRect.height));
}

void CrashReportCard::onRender(AestraUI::NUIRenderer& renderer) {
    if (!m_visible) return;
    layout(&renderer);
    const auto& theme = AestraUI::NUIThemeManager::getInstance().getCurrentTheme();
    HS::drawSheet(renderer, getBounds(), m_card);
    HS::drawClose(renderer, m_controls[Close], m_hovered == Close);
    const float x = m_card.x + kPadX;
    float y = m_card.y + 24.0f;
    for (const auto& line : m_titleLines) { renderer.drawText(line, {x, std::round(y)}, kTitleSize, theme.textPrimary); y += HS::lineHeight(kTitleSize); }
    y += 8.0f;
    for (const auto& line : m_messageLines) { renderer.drawText(line, {x, std::round(y)}, kBodySize, theme.textSecondary); y += HS::lineHeight(kBodySize); }

    if (m_open && m_reportRect.height > 0.0f) {
        if (AestraUI::Skin::dark()) AestraUI::Depth::bed(renderer, m_reportRect, 7.0f);
        else renderer.fillRoundedRect(m_reportRect, 5.0f, theme.backgroundPrimary);
        renderer.setClipRect(m_reportRect);
        const float step = HS::lineHeight(kReportSize);
        const float top = m_reportRect.y + kInset - m_scroll;
        for (size_t i = static_cast<size_t>(std::max(0.0f, (m_scroll - kInset) / step)); i < m_reportLines.size(); ++i) {
            const float lineY = top + step * static_cast<float>(i);
            if (lineY > m_reportRect.bottom()) break;
            if (!m_reportLines[i].empty()) renderer.drawText(m_reportLines[i], {m_reportRect.x + kInset, std::round(lineY)}, kReportSize, theme.textSecondary);
        }
        const float all = step * static_cast<float>(m_reportLines.size()) + kInset * 2.0f;
        if (all > m_reportRect.height) { // where you are in it
            const float thumb = std::max(24.0f, m_reportRect.height * m_reportRect.height / all);
            const float thumbY = m_reportRect.y + (m_reportRect.height - thumb) * m_scroll / (all - m_reportRect.height);
            renderer.fillRoundedRect({m_reportRect.right() - 5.0f, thumbY, 3.0f, thumb}, 1.5f, theme.textMuted.withAlpha(0.5f));
        }
        renderer.clearClipRect();
    }
    HS::drawButton(renderer, m_controls[Dont], "Don't send", HS::ButtonKind::Quiet, m_hovered == Dont, m_pressed == Dont);
    HS::drawButton(renderer, m_controls[See], seeLabel(), HS::ButtonKind::Secondary, m_hovered == See, m_pressed == See);
    HS::drawButton(renderer, m_controls[Send], "Send report", HS::ButtonKind::Primary, m_hovered == Send, m_pressed == Send);
}

CrashReportCard::Control CrashReportCard::at(AestraUI::NUIPoint point) const {
    for (int i = 0; i < kControls; ++i)
        if (m_controls[static_cast<size_t>(i)].contains(point.x, point.y)) return static_cast<Control>(i);
    return None;
}

bool CrashReportCard::onMouseEvent(const AestraUI::NUIMouseEvent& event) {
    if (!m_visible) return false;
    layout(nullptr);
    if (event.wheelDelta != 0.0f && m_open) scrollTo(m_scroll - event.wheelDelta * HS::lineHeight(kReportSize) * 3.0f);
    m_hovered = at(event.position);
    if (event.button == AestraUI::NUIMouseButton::Left && event.pressed) m_pressed = m_hovered;
    if (event.button == AestraUI::NUIMouseButton::Left && event.released) {
        const Control chosen = m_pressed == m_hovered ? m_pressed : None; // let go somewhere else: nothing happens
        m_pressed = None;
        if (chosen == See) {
            m_open = !m_open;
            m_scroll = 0.0f;
        } else if (chosen != None) {
            answer(chosen == Send);
        }
    }
    setDirty(true);
    return true;
}

bool CrashReportCard::onKeyEvent(const AestraUI::NUIKeyEvent& event) {
    if (!m_visible) return false;
    const float page = std::max(20.0f, m_reportRect.height - 40.0f);
    if (event.pressed) {
        switch (event.keyCode) {
        case AestraUI::NUIKeyCode::Escape: answer(false); return true;
        case AestraUI::NUIKeyCode::Down: scrollTo(m_scroll + HS::lineHeight(kReportSize)); break;
        case AestraUI::NUIKeyCode::Up: scrollTo(m_scroll - HS::lineHeight(kReportSize)); break;
        case AestraUI::NUIKeyCode::PageDown: scrollTo(m_scroll + page); break;
        case AestraUI::NUIKeyCode::PageUp: scrollTo(m_scroll - page); break;
        default: break;
        }
        setDirty(true);
    }
    return true;
}

} // namespace Aestra

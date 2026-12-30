// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "ConfirmationDialog.h"
#include "ConfirmationDialogWrap.h"
#include "../AestraUI/Widgets/AestraPanelWindow.h"
#include "../AestraUI/Widgets/HistorySheet.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "../AestraCore/include/AestraLog.h"

#include <algorithm>
#include <cmath>

namespace Aestra {

namespace {
/// One listed history step's row height. Shared by the layout, the paint and the test accessor.
constexpr float kHistoryRowH = 28.0f;
/// The "Don't ask me again" row: the box, its words and the click area around both.
constexpr float kDontAskH = 20.0f, kDontAskW = 150.0f, kDontAskBox = 14.0f;
} // namespace

ConfirmationDialog::ConfirmationDialog()
    : m_response(DialogResponse::None)
    , m_isVisible(false)
    , m_saveHovered(false)
    , m_dontSaveHovered(false)
    , m_saveAsBranchHovered(false)
    , m_cancelHovered(false)
{
    // Own m_isVisible shadows the base flag: start hidden at the base level too, or a never-shown dialog
    // sits in the tree as a full-window, drawn, drop-less cover (drops 'land nowhere').
    setVisible(false);
}

void ConfirmationDialog::show(const std::string& title, const std::string& message, ResponseCallback callback) {
    m_title = title;
    m_message = message;
    m_callback = callback;
    m_response = DialogResponse::None;
    m_isConfirmMode = false;
    m_isVersionMode = false;
    m_dontSaveLabel = "Don't save";
    m_cancelLabel = "Keep working";
    m_saveLabel = "Save";
    m_keyboardFocus = false;
    m_focusIndex = 2; // default focus on the primary action (Save)
    m_pressedButton = DialogResponse::None;
    m_isVisible = true;
    setVisible(true);
    
    Log::info("[ConfirmationDialog] Showing: " + title);
}

void ConfirmationDialog::showConfirm(const std::string& title, const std::string& message,
                                     const std::string& confirmLabel, ResponseCallback callback) {
    m_title = title;
    m_message = message;
    m_callback = callback;
    m_response = DialogResponse::None;
    m_isConfirmMode = true;
    m_isVersionMode = false;
    m_confirmLabel = confirmLabel.empty() ? "Confirm" : confirmLabel;
    m_cancelLabel = "Cancel";
    m_keyboardFocus = false;
    m_hasHistory = false;
    m_focusIndex = 1; // default focus on the primary action (Confirm)
    m_pressedButton = DialogResponse::None;
    m_isVisible = true;
    setVisible(true);

    Log::info("[ConfirmationDialog] Showing (confirm): " + title);
}

void ConfirmationDialog::offerDontAskAgain(std::function<void()> remember) {
    if (m_isVisible && m_isConfirmMode) m_rememberAnswer = std::move(remember);
}

void ConfirmationDialog::showVersionSwitch(const std::string& title, const std::string& message, ResponseCallback callback) {
    m_title = title;
    m_message = message;
    m_callback = callback;
    m_response = DialogResponse::None;
    m_isConfirmMode = false;
    m_isVersionMode = true;
    m_dontSaveLabel = "Discard";
    m_cancelLabel = "Keep working";
    m_saveLabel = "Save";
    m_keyboardFocus = false;
    m_focusIndex = 3; // default focus on the primary action (Save)
    m_pressedButton = DialogResponse::None;
    m_isVisible = true;
    setVisible(true);

    Log::info("[ConfirmationDialog] Showing (version switch): " + title);
}

void ConfirmationDialog::setHistory(AestraUI::HistorySheet::Line line, std::vector<HistoryStep> recentNewestFirst) {
    m_line = std::move(line);
    m_recent = std::move(recentNewestFirst);
    if (m_recent.size() > 3) m_recent.resize(3);
    m_hasHistory = true;
}

void ConfirmationDialog::setLabels(const std::string& dontSave, const std::string& cancel, const std::string& save) {
    if (!dontSave.empty()) m_dontSaveLabel = dontSave;
    if (!cancel.empty()) m_cancelLabel = cancel;
    if (!save.empty()) m_saveLabel = save;
}

AestraUI::NUIRect ConfirmationDialog::buttonRect(DialogResponse response) {
    calculateLayout();
    switch (response) {
        case DialogResponse::Save:
        case DialogResponse::Confirm: return m_saveButtonRect;
        case DialogResponse::DontSave: return m_dontSaveButtonRect;
        case DialogResponse::SaveAsBranch: return m_saveAsBranchButtonRect;
        case DialogResponse::Cancel: return m_cancelButtonRect;
        default: return {};
    }
}

AestraUI::NUIRect ConfirmationDialog::historyRowRect(size_t i) {
    calculateLayout();
    if (i >= m_visibleRecent) return {};
    return {m_lineBand.x, m_listY + kHistoryRowH * static_cast<float>(i), m_lineBand.width, kHistoryRowH};
}

void ConfirmationDialog::hide() {
    m_hasHistory = false;
    m_rememberAnswer = nullptr;
    m_dontAskTicked = m_dontAskHovered = m_dontAskPressed = false;
    m_dontAskRect = {};
    m_recent.clear();
    m_titleLines.clear();
    m_messageLines.clear();
    m_isVisible = false;
    setVisible(false);
    
    Log::info("[ConfirmationDialog] Hidden");
}

void ConfirmationDialog::handleResponse(DialogResponse response) {
    m_response = response;
    
    std::string responseStr;
    switch (response) {
        case DialogResponse::Save: responseStr = "Save"; break;
        case DialogResponse::DontSave: responseStr = "Don't Save"; break;
        case DialogResponse::SaveAsBranch: responseStr = "Save as an alt"; break;
        case DialogResponse::Cancel: responseStr = "Cancel"; break;
        case DialogResponse::Confirm: responseStr = m_confirmLabel; break;
        default: responseStr = "Unknown"; break;
    }
    Log::info("[ConfirmationDialog] User selected: " + responseStr);
    
    const auto remember = (response == DialogResponse::Confirm && m_dontAskTicked) ? m_rememberAnswer : nullptr;
    hide();
    
    if (remember) remember();
    if (m_callback) {
        m_callback(response);
    }
}

DialogResponse ConfirmationDialog::responseForFocus(int index) const {
    if (m_isConfirmMode) {
        switch (index) {
            case 0: return DialogResponse::Cancel;
            case 1: return DialogResponse::Confirm;
            default: return DialogResponse::Confirm;
        }
    }
    if (m_isVersionMode) {
        switch (index) {
            case 0: return DialogResponse::DontSave;
            case 1: return DialogResponse::Cancel;
            case 2: return DialogResponse::SaveAsBranch;
            case 3: return DialogResponse::Save;
            default: return DialogResponse::Save;
        }
    }
    switch (index) {
        case 0: return DialogResponse::DontSave;
        case 1: return DialogResponse::Cancel;
        case 2: return DialogResponse::Save;
        default: return DialogResponse::Save;
    }
}

void ConfirmationDialog::calculateLayout() {
    namespace HS = AestraUI::HistorySheet;
    const AestraUI::NUIRect parent = getBounds();
    constexpr float kPadX = 24.0f, kTitleSize = 16.0f, kBodySize = 12.0f, kRowH = 28.0f;
    const float width = std::min(m_isVersionMode ? 580.0f : m_isConfirmMode ? 440.0f : 520.0f, std::max(280.0f, parent.width - 32.0f));
    // The words wrap inside the sheet (no bleed). The renderer's wrap from the last paint is exact; before the first
    // paint the estimate stands in (it only sizes the sheet; nothing is drawn from it).
    const float textW = width - kPadX - 56.0f; // the close cross keeps its column
    const size_t titleLines = m_titleLines.empty() ? wrapMessageLines(m_title, textW, kTitleSize).size() : m_titleLines.size();
    if (m_messageLines.empty()) m_messageLines = wrapMessageLines(m_message, width - kPadX * 2.0f, kBodySize);
    const float titleH = HS::lineHeight(kTitleSize) * static_cast<float>(std::max<size_t>(1, titleLines));
    const float messageH = m_message.empty() ? 0.0f : 6.0f + HS::lineHeight(kBodySize) * static_cast<float>(m_messageLines.size());
    const float dontAskH = m_rememberAnswer ? 14.0f + kDontAskH : 0.0f;
    const float historyH = m_hasHistory ? 20.0f + HS::kLineBandH + (m_recent.empty() ? 0.0f : 12.0f + kRowH * static_cast<float>(m_recent.size())) : 0.0f;
    std::vector<HS::Answer> answers;
    if (m_isConfirmMode) answers = {{m_confirmLabel, HS::ButtonKind::Primary}, {m_cancelLabel, HS::ButtonKind::Secondary}};
    else if (m_isVersionMode) answers = {{m_saveLabel, HS::ButtonKind::Primary}, {"Save as an alt", HS::ButtonKind::Secondary},
                                         {m_cancelLabel, HS::ButtonKind::Secondary}, {m_dontSaveLabel, HS::ButtonKind::Danger}};
    else answers = {{m_saveLabel, HS::ButtonKind::Primary}, {m_cancelLabel, HS::ButtonKind::Secondary}, {m_dontSaveLabel, HS::ButtonKind::Danger}};
    const float footerH = 24.0f + 16.0f + HS::answersHeight(width, answers) + 20.0f;
    const float height = std::min(24.0f + titleH + messageH + dontAskH + historyH + footerH, std::max(160.0f, parent.height - 32.0f));

    m_dialogRect = {std::round(parent.x + (parent.width - width) * 0.5f), std::round(parent.y + (parent.height - height) * 0.5f), width, height};
    m_closeRect = HS::closeRect(m_dialogRect);
    m_titleY = m_dialogRect.y + 24.0f;
    m_messageY = m_titleY + titleH + 6.0f;
    const float afterMessage = m_titleY + titleH + messageH;
    m_dontAskRect = m_rememberAnswer ? AestraUI::NUIRect{m_dialogRect.x + kPadX, std::round(afterMessage + 14.0f), kDontAskW, kDontAskH}
                                     : AestraUI::NUIRect{};
    m_lineBand = m_hasHistory ? AestraUI::NUIRect{m_dialogRect.x + kPadX, afterMessage + 20.0f, width - kPadX * 2.0f, HS::kLineBandH} : AestraUI::NUIRect{};
    m_listY = m_lineBand.bottom() + 12.0f;

    // The answers (HistorySheet::layoutAnswers): the destructive one alone on the left, Keep working and the primary on
    // the right; stacked full width when the window is too narrow for the row.
    float answersH = 0.0f;
    const auto rects = HS::layoutAnswers(m_dialogRect, m_dialogRect.bottom() - 20.0f, answers, answersH);
    m_dividerY = m_dialogRect.bottom() - 20.0f - answersH - 16.0f;
    // The sheet is clamped to the window, so budget the history AFTER the footer is placed: whatever
    // rows do not fit are not drawn (they used to run under the answers and be painted over).
    const float listRoom = m_dividerY - 12.0f - m_listY;
    const size_t roomsRows = listRoom > 0.0f ? static_cast<size_t>(listRoom / kHistoryRowH) : 0;
    m_visibleRecent = m_hasHistory ? std::min(m_recent.size(), roomsRows) : 0;
    m_saveButtonRect = rects[0];
    if (m_isConfirmMode) {
        m_cancelButtonRect = rects[1];
        m_dontSaveButtonRect = {};
        m_saveAsBranchButtonRect = {};
    } else if (m_isVersionMode) {
        m_saveAsBranchButtonRect = rects[1];
        m_cancelButtonRect = rects[2];
        m_dontSaveButtonRect = rects[3];
    } else {
        m_saveAsBranchButtonRect = {};
        m_cancelButtonRect = rects[1];
        m_dontSaveButtonRect = rects[2];
    }
}

void ConfirmationDialog::onRender(AestraUI::NUIRenderer& renderer) {
    namespace HS = AestraUI::HistorySheet;
    if (!m_isVisible) return;
    const auto& theme = AestraUI::NUIThemeManager::getInstance().getCurrentTheme();
    constexpr float kPadX = 24.0f, kTitleSize = 16.0f, kBodySize = 12.0f, kRowH = 28.0f;

    // Wrap with the renderer first (exact), then lay out from those lines.
    const float provisionalW = std::min(m_isVersionMode ? 580.0f : m_isConfirmMode ? 440.0f : 520.0f, std::max(280.0f, getBounds().width - 32.0f));
    m_titleLines = HS::wrap(renderer, m_title, provisionalW - kPadX - 56.0f, kTitleSize);
    m_messageLines = HS::wrap(renderer, m_message, provisionalW - kPadX * 2.0f, kBodySize);
    calculateLayout();

    HS::drawSheet(renderer, getBounds(), m_dialogRect);
    HS::drawClose(renderer, m_closeRect, m_closeHovered);
    float y = m_titleY;
    for (const auto& line : m_titleLines) {
        renderer.drawText(line, {m_dialogRect.x + kPadX, std::round(y)}, kTitleSize, theme.textPrimary);
        y += HS::lineHeight(kTitleSize);
    }
    y = m_messageY;
    for (const auto& line : m_messageLines) {
        renderer.drawText(line, {m_dialogRect.x + kPadX, std::round(y)}, kBodySize, theme.textSecondary);
        y += HS::lineHeight(kBodySize);
    }
    if (m_rememberAnswer) {
        const AestraUI::NUIRect box{m_dontAskRect.x, std::round(m_dontAskRect.y + (kDontAskH - kDontAskBox) * 0.5f), kDontAskBox, kDontAskBox};
        // The empty box is a ring in the words' own colour, which reads on the dialog; a button's fill did not show.
        if (AestraUI::Skin::dark()) {
            if (m_dontAskTicked) AestraUI::Depth::lightKey(renderer, box, 4.0f);
            else AestraUI::Depth::bed(renderer, box, 4.0f);
        } else {
        renderer.fillRoundedRect(box, 4.0f, m_dontAskTicked ? theme.primary : m_dontAskHovered ? theme.textPrimary : theme.textSecondary);
        if (!m_dontAskTicked)
            renderer.fillRoundedRect({box.x + 1.5f, box.y + 1.5f, box.width - 3.0f, box.height - 3.0f}, 2.5f, theme.backgroundSecondary);
        }
        if (m_dontAskTicked) {
            renderer.drawLine({box.x + 3.5f, box.y + 7.5f}, {box.x + 6.0f, box.y + 10.0f}, 1.6f, theme.textOnPrimary);
            renderer.drawLine({box.x + 6.0f, box.y + 10.0f}, {box.x + 10.5f, box.y + 4.5f}, 1.6f, theme.textOnPrimary);
        }
        const AestraUI::NUIRect words{box.right() + 8.0f, m_dontAskRect.y, m_dontAskRect.right() - box.right() - 8.0f, kDontAskH};
        renderer.drawText("Don't ask me again", {words.x, std::round(renderer.calculateTextY(words, kBodySize))}, kBodySize,
                          m_dontAskHovered || m_dontAskTicked ? theme.textPrimary : theme.textSecondary);
    }
    if (m_hasHistory) {
        HS::drawLine(renderer, m_lineBand, m_line);
        float ry = m_listY;
        for (size_t i = 0; i < m_visibleRecent; ++i) {
            const AestraUI::NUIRect row{m_lineBand.x, ry, m_lineBand.width, kRowH};
            renderer.fillCircle({row.x + 3.0f, row.y + row.height * 0.5f}, 3.0f, theme.warning);
            float right = row.right();
            if (!m_recent[i].clock.empty()) {
                const float cw = renderer.measureText(m_recent[i].clock, 11.0f).width;
                renderer.drawText(m_recent[i].clock, {right - cw, std::round(renderer.calculateTextY(row, 11.0f))}, 11.0f, theme.textMuted);
                right -= cw + 12.0f;
            }
            std::string label = m_recent[i].label;
            const float room = right - (row.x + 16.0f);
            if (renderer.measureText(label, kBodySize).width > room) {
                while (label.size() > 1 && renderer.measureText(label + "\xE2\x80\xA6", kBodySize).width > room)
                    HS::dropLastCharacter(label);  // one whole character, never a split byte
                label += "\xE2\x80\xA6";
            }
            renderer.drawText(label, {row.x + 16.0f, std::round(renderer.calculateTextY(row, kBodySize))}, kBodySize, theme.textPrimary);
            if (i + 1 < m_recent.size()) renderer.fillRect({row.x, row.bottom() - 1.0f, row.width, 1.0f}, theme.borderSubtle);
            ry += kRowH;
        }
    }
    renderer.fillRect({m_dialogRect.x, m_dividerY, m_dialogRect.width, 1.0f}, theme.divider);

    const auto focused = [&](DialogResponse r) { return m_keyboardFocus && responseForFocus(m_focusIndex) == r; };
    if (m_isConfirmMode) {
        HS::drawButton(renderer, m_cancelButtonRect, m_cancelLabel, HS::ButtonKind::Secondary, m_cancelHovered,
                       m_pressedButton == DialogResponse::Cancel, focused(DialogResponse::Cancel));
        HS::drawButton(renderer, m_saveButtonRect, m_confirmLabel, HS::ButtonKind::Primary, m_saveHovered,
                       m_pressedButton == DialogResponse::Confirm, focused(DialogResponse::Confirm));
        return;
    }
    HS::drawButton(renderer, m_dontSaveButtonRect, m_dontSaveLabel, HS::ButtonKind::Danger, m_dontSaveHovered,
                   m_pressedButton == DialogResponse::DontSave, focused(DialogResponse::DontSave));
    HS::drawButton(renderer, m_cancelButtonRect, m_cancelLabel, HS::ButtonKind::Secondary, m_cancelHovered,
                   m_pressedButton == DialogResponse::Cancel, focused(DialogResponse::Cancel));
    if (m_isVersionMode)
        HS::drawButton(renderer, m_saveAsBranchButtonRect, "Save as an alt", HS::ButtonKind::Secondary, m_saveAsBranchHovered,
                       m_pressedButton == DialogResponse::SaveAsBranch, focused(DialogResponse::SaveAsBranch));
    HS::drawButton(renderer, m_saveButtonRect, m_saveLabel, HS::ButtonKind::Primary, m_saveHovered,
                   m_pressedButton == DialogResponse::Save, focused(DialogResponse::Save));
}

bool ConfirmationDialog::onMouseEvent(const AestraUI::NUIMouseEvent& event) {
    if (!m_isVisible) return false;
    calculateLayout();
    const float mouseX = event.position.x, mouseY = event.position.y;

    m_closeHovered = m_closeRect.contains(mouseX, mouseY);
    m_cancelHovered = m_cancelButtonRect.contains(mouseX, mouseY);
    m_dontSaveHovered = !m_isConfirmMode && m_dontSaveButtonRect.contains(mouseX, mouseY);
    m_saveAsBranchHovered = m_isVersionMode && m_saveAsBranchButtonRect.contains(mouseX, mouseY);
    m_saveHovered = m_saveButtonRect.contains(mouseX, mouseY);
    m_dontAskHovered = m_rememberAnswer && m_dontAskRect.contains(mouseX, mouseY);
    // Hovering moves keyboard focus too (in the row's drawn order), so the two never disagree.
    if (m_isConfirmMode) {
        if (m_cancelHovered) m_focusIndex = 0;
        else if (m_saveHovered) m_focusIndex = 1;
    } else if (m_dontSaveHovered) m_focusIndex = 0;
    else if (m_cancelHovered) m_focusIndex = 1;
    else if (m_saveAsBranchHovered) m_focusIndex = 2;
    else if (m_saveHovered) m_focusIndex = m_isVersionMode ? 3 : 2;

    // Arm on press, fire on release on the same button. Both halves are consumed while the dialog is up, so the
    // release can never click through to the app behind once it hides. The close cross and a click outside the
    // sheet both answer Cancel (keep working).
    const bool outside = !m_dialogRect.contains(mouseX, mouseY);
    if (event.button == AestraUI::NUIMouseButton::Left) {
        if (event.pressed) {
            m_dontAskPressed = m_dontAskHovered;
            if (m_saveHovered) m_pressedButton = m_isConfirmMode ? DialogResponse::Confirm : DialogResponse::Save;
            else if (m_saveAsBranchHovered) m_pressedButton = DialogResponse::SaveAsBranch;
            else if (m_dontSaveHovered) m_pressedButton = DialogResponse::DontSave;
            else if (m_cancelHovered || m_closeHovered || outside) m_pressedButton = DialogResponse::Cancel;
            else m_pressedButton = DialogResponse::None;
            return true;
        }
        if (event.released) {
            if (m_dontAskPressed && m_dontAskHovered) m_dontAskTicked = !m_dontAskTicked;
            m_dontAskPressed = false;
            const DialogResponse armed = m_pressedButton;
            m_pressedButton = DialogResponse::None;
            const bool overArmed =
                ((armed == DialogResponse::Save || armed == DialogResponse::Confirm) && m_saveHovered) ||
                (armed == DialogResponse::SaveAsBranch && m_saveAsBranchHovered) ||
                (armed == DialogResponse::DontSave && m_dontSaveHovered) ||
                (armed == DialogResponse::Cancel && (m_cancelHovered || m_closeHovered || outside));
            if (armed != DialogResponse::None && overArmed) handleResponse(armed);
            return true;
        }
    }
    return true; // modal: everything stops here
}

bool ConfirmationDialog::onKeyEvent(const AestraUI::NUIKeyEvent& event) {
    if (!m_isVisible) {
        return false;
    }
    
    if (event.pressed) {
        // Escape = Cancel (regardless of focus).
        if (event.keyCode == AestraUI::NUIKeyCode::Escape) {
            handleResponse(DialogResponse::Cancel);
            return true;
        }

        if (event.keyCode == AestraUI::NUIKeyCode::Space && m_rememberAnswer && !event.repeat) {
            m_dontAskTicked = !m_dontAskTicked;
            return true;
        }

        // Left/Right move the focus highlight across the button row.
        if (event.keyCode == AestraUI::NUIKeyCode::Left) {
            m_keyboardFocus = true;
            const int buttonCount = m_isConfirmMode ? 2 : (m_isVersionMode ? 4 : 3);
            m_focusIndex = (m_focusIndex - 1 + buttonCount) % buttonCount; // wrap left
            return true;
        }
        if (event.keyCode == AestraUI::NUIKeyCode::Right) {
            m_keyboardFocus = true;
            const int buttonCount = m_isConfirmMode ? 2 : (m_isVersionMode ? 4 : 3);
            m_focusIndex = (m_focusIndex + 1) % buttonCount; // wrap right
            return true;
        }

        // Enter/Tab-less activate: fire the focused button.
        if (event.keyCode == AestraUI::NUIKeyCode::Enter) {
            handleResponse(responseForFocus(m_focusIndex));
            return true;
        }
    }

    // Consume all key events while dialog is visible
    return true;
}

} // namespace Aestra

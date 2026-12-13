// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "RecoveryDialog.h"
#include "ConfirmationDialogWrap.h"
#include "../AestraUI/Widgets/HistorySheet.h"
#include "../AestraUI/Widgets/AestraPanelWindow.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "../AestraCore/include/AestraLog.h"
#include "../Panels/VersionsTimeline.h"
#include <algorithm>
#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace Aestra {

RecoveryDialog::RecoveryDialog()
    : m_response(RecoveryResponse::None)
    , m_isVisible(false)
    , m_recoverHovered(false)
    , m_discardHovered(false)
{
    // Own m_isVisible shadows the base flag: start hidden at the base level too, or a never-shown dialog
    // sits in the tree as a full-window, drawn, drop-less cover (drops 'land nowhere').
    setVisible(false);
}

bool RecoveryDialog::detectAutosave(const std::string& autosavePath, std::string& outTimestamp) {
    if (!std::filesystem::exists(autosavePath)) {
        return false;
    }
    
    // Get file modification time
    try {
        auto ftime = std::filesystem::last_write_time(autosavePath);
        auto sctp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
            ftime - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now()
        );
        auto time = std::chrono::system_clock::to_time_t(sctp);
        
        std::tm tm;
#ifdef _WIN32
        localtime_s(&tm, &time);
#else
        localtime_r(&time, &tm);
#endif
        
        std::ostringstream oss;
        oss << std::put_time(&tm, "%Y-%m-%d %H:%M:%S");
        outTimestamp = oss.str();
        
        // Check if file is not empty
        auto fileSize = std::filesystem::file_size(autosavePath);
        if (fileSize == 0) {
            return false;
        }
        
        Log::info("[Recovery] Detected autosave: " + autosavePath + " (" + outTimestamp + ")");
        return true;
    } catch (const std::exception& e) {
        Log::warning("[Recovery] Error checking autosave: " + std::string(e.what()));
        return false;
    }
}

bool RecoveryDialog::detectAutosave(const std::string& autosavePath,
                                    const std::string& recoveryMarkerPath,
                                    const std::string& expectedSessionToken,
                                    std::string& outTimestamp) {
    if (expectedSessionToken.empty()) {
        return false;
    }

    std::ifstream marker(recoveryMarkerPath, std::ios::binary);
    if (!marker.good()) {
        Log::warning("[Recovery] Recovery marker missing; falling back to legacy autosave detection");
        return detectAutosave(autosavePath, outTimestamp);
    }

    std::string markerToken;
    std::getline(marker, markerToken);
    if (marker.fail() && !marker.eof()) {
        Log::warning("[Recovery] Recovery marker unreadable; falling back to legacy autosave detection");
        return detectAutosave(autosavePath, outTimestamp);
    }

    if (markerToken != expectedSessionToken) {
        Log::warning("[Recovery] Recovery marker does not match current session; falling back to legacy autosave detection");
        return detectAutosave(autosavePath, outTimestamp);
    }

    return detectAutosave(autosavePath, outTimestamp);
}

void RecoveryDialog::show(const std::string& autosavePath, ResponseCallback callback, const RecoveryInfo::Info& info) {
    m_autosavePath = autosavePath;
    m_info = info;
    m_altHovered = false;
    m_callback = callback;
    m_response = RecoveryResponse::None;
    m_pressedResponse = RecoveryResponse::None;
    m_isVisible = true;
    
    // Get timestamp
    detectAutosave(autosavePath, m_autosaveTimestamp);
    
    setVisible(true);
    Log::info("[Recovery] Showing recovery dialog");
}

void RecoveryDialog::hide() {
    m_isVisible = false;
    setVisible(false);
}

void RecoveryDialog::setUnfinishedRecordings(std::vector<UnfinishedRecordingRow> rows,
                                             std::function<void(const std::string& partialPath)> onRecover,
                                             std::function<void(const std::string& partialPath)> onDelete) {
    m_unfinishedRows = std::move(rows);
    m_onRecoverRecording = std::move(onRecover);
    m_onDeleteRecording = std::move(onDelete);
    m_pressedRecordingAction = RecordingAction::None;
    m_pressedRecordingPath.clear();
}

// --- The card's words: said plainly, one place each (the layout sizes from them, the paint draws them).
std::string RecoveryDialog::titleText() const {
    return recordingsOnly() ? "An unfinished recording was found" : "Aestra closed unexpectedly";
}
std::string RecoveryDialog::messageText() const {
    if (recordingsOnly()) return "A recording was interrupted before it could be saved.";
    return "Your work is still here. " + (m_info.detail.empty() ? "An autosave was found from " + m_autosaveTimestamp + "." : m_info.detail);
}
std::string RecoveryDialog::captionText() const {
    if (recordingsOnly() || m_info.autosaveMs.empty()) return {};
    return "Autosave " + VersionsTimeline::clockLabel(m_info.autosaveMs.back()) + ", the newest, is the one recovered.";
}
std::string RecoveryDialog::noteText() const {
    if (recordingsOnly()) return "Recover puts the recording on the timeline at the playhead. Delete removes the partial file for good.";
    // A never-saved project has nowhere to keep a rescued copy: starting over deletes the autosaves (owner, 13 Dec 2026:
    // "a destructive action"), so the card says so and the answer is drawn as destructive.
    return m_info.hasVersion ? "Opening the last saved version keeps the autosave as a rescued session, so nothing is thrown away."
                             : "Closing this card recovers the newest autosave. Deleting it starts a new project and can't be undone.";
}
std::string RecoveryDialog::primaryLabel() const {
    if (recordingsOnly()) return "Done";
    return m_info.autosaveMs.empty() ? std::string("Recover newest autosave") : "Recover " + VersionsTimeline::clockLabel(m_info.autosaveMs.back());
}
std::string RecoveryDialog::quietLabel() const { return m_info.hasVersion ? "Open last saved version" : "Delete and start new"; }
/// Starting over without a saved version deletes the autosaves: destructive, so it is drawn red.
static AestraUI::HistorySheet::ButtonKind quietKind(bool hasVersion) {
    return hasVersion ? AestraUI::HistorySheet::ButtonKind::Quiet : AestraUI::HistorySheet::ButtonKind::Danger;
}

AestraUI::NUIRect RecoveryDialog::buttonRect(RecoveryResponse response) {
    calculateLayout();
    switch (response) {
        case RecoveryResponse::Recover: return recordingsOnly() ? m_doneButtonRect : m_recoverButtonRect;
        case RecoveryResponse::RecoverAsAlt: return m_altButtonRect;
        case RecoveryResponse::OpenLastSaved: return m_discardButtonRect;
        case RecoveryResponse::Cancel: return m_closeRect;
        default: return {};
    }
}

void RecoveryDialog::calculateLayout() {
    namespace HS = AestraUI::HistorySheet;
    const auto bounds = getBounds();
    constexpr float kPadX = 24.0f, kTitleSize = 16.0f, kBodySize = 12.0f, kCaptionSize = 11.0f, kRowH = 36.0f;
    const float width = std::min(640.0f, std::max(300.0f, bounds.width - 32.0f));
    // Before the first paint the estimate sizes the card; after it, the renderer's exact wrap does (no bleed).
    const auto lines = [&](const std::vector<std::string>& cached, const std::string& text, float w, float size) {
        return text.empty() ? size_t{0} : cached.empty() ? wrapMessageLines(text, w, size).size() : cached.size();
    };
    const float textW = width - kPadX * 2.0f;
    const float titleH = HS::lineHeight(kTitleSize) * static_cast<float>(std::max<size_t>(1, lines(m_titleLines, titleText(), textW - 32.0f, kTitleSize)));
    const float messageH = 6.0f + HS::lineHeight(kBodySize) * static_cast<float>(lines(m_messageLines, messageText(), textW, kBodySize));
    const bool showLine = !recordingsOnly();
    const size_t captionN = lines(m_captionLines, captionText(), textW, kCaptionSize);
    const float lineH = showLine ? 20.0f + HS::kLineBandH + (captionN ? 10.0f + HS::lineHeight(kCaptionSize) * static_cast<float>(captionN) : 0.0f) : 0.0f;
    const float noteH = 16.0f + HS::lineHeight(kBodySize) * static_cast<float>(lines(m_noteLines, noteText(), textW, kBodySize));
    const float recordingsOverhead = m_unfinishedRows.empty() ? 0.0f : 20.0f + 26.0f;
    const std::vector<HS::Answer> answers = recordingsOnly()
        ? std::vector<HS::Answer>{{"Done", HS::ButtonKind::Primary}}
        : std::vector<HS::Answer>{{primaryLabel(), HS::ButtonKind::Primary}, {"Recover as an alt", HS::ButtonKind::Secondary},
                                  {quietLabel(), quietKind(m_info.hasVersion)}};
    const float footerH = 24.0f + 16.0f + HS::answersHeight(width, answers) + 20.0f;
    const float fixedH = 24.0f + titleH + messageH + lineH + noteH + recordingsOverhead + footerH;
    // Recording rows take what the window can spare; the rest are counted in a line under them.
    const float budget = std::max(0.0f, bounds.height - 32.0f - fixedH);
    m_visibleUnfinishedRows = std::min(m_unfinishedRows.size(), static_cast<size_t>(budget / kRowH));
    const float rowsH = static_cast<float>(m_visibleUnfinishedRows) * kRowH + (m_unfinishedRows.size() > m_visibleUnfinishedRows ? 20.0f : 0.0f);
    const float height = std::min(fixedH + rowsH, std::max(220.0f, bounds.height - 32.0f));
    m_dialogRect = AestraUI::NUIRect(std::round(bounds.x + (bounds.width - width) * 0.5f), std::round(bounds.y + (bounds.height - height) * 0.5f), width, height);
    m_closeRect = HS::closeRect(m_dialogRect);

    m_titleY = m_dialogRect.y + 24.0f;
    m_messageY = m_titleY + titleH + 6.0f;
    float y = m_titleY + titleH + messageH;
    m_lineBand = showLine ? AestraUI::NUIRect{m_dialogRect.x + kPadX, y + 20.0f, textW, HS::kLineBandH} : AestraUI::NUIRect{};
    m_captionY = m_lineBand.bottom() + 10.0f;
    if (showLine) y += lineH;
    m_noteY = y + 16.0f;
    y += noteH;
    m_recordingsTop = y + 20.0f;
    for (size_t i = 0; i < m_unfinishedRows.size(); ++i) {
        auto& row = m_unfinishedRows[i];
        if (i >= m_visibleUnfinishedRows) { row.recoverRect = {}; row.deleteRect = {}; continue; }
        const float rowY = m_recordingsTop + 26.0f + static_cast<float>(i) * kRowH + 4.0f;
        row.deleteRect = AestraUI::NUIRect(m_dialogRect.right() - kPadX - 72.0f, rowY, 72.0f, 28.0f);
        row.recoverRect = AestraUI::NUIRect(row.deleteRect.x - 8.0f - 84.0f, rowY, 84.0f, 28.0f);
    }

    // The answers (HistorySheet::layoutAnswers): the quiet one alone on the left, Recover as an alt and the primary on
    // the right; stacked full width when the window is too narrow for the row, so no button hides another.
    float answersH = 0.0f;
    const auto rects = HS::layoutAnswers(m_dialogRect, m_dialogRect.bottom() - 20.0f, answers, answersH);
    m_dividerY = m_dialogRect.bottom() - 20.0f - answersH - 16.0f;
    if (recordingsOnly()) {
        m_doneButtonRect = rects[0];
        m_recoverButtonRect = m_altButtonRect = m_discardButtonRect = {};
        return;
    }
    m_doneButtonRect = {};
    m_recoverButtonRect = rects[0];
    m_altButtonRect = rects[1];
    m_discardButtonRect = rects[2];
}

void RecoveryDialog::onRender(AestraUI::NUIRenderer& renderer) {
    namespace HS = AestraUI::HistorySheet;
    if (!m_isVisible) return;
    const auto& theme = AestraUI::NUIThemeManager::getInstance().getCurrentTheme();
    constexpr float kPadX = 24.0f, kTitleSize = 16.0f, kBodySize = 12.0f, kCaptionSize = 11.0f;

    // Wrap every line of copy with the renderer, then lay out from it: nothing runs past the card at any window size.
    const float textW = std::min(640.0f, std::max(300.0f, getBounds().width - 32.0f)) - kPadX * 2.0f;
    m_titleLines = HS::wrap(renderer, titleText(), textW - 32.0f, kTitleSize);
    m_messageLines = HS::wrap(renderer, messageText(), textW, kBodySize);
    m_captionLines = captionText().empty() ? std::vector<std::string>{} : HS::wrap(renderer, captionText(), textW, kCaptionSize);
    m_noteLines = HS::wrap(renderer, noteText(), textW, kBodySize);
    calculateLayout();

    HS::drawSheet(renderer, getBounds(), m_dialogRect);
    HS::drawClose(renderer, m_closeRect, m_closeHovered);
    const auto block = [&](const std::vector<std::string>& lines, float y, float size, const AestraUI::NUIColor& color) {
        for (const auto& line : lines) { renderer.drawText(line, {m_dialogRect.x + kPadX, std::round(y)}, size, color); y += HS::lineHeight(size); }
    };
    block(m_titleLines, m_titleY, kTitleSize, theme.textPrimary);
    block(m_messageLines, m_messageY, kBodySize, theme.textSecondary);

    if (!recordingsOnly()) {
        // The same line the Versions panel draws: from the last saved version (or the start), through the autosaves,
        // to where Aestra closed. The newest autosave is the one a recover brings back.
        HS::Line line;
        line.startLabel = m_info.hasVersion ? m_info.lastSavedName + " \xc2\xb7 " + VersionsTimeline::clockLabel(m_info.lastSavedMs)
                                            : std::string("Started");
        line.endIsCrash = true;
        line.endLabel = "Closed";
        const size_t dots = m_info.autosaveMs.size();
        for (size_t i = 0; i < dots; ++i)
            line.points.push_back({0.3f + 0.55f * (dots == 1 ? 1.0f : static_cast<float>(i) / static_cast<float>(dots - 1)),
                                   VersionsTimeline::clockLabel(m_info.autosaveMs[i]), i + 1 == dots});
        HS::drawLine(renderer, m_lineBand, line);
        block(m_captionLines, m_captionY, kCaptionSize, theme.textSecondary);
    }
    block(m_noteLines, m_noteY, kBodySize, theme.textMuted);

    if (!m_unfinishedRows.empty()) {
        renderer.fillCircle({m_dialogRect.x + kPadX + 4.0f, m_recordingsTop + 8.0f}, 4.0f, theme.warning);
        renderer.drawText("Unfinished recordings", {m_dialogRect.x + kPadX + 16.0f, m_recordingsTop}, 13.0f, theme.textPrimary);
        for (size_t i = 0; i < m_visibleUnfinishedRows && i < m_unfinishedRows.size(); ++i) {
            auto& row = m_unfinishedRows[i];
            std::string label = row.label;
            const float room = row.recoverRect.x - 12.0f - (m_dialogRect.x + kPadX);
            while (label.size() > 1 && renderer.measureText(label, kBodySize).width > room) label.pop_back();
            renderer.drawText(label, {m_dialogRect.x + kPadX, std::round(renderer.calculateTextY(row.recoverRect, kBodySize))}, kBodySize, theme.textPrimary);
            HS::drawButton(renderer, row.recoverRect, "Recover", HS::ButtonKind::Secondary, row.recoverHovered,
                           m_pressedRecordingAction == RecordingAction::Recover && m_pressedRecordingPath == row.partialPath);
            HS::drawButton(renderer, row.deleteRect, "Delete", HS::ButtonKind::Danger, row.deleteHovered,
                           m_pressedRecordingAction == RecordingAction::Delete && m_pressedRecordingPath == row.partialPath);
        }
        if (m_unfinishedRows.size() > m_visibleUnfinishedRows)
            renderer.drawText("+" + std::to_string(m_unfinishedRows.size() - m_visibleUnfinishedRows) + " more in the Recordings folder",
                              {m_dialogRect.x + kPadX, m_recordingsTop + 30.0f + static_cast<float>(m_visibleUnfinishedRows) * 36.0f}, 11.0f, theme.textMuted);
    }

    renderer.fillRect({m_dialogRect.x, m_dividerY, m_dialogRect.width, 1.0f}, theme.divider);
    if (recordingsOnly()) {
        HS::drawButton(renderer, m_doneButtonRect, "Done", HS::ButtonKind::Primary, m_doneHovered, m_pressedResponse == RecoveryResponse::Cancel);
        return;
    }
    HS::drawButton(renderer, m_discardButtonRect, quietLabel(), quietKind(m_info.hasVersion), m_discardHovered, m_pressedResponse == RecoveryResponse::OpenLastSaved);
    HS::drawButton(renderer, m_altButtonRect, "Recover as an alt", HS::ButtonKind::Secondary, m_altHovered, m_pressedResponse == RecoveryResponse::RecoverAsAlt);
    HS::drawButton(renderer, m_recoverButtonRect, primaryLabel(), HS::ButtonKind::Primary, m_recoverHovered, m_pressedResponse == RecoveryResponse::Recover);
}

bool RecoveryDialog::onMouseEvent(const AestraUI::NUIMouseEvent& event) {
    if (!m_isVisible) return false;

    // Input may arrive before the first rendered frame or immediately after a
    // resize. Hit-test against current bounds rather than stale/default rects.
    calculateLayout();
    
    float mx = event.position.x;
    float my = event.position.y;
    
    // Update hover states
    const bool recoverHovered = m_recoverButtonRect.contains(mx, my);
    const bool discardHovered = m_discardButtonRect.contains(mx, my);
    const bool altHovered = m_altButtonRect.contains(mx, my);
    bool hoverChanged = recoverHovered != m_recoverHovered || discardHovered != m_discardHovered ||
                        altHovered != m_altHovered || m_doneButtonRect.contains(mx, my) != m_doneHovered;
    m_recoverHovered = recoverHovered;
    m_discardHovered = discardHovered;
    m_altHovered = altHovered;
    m_doneHovered = m_doneButtonRect.contains(mx, my);
    if (m_closeRect.contains(mx, my) != m_closeHovered) hoverChanged = true;
    m_closeHovered = m_closeRect.contains(mx, my);
    for (size_t i = 0; i < m_visibleUnfinishedRows && i < m_unfinishedRows.size(); ++i) {
        auto& row = m_unfinishedRows[i];
        const bool rowRecoverHovered = row.recoverRect.contains(mx, my);
        const bool rowDeleteHovered = row.deleteRect.contains(mx, my);
        if (rowRecoverHovered != row.recoverHovered || rowDeleteHovered != row.deleteHovered)
            hoverChanged = true;
        row.recoverHovered = rowRecoverHovered;
        row.deleteHovered = rowDeleteHovered;
    }
    if (hoverChanged)
        setDirty(true);

    if (event.button == AestraUI::NUIMouseButton::Left) {
        if (event.pressed) {
            for (size_t i = 0; i < m_visibleUnfinishedRows && i < m_unfinishedRows.size(); ++i) {
                auto& row = m_unfinishedRows[i];
                if (row.recoverHovered || row.deleteHovered) {
                    m_pressedRecordingPath = row.partialPath;
                    m_pressedRecordingAction = row.recoverHovered ? RecordingAction::Recover : RecordingAction::Delete;
                    setDirty(true);
                    return true;
                }
            }
            if (recordingsOnly() && (m_doneHovered || m_closeHovered)) {
                m_pressedResponse = RecoveryResponse::Cancel;
                setDirty(true);
                return true;
            }
            // The close cross recovers, like Escape: closing the card never risks the work it found.
            m_pressedResponse = (m_recoverHovered || m_closeHovered) ? RecoveryResponse::Recover
                              : m_altHovered ? RecoveryResponse::RecoverAsAlt
                              : m_discardHovered ? RecoveryResponse::OpenLastSaved
                                                 : RecoveryResponse::None;
            setDirty(true);
            return true;
        }
        if (event.released) {
            if (m_pressedRecordingAction != RecordingAction::None) {
                const std::string path = m_pressedRecordingPath;
                const RecordingAction action = m_pressedRecordingAction;
                m_pressedRecordingPath.clear();
                m_pressedRecordingAction = RecordingAction::None;
                for (auto it = m_unfinishedRows.begin(); it != m_unfinishedRows.end(); ++it) {
                    if (it->partialPath != path)
                        continue;
                    const bool confirmed = action == RecordingAction::Recover ? it->recoverHovered : it->deleteHovered;
                    if (confirmed) {
                        if (action == RecordingAction::Recover && m_onRecoverRecording)
                            m_onRecoverRecording(path);
                        else if (action == RecordingAction::Delete && m_onDeleteRecording)
                            m_onDeleteRecording(path);
                        m_unfinishedRows.erase(it);
                    }
                    break;
                }
                setDirty(true);
                return true;
            }
            if (recordingsOnly() && m_pressedResponse == RecoveryResponse::Cancel) {
                m_pressedResponse = RecoveryResponse::None;
                setDirty(true);
                if (m_doneHovered || m_closeHovered)
                    handleResponse(RecoveryResponse::Cancel);
                return true;
            }
            const RecoveryResponse armed = m_pressedResponse;
            m_pressedResponse = RecoveryResponse::None;
            setDirty(true);
            if ((armed == RecoveryResponse::Recover && (m_recoverHovered || m_closeHovered)) ||
                (armed == RecoveryResponse::RecoverAsAlt && m_altHovered) ||
                (armed == RecoveryResponse::OpenLastSaved && m_discardHovered)) {
                handleResponse(armed);
            }
            return true;
        }
    }
    
    // Block all mouse events when visible
    return true;
}

bool RecoveryDialog::onKeyEvent(const AestraUI::NUIKeyEvent& event) {
    if (!m_isVisible) return false;
    
    if (event.pressed) {
        const RecoveryResponse primary = recordingsOnly() ? RecoveryResponse::Cancel : RecoveryResponse::Recover;
        if (event.keyCode == AestraUI::NUIKeyCode::Escape) {
            // Escape = the safe default (Recover, or Done with recordings only)
            handleResponse(primary);
            return true;
        }
        if (event.keyCode == AestraUI::NUIKeyCode::Enter) {
            // Enter = the primary action
            handleResponse(primary);
            return true;
        }
    }
    
    // Block all key events when visible
    return true;
}

void RecoveryDialog::handleResponse(RecoveryResponse response) {
    m_response = response;
    hide();
    
    if (m_callback) {
        m_callback(response);
    }
}

} // namespace Aestra

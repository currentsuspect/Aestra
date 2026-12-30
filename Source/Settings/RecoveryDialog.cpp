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
#include <cstdio>
#include <ctime>
#include <filesystem>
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
    m_pressedControl = PressedControl::None;
    m_isVisible = true;
    
    // Get timestamp
    detectAutosave(autosavePath, m_autosaveTimestamp);
    
    setVisible(true);
    Log::info("[Recovery] Showing recovery dialog");
}

void RecoveryDialog::setRecordingShape(const std::string& partialPath, std::vector<float> peaks, double seconds) {
    for (auto& row : m_unfinishedRows)
        if (row.partialPath == partialPath) { row.peaks = std::move(peaks); row.seconds = seconds; setDirty(true); return; }
}

void RecoveryDialog::stopPreview() {
    for (const auto& row : m_unfinishedRows)
        if (m_preview.isPlaying && m_preview.isPlaying(row.partialPath) && m_preview.stop) { m_preview.stop(); return; }
}

void RecoveryDialog::hide() {
    stopPreview();  // a recording you were listening to stops with the card
    m_isVisible = false;
    setVisible(false);
}

void RecoveryDialog::setUnfinishedRecordings(std::vector<UnfinishedRecordingRow> rows,
                                             std::function<void(const std::string& partialPath)> onRecover,
                                             std::function<bool(const std::string& partialPath)> onDelete) {
    m_unfinishedRows = std::move(rows);
    // The length shows under the name (and the section already says "Unfinished recordings"), so the name says which
    // track and when: "track_1_take_20261214_003516_491_0.wav.partial" reads "Track 1 · recorded 00:35".
    for (auto& row : m_unfinishedRows) {
        const std::string file = std::filesystem::path(row.partialPath).filename().string();
        int track = 0, ymd = 0, hms = 0;
        if (std::sscanf(file.c_str(), "track_%d_take_%8d_%6d", &track, &ymd, &hms) == 3) {
            char name[64];
            std::snprintf(name, sizeof name, "Track %d \xC2\xB7 recorded %02d:%02d", track, hms / 10000, (hms / 100) % 100);
            row.label = name;
        }
    }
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
    return "Your work is still here. " + (m_info.detail.empty() ? "An autosave was found." : m_info.detail);
}
std::string RecoveryDialog::captionText() const {
    if (recordingsOnly() || m_info.autosaveMs.empty()) return {};
    // The loader takes the newest autosave that opens cleanly, so the words must not promise one file by time.
    return "Recovering opens the newest autosave that loads cleanly (the newest is " +
           VersionsTimeline::clockLabel(m_info.autosaveMs.back()) + ").";
}
std::string RecoveryDialog::noteText() const {
    if (recordingsOnly()) return "Recover puts the recording on the timeline at the playhead. Delete removes the partial file for good.";
    // A saved project — versioned or merely saved to disk — has somewhere to keep a rescued copy, so the answer is not
    // destructive and says so. Only a genuinely untitled project deletes its autosaves (owner, 13 Dec 2026).
    if (m_info.hasVersion || m_info.savedToDisk)
        return "Opening the last saved project keeps the autosave as a rescued session, so nothing is thrown away.";
    return "Closing this card recovers the newest autosave that loads cleanly. Deleting it starts a new project and can't be undone.";
}
std::string RecoveryDialog::primaryLabel() const {
    if (recordingsOnly()) return "Done";
    // No timestamp on the answer: if the newest file is corrupt the loader falls back, and the button must
    // not have promised that file. Which file actually loaded is the loader's to report.
    return "Recover autosave";
}
std::string RecoveryDialog::quietLabel() const {
    if (m_info.hasVersion) return "Open last saved version";
    // Saved to disk, never versioned: there is a project to go back to, so this is not "start new" (#1309).
    return m_info.savedToDisk ? "Open the saved project" : "Delete and start new";
}
/// Starting over with nothing saved deletes the autosaves: destructive, so it is drawn red.
static AestraUI::HistorySheet::ButtonKind quietKind(bool saved) {
    return saved ? AestraUI::HistorySheet::ButtonKind::Quiet : AestraUI::HistorySheet::ButtonKind::Danger;
}
/// Whether a saved project exists to fall back to, versioned or not.
static bool hasSavedProject(const RecoveryInfo::Info& info) { return info.hasVersion || info.savedToDisk; }

std::string RecoveryDialog::answerLabel(RecoveryResponse response) const {
    switch (response) {
        case RecoveryResponse::Recover: return recordingsOnly() ? "Done" : primaryLabel();
        case RecoveryResponse::RecoverAsAlt: return "Recover as an alt";
        case RecoveryResponse::OpenLastSaved: return quietLabel();
        default: return {};
    }
}

bool RecoveryDialog::answerIsDestructive(RecoveryResponse response) const {
    return response == RecoveryResponse::OpenLastSaved &&
           quietKind(hasSavedProject(m_info)) == AestraUI::HistorySheet::ButtonKind::Danger;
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
    constexpr float kPadX = 24.0f, kTitleSize = 16.0f, kBodySize = 12.0f, kCaptionSize = 11.0f, kRowH = 44.0f;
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
    const float noteH = 16.0f + HS::lineHeight(kBodySize) * static_cast<float>(lines(m_noteLines, noteText(), textW, kBodySize));
    const float recordingsOverhead = m_unfinishedRows.empty() ? 0.0f : 20.0f + 26.0f;
    const std::vector<HS::Answer> answers = recordingsOnly()
        ? std::vector<HS::Answer>{{"Done", HS::ButtonKind::Primary}}
        : std::vector<HS::Answer>{{primaryLabel(), HS::ButtonKind::Primary}, {"Recover as an alt", HS::ButtonKind::Secondary},
                                  {quietLabel(), quietKind(hasSavedProject(m_info))}};
    const float footerH = 24.0f + 16.0f + HS::answersHeight(width, answers) + 20.0f;
    // The footer is reserved first, then the body spends what is left in priority order: the note (what the
    // answers do), the history line, the recordings heading, the caption, and only then recording rows. At
    // 400x300 every section used to be placed anyway and the caption landed on top of the stacked answers.
    const float captionH = captionN ? 10.0f + HS::lineHeight(kCaptionSize) * static_cast<float>(captionN) : 0.0f;
    const float lineOnlyH = showLine ? 20.0f + HS::kLineBandH : 0.0f;
    const float availH = std::max(220.0f, bounds.height - 32.0f);
    float remaining = availH - footerH - 24.0f - titleH - messageH;
    const auto take = [&remaining](float h) {
        if (h > remaining) return false;
        remaining -= h;
        return true;
    };
    m_showNote = take(noteH);
    m_showLine = showLine && take(lineOnlyH);
    m_showRecordingsHeading = !m_unfinishedRows.empty() && take(recordingsOverhead);
    m_showCaption = m_showLine && captionH > 0.0f && take(captionH);
    // Recording rows take what the window can spare; the rest are counted in a line under them.
    m_visibleUnfinishedRows =
        m_showRecordingsHeading ? std::min(m_unfinishedRows.size(), static_cast<size_t>(std::max(0.0f, remaining) / kRowH)) : 0;
    const float rowsUsedH = static_cast<float>(m_visibleUnfinishedRows) * kRowH;
    const float rowsH = rowsUsedH +
                        (m_showRecordingsHeading && m_unfinishedRows.size() > m_visibleUnfinishedRows && remaining - rowsUsedH >= 20.0f ? 20.0f : 0.0f);
    const float contentH = 24.0f + titleH + messageH + (m_showNote ? noteH : 0.0f) + (m_showLine ? lineOnlyH : 0.0f) +
                           (m_showCaption ? captionH : 0.0f) + (m_showRecordingsHeading ? recordingsOverhead : 0.0f) + rowsH + footerH;
    const float height = std::min(contentH, availH);
    m_dialogRect = AestraUI::NUIRect(std::round(bounds.x + (bounds.width - width) * 0.5f), std::round(bounds.y + (bounds.height - height) * 0.5f), width, height);
    m_closeRect = HS::closeRect(m_dialogRect);

    m_titleY = m_dialogRect.y + 24.0f;
    m_messageY = m_titleY + titleH + 6.0f;
    float y = m_titleY + titleH + messageH;
    m_lineBand = m_showLine ? AestraUI::NUIRect{m_dialogRect.x + kPadX, y + 20.0f, textW, HS::kLineBandH} : AestraUI::NUIRect{};
    m_captionY = m_lineBand.bottom() + 10.0f;
    if (m_showLine) y += lineOnlyH + (m_showCaption ? captionH : 0.0f);
    m_noteY = y + 16.0f;
    if (m_showNote) y += noteH;
    m_recordingsTop = y + 20.0f;
    for (size_t i = 0; i < m_unfinishedRows.size(); ++i) {
        auto& row = m_unfinishedRows[i];
        if (i >= m_visibleUnfinishedRows) { row.recoverRect = {}; row.deleteRect = {}; continue; }
        const float rowY = m_recordingsTop + 26.0f + static_cast<float>(i) * kRowH + 8.0f;
        row.deleteRect = AestraUI::NUIRect(m_dialogRect.right() - kPadX - 72.0f, rowY, 72.0f, 28.0f);
        row.recoverRect = AestraUI::NUIRect(row.deleteRect.x - 8.0f - 84.0f, rowY, 84.0f, 28.0f);
        row.playRect = AestraUI::NUIRect(m_dialogRect.x + kPadX, rowY, 28.0f, 28.0f);
        // The waveform takes the room between the name and the answers; it gives way first on a narrow card.
        const float waveX = m_dialogRect.x + kPadX + 36.0f + 150.0f;
        const float waveW = row.recoverRect.x - 12.0f - waveX;
        row.waveRect = waveW >= 60.0f ? AestraUI::NUIRect(waveX, rowY + 2.0f, waveW, 24.0f) : AestraUI::NUIRect{};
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

    if (!recordingsOnly() && m_showLine) {
        // The same line the Versions panel draws: from the last saved version (or the start), through the autosaves,
        // to where Aestra closed. A recover brings back the newest autosave that loads cleanly.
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
        if (m_showCaption) block(m_captionLines, m_captionY, kCaptionSize, theme.textSecondary);
    }
    if (m_showNote) block(m_noteLines, m_noteY, kBodySize, theme.textMuted);

    if (!m_unfinishedRows.empty() && m_showRecordingsHeading) {
        renderer.fillCircle({m_dialogRect.x + kPadX + 4.0f, m_recordingsTop + 8.0f}, 4.0f, theme.warning);
        renderer.drawText("Unfinished recordings", {m_dialogRect.x + kPadX + 16.0f, m_recordingsTop}, 13.0f, theme.textPrimary);
        bool anyPlaying = false;
        for (size_t i = 0; i < m_visibleUnfinishedRows && i < m_unfinishedRows.size(); ++i) {
            auto& row = m_unfinishedRows[i];
            const bool playing = m_preview.isPlaying && m_preview.isPlaying(row.partialPath);
            anyPlaying = anyPlaying || playing;
            // Play / stop: a filled circle, the accent while it plays.
            const AestraUI::NUIPoint c{row.playRect.x + 14.0f, row.playRect.y + 14.0f};
            if (AestraUI::Skin::dark() && playing) AestraUI::Depth::lightKey(renderer, {c.x - 14.0f, c.y - 14.0f, 28.0f, 28.0f}, 14.0f);
            else if (AestraUI::Skin::dark()) AestraUI::Depth::key(renderer, {c.x - 14.0f, c.y - 14.0f, 28.0f, 28.0f}, 14.0f, row.playHovered);
            else renderer.fillCircle(c, 14.0f, playing ? theme.primary : (row.playHovered ? theme.surfaceRaised : theme.surfaceTertiary));
            const AestraUI::NUIColor ink = playing ? theme.textOnPrimary : theme.textPrimary;
            if (playing) {
                renderer.fillRect({c.x - 4.5f, c.y - 4.5f, 9.0f, 9.0f}, ink);
            } else {
                for (int col = 0; col < 9; ++col) {  // a play triangle, a column at a time
                    const float half = 5.5f * (1.0f - static_cast<float>(col) / 9.0f);
                    renderer.fillRect({c.x - 3.0f + static_cast<float>(col), c.y - half, 1.0f, half * 2.0f}, ink);
                }
            }
            // The name and its length, stacked beside the button.
            const float textX = row.playRect.right() + 8.0f;
            const float textRight = row.waveRect.width > 0.0f ? row.waveRect.x - 12.0f : row.recoverRect.x - 12.0f;
            // The name shortens with an ellipsis, never mid-word without one (no bleed).
            std::string label = row.label;
            if (renderer.measureText(label, kBodySize).width > textRight - textX) {
                while (label.size() > 1 && renderer.measureText(label + "\xE2\x80\xA6", kBodySize).width > textRight - textX)
                    HS::dropLastCharacter(label);  // whole characters, never a split sequence
                label += "\xE2\x80\xA6";
            }
            renderer.drawText(label, {textX, row.playRect.y - 1.0f}, kBodySize, theme.textPrimary);
            if (row.seconds > 0.0) {
                const int total = static_cast<int>(row.seconds + 0.5);
                char len[16];
                std::snprintf(len, sizeof len, "%d:%02d", total / 60, total % 60);
                renderer.drawText(len, {textX, row.playRect.y + 15.0f}, 10.5f, theme.textMuted);
            }
            // The shape: bars from the peaks, the played part in the accent, a playhead while it plays.
            if (row.waveRect.width > 0.0f) {
                const auto& w = row.waveRect;
                if (AestraUI::Skin::dark()) AestraUI::Depth::bed(renderer, w, 6.0f);
                else renderer.fillRect(w, theme.timelineBed);
                const double at = playing && m_preview.position && row.seconds > 0.0 ? m_preview.position() / row.seconds : 0.0;
                const float headX = w.x + w.width * static_cast<float>(std::clamp(at, 0.0, 1.0));
                if (!row.peaks.empty()) {
                    const float step = w.width / static_cast<float>(row.peaks.size());
                    for (size_t k = 0; k < row.peaks.size(); ++k) {
                        const float h = std::max(1.0f, row.peaks[k] * (w.height - 4.0f));
                        const float x = w.x + step * static_cast<float>(k);
                        renderer.fillRect({x, w.y + (w.height - h) * 0.5f, std::max(1.0f, step - 1.0f), h},
                                          playing && x < headX ? theme.primary : theme.textMuted);
                    }
                }
                // The preview decoder holds only part of a long take: shade what it cannot play, so the
                // waveform never promises audio a click cannot reach.
                const double playable = m_preview.playableSeconds ? m_preview.playableSeconds(row.partialPath) : 0.0;
                if (playable > 0.0 && row.seconds > 0.0 && playable < row.seconds) {
                    const float boundaryX = w.x + w.width * static_cast<float>(playable / row.seconds);
                    renderer.fillRect({boundaryX, w.y, w.right() - boundaryX, w.height}, theme.timelineBed.withAlpha(0.62f));
                    renderer.fillRect({boundaryX - 0.5f, w.y, 1.0f, w.height}, theme.textMuted.withAlpha(0.7f));
                }
                if (playing) renderer.fillRect({std::round(headX) - 1.0f, w.y, 2.0f, w.height}, theme.textPrimary);
            }
            HS::drawButton(renderer, row.recoverRect, "Recover", HS::ButtonKind::Secondary, row.recoverHovered,
                           m_pressedRecordingAction == RecordingAction::Recover && m_pressedRecordingPath == row.partialPath);
            HS::drawButton(renderer, row.deleteRect, "Delete", HS::ButtonKind::Danger, row.deleteHovered,
                           m_pressedRecordingAction == RecordingAction::Delete && m_pressedRecordingPath == row.partialPath);
        }
        if (anyPlaying) setDirty(true);  // the playhead moves
        if (m_showRecordingsHeading && m_unfinishedRows.size() > m_visibleUnfinishedRows)
            renderer.drawText("+" + std::to_string(m_unfinishedRows.size() - m_visibleUnfinishedRows) + " more in the Recordings folder",
                              {m_dialogRect.x + kPadX, m_recordingsTop + 30.0f + static_cast<float>(m_visibleUnfinishedRows) * 44.0f}, 11.0f, theme.textMuted);
    }

    renderer.fillRect({m_dialogRect.x, m_dividerY, m_dialogRect.width, 1.0f}, theme.divider);
    if (recordingsOnly()) {
        HS::drawButton(renderer, m_doneButtonRect, "Done", HS::ButtonKind::Primary, m_doneHovered, m_pressedControl == PressedControl::Done);
        return;
    }
    HS::drawButton(renderer, m_discardButtonRect, quietLabel(), quietKind(hasSavedProject(m_info)), m_discardHovered, m_pressedControl == PressedControl::OpenLastSaved);
    HS::drawButton(renderer, m_altButtonRect, "Recover as an alt", HS::ButtonKind::Secondary, m_altHovered, m_pressedControl == PressedControl::RecoverAsAlt);
    HS::drawButton(renderer, m_recoverButtonRect, primaryLabel(), HS::ButtonKind::Primary, m_recoverHovered, m_pressedControl == PressedControl::Recover);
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
        const bool playHovered = row.playRect.contains(mx, my);
        if (playHovered != row.playHovered) hoverChanged = true;
        row.playHovered = playHovered;
    }
    if (hoverChanged)
        setDirty(true);

    if (event.button == AestraUI::NUIMouseButton::Left) {
        if (event.pressed) {
            // Listening never answers the card: play/stop, or jump to a point on the waveform.
            for (size_t i = 0; i < m_visibleUnfinishedRows && i < m_unfinishedRows.size(); ++i) {
                auto& row = m_unfinishedRows[i];
                if (row.playHovered && m_preview.toggle) {
                    m_preview.toggle(row.partialPath);
                    setDirty(true);
                    return true;
                }
                if (row.waveRect.width > 0.0f && row.waveRect.contains(mx, my) && m_preview.playFrom && row.seconds > 0.0) {
                    double clicked = row.seconds * std::clamp((mx - row.waveRect.x) / row.waveRect.width, 0.0f, 1.0f);
                    // Never seek past what the preview holds: the shaded tail is not playable audio.
                    const double playable = m_preview.playableSeconds ? m_preview.playableSeconds(row.partialPath) : 0.0;
                    if (playable > 0.0) clicked = std::min(clicked, playable);
                    m_preview.playFrom(row.partialPath, clicked);
                    setDirty(true);
                    return true;
                }
            }
            for (size_t i = 0; i < m_visibleUnfinishedRows && i < m_unfinishedRows.size(); ++i) {
                auto& row = m_unfinishedRows[i];
                if (row.recoverHovered || row.deleteHovered) {
                    m_pressedRecordingPath = row.partialPath;
                    m_pressedRecordingAction = row.recoverHovered ? RecordingAction::Recover : RecordingAction::Delete;
                    setDirty(true);
                    return true;
                }
            }
            if (recordingsOnly()) {
                m_pressedControl = m_doneHovered ? PressedControl::Done
                                 : m_closeHovered ? PressedControl::Close
                                                  : PressedControl::None;
                m_pressedResponse = m_pressedControl == PressedControl::None ? RecoveryResponse::None : RecoveryResponse::Cancel;
                setDirty(true);
                return true;
            }
            // The close cross recovers, like Escape: closing the card never risks the work it found. Which
            // control took the press is remembered separately, so dragging onto Recover cannot fire it.
            m_pressedControl = m_recoverHovered ? PressedControl::Recover
                               : m_closeHovered ? PressedControl::Close
                               : m_altHovered ? PressedControl::RecoverAsAlt
                               : m_discardHovered ? PressedControl::OpenLastSaved
                                                  : PressedControl::None;
            m_pressedResponse = (m_pressedControl == PressedControl::Recover || m_pressedControl == PressedControl::Close)
                                    ? RecoveryResponse::Recover
                                : m_pressedControl == PressedControl::RecoverAsAlt ? RecoveryResponse::RecoverAsAlt
                                : m_pressedControl == PressedControl::OpenLastSaved ? RecoveryResponse::OpenLastSaved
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
                        if (m_preview.isPlaying && m_preview.isPlaying(path) && m_preview.stop) m_preview.stop();
                        bool gone = true;
                        if (action == RecordingAction::Recover && m_onRecoverRecording)
                            m_onRecoverRecording(path);
                        else if (action == RecordingAction::Delete) {
                            // The row goes only when the file does: a decode still holding the WAV open can
                            // make the removal fail (Windows), and erasing anyway would hide a recording
                            // that is still on disk.
                            gone = m_onDeleteRecording && m_onDeleteRecording(path);
                            if (!gone)
                                Log::warning("[Recovery] Could not delete recording; keeping its row: " + path);
                        }
                        if (gone) m_unfinishedRows.erase(it);
                    }
                    break;
                }
                setDirty(true);
                return true;
            }
            if (recordingsOnly()) {
                const PressedControl control = m_pressedControl;
                m_pressedControl = PressedControl::None;
                m_pressedResponse = RecoveryResponse::None;
                setDirty(true);
                if ((control == PressedControl::Done && m_doneHovered) ||
                    (control == PressedControl::Close && m_closeHovered))
                    handleResponse(RecoveryResponse::Cancel);
                return true;
            }
            // Release must land on the control that took the press: the close cross and Recover share a
            // response, so cross-press → drag → Recover-release (or the Done mirror above) cancels, not fires.
            const PressedControl control = m_pressedControl;
            m_pressedControl = PressedControl::None;
            m_pressedResponse = RecoveryResponse::None;
            setDirty(true);
            RecoveryResponse fire = RecoveryResponse::None;
            if (control == PressedControl::Recover && m_recoverHovered) fire = RecoveryResponse::Recover;
            else if (control == PressedControl::Close && m_closeHovered) fire = RecoveryResponse::Recover;
            else if (control == PressedControl::RecoverAsAlt && m_altHovered) fire = RecoveryResponse::RecoverAsAlt;
            else if (control == PressedControl::OpenLastSaved && m_discardHovered) fire = RecoveryResponse::OpenLastSaved;
            if (fire != RecoveryResponse::None) handleResponse(fire);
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

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "MissingAssetsDialog.h"
#include "../Components/TextFit.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Widgets/HistorySheet.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "../AestraCore/include/AestraLog.h"

#include <algorithm>

namespace Aestra {

namespace {
/// What separates folders in this path. A path from the root is Linux or macOS, where a backslash can be part of a name.
const char* separatorsOf(const std::string& path) {
    return !path.empty() && path.front() == '/' ? "/" : "/\\";
}

/// The end of a folder's path, whole folders only: ".../Loops/Drum_Loops" says where to look, "/home/name/Docu..." does not.
std::string folderTail(AestraUI::NUIRenderer& renderer, const std::string& folder, float size, float room) {
    if (renderer.measureText(folder, size).width <= room) return folder;
    std::string best;
    for (size_t at = folder.find_last_of(separatorsOf(folder)); at != std::string::npos && at > 0; at = folder.find_last_of(separatorsOf(folder), at - 1)) {
        const std::string tail = "..." + folder.substr(at);
        if (renderer.measureText(tail, size).width > room) break;
        best = tail;
    }
    return best.empty() ? AestraUI::ellipsizeMiddle(renderer, folder.substr(folder.find_last_of(separatorsOf(folder)) + 1), size, room) : best;
}

constexpr float DIALOG_WIDTH = 520.0f;
constexpr float TITLE_H = 34.0f;
constexpr float SUMMARY_H = 22.0f;
constexpr float HINT_H = 20.0f;
constexpr float ROW_H = 26.0f;
constexpr float BUTTON_W = 78.0f;
constexpr float FOOTER_H = 48.0f;
constexpr float MAX_ROWS = 6.0f;

std::string countOf(size_t n, const char* one, const char* many) {
    return std::to_string(n) + (n == 1 ? one : many);
}
} // namespace

MissingAssetsDialog::Copy MissingAssetsDialog::describe(const std::vector<MissingEntry>& entries) {
    const size_t changed = static_cast<size_t>(
        std::count_if(entries.begin(), entries.end(), [](const MissingEntry& e) { return e.changed; }));
    const size_t missing = entries.size() - changed;
    Copy c;
    if (changed == 0) {
        c.title = "Missing audio files";
        c.summary = countOf(missing, " audio file is missing from this project.",
                            " audio files are missing from this project.");
        c.hint = "Affected clips play silent until their file is relinked.";
        c.dismiss = "Keep placeholders";
    } else if (missing == 0) {
        c.title = "Changed audio files";
        c.summary = countOf(changed, " audio file changed since you saved.", " audio files changed since you saved.");
        c.hint = "Their clips play the files as they are now. Relink to the ones you saved with.";
        c.dismiss = "Keep as they are";
    } else {
        c.title = "Audio files to check";
        c.summary = countOf(missing, " missing, ", " missing, ") +
                    countOf(changed, " changed since you saved.", " changed since you saved.");
        c.hint = "Missing files play silent and changed ones play as they are now, until relinked.";
        c.dismiss = "Keep as they are";
    }
    return c;
}

std::string MissingAssetsDialog::rowStatus(const MissingEntry& entry, bool mismatched) {
    if (mismatched)
        return "Doesn't match what you saved";
    return entry.changed ? "Changed since you saved" : "Missing";
}

void MissingAssetsDialog::show(std::vector<MissingEntry> entries, DismissedCallback onDismissed) {
    m_entries = std::move(entries);
    m_onDismissed = std::move(onDismissed);
    m_lastRequested.clear();
    m_failedPaths.clear();
    m_mismatchPicks.clear();
    // New session: any relink worker from a previous session is stale on
    // arrival, even if it kept the dialog alive via shared_ptr.
    ++m_generation;
    m_hoveredRow = -1;
    m_pressedRow = -1;
    m_dismissHovered = false;
    m_dismissPressed = false;
    m_isVisible = true;
    setVisible(true);
    Log::warning("[MissingAssets] Dialog shown with " + std::to_string(m_entries.size()) + " missing asset(s)");
}

void MissingAssetsDialog::hide() {
    m_isVisible = false;
    setVisible(false);
}

void MissingAssetsDialog::endSession() {
    ++m_generation; // a relink still running for the old list drops its answer on arrival
    m_entries.clear();
    m_rowRects.clear();
    m_mismatchPicks.clear();
    m_failedPaths.clear();
    m_lastRequested.clear();
    m_pressedRow = -1;
    m_pressedUseAnyway = false;
    m_dismissPressed = false;
    m_hoveredRow = -1;
    hide();
}

void MissingAssetsDialog::markRelinked(const std::string& storedPath) {
    auto it = std::remove_if(m_entries.begin(), m_entries.end(),
                             [&storedPath](const MissingEntry& e) { return e.storedPath == storedPath; });
    if (it == m_entries.end()) {
        return;
    }
    m_entries.erase(it, m_entries.end());
    // A press still held refers to a row by its place in the list, and the list just changed: drop it rather than
    // let its release act on whichever row now sits there (#264).
    m_pressedRow = -1;
    m_pressedUseAnyway = false;
    m_lastRequested.clear();
    m_failedPaths.erase(storedPath);
    m_mismatchPicks.erase(storedPath);
    setDirty(true);
    if (m_entries.empty()) {
        Log::info("[MissingAssets] All missing assets relinked; closing dialog");
        handleDismiss();
    }
}

void MissingAssetsDialog::markRelinkFailed(const std::string& storedPath) {
    // Tag the failed row: a failed relink (undecodable pick, path taken,
    // empty decode) leaves the source as the retryable placeholder it was,
    // and lastRequestedPath() names the entry it happened to.
    m_lastRequested = storedPath;
    m_failedPaths.insert(storedPath);
    setDirty(true);
}

void MissingAssetsDialog::markMismatch(const std::string& storedPath, const std::string& pickedPath) {
    // A Use anyway held for the earlier pick must not take this new one on release (#264).
    m_pressedRow = -1;
    m_pressedUseAnyway = false;
    m_lastRequested = storedPath;
    m_failedPaths.erase(storedPath);
    m_mismatchPicks[storedPath] = pickedPath;
    setDirty(true);
}

void MissingAssetsDialog::calculateLayout() {
    auto bounds = getBounds();
    const auto& theme = AestraUI::NUIThemeManager::getInstance().getCurrentTheme();

    const float visibleRows = std::min<float>(static_cast<float>(m_entries.size()), MAX_ROWS);
    const float dialogHeight =
        TITLE_H + SUMMARY_H + HINT_H + visibleRows * ROW_H + FOOTER_H + theme.spacingM;

    const float dialogX = (bounds.width - DIALOG_WIDTH) * 0.5f;
    const float dialogY = (bounds.height - dialogHeight) * 0.5f;
    m_dialogRect = AestraUI::NUIRect(dialogX, dialogY, DIALOG_WIDTH, dialogHeight);

    const float contentX = dialogX + theme.spacingM;
    const float contentW = DIALOG_WIDTH - theme.spacingM * 2.0f;

    m_rowRects.clear();
    m_rowRects.reserve(m_entries.size());
    float rowY = dialogY + TITLE_H + SUMMARY_H + HINT_H;
    for (size_t i = 0; i < m_entries.size() && static_cast<float>(i) < MAX_ROWS; ++i) {
        // A row whose last pick did not match gets "Use anyway" beside Relink, so choosing another file stays one
        // click.
        const bool mismatched = isMismatched(m_entries[i].storedPath);
        const float buttons = mismatched ? BUTTON_W * 2.0f + theme.spacingS : BUTTON_W;
        m_rowRects.push_back(RowRects{
            AestraUI::NUIRect(contentX, rowY, contentW - buttons - theme.spacingS, ROW_H - 4.0f),
            AestraUI::NUIRect(contentX + contentW - BUTTON_W, rowY, BUTTON_W, ROW_H - 4.0f),
            mismatched ? AestraUI::NUIRect(contentX + contentW - buttons, rowY, BUTTON_W, ROW_H - 4.0f)
                       : AestraUI::NUIRect(),
        });
        rowY += ROW_H;
    }

    const float buttonHeight = theme.layout.dialogActionHeight;
    m_dismissButtonRect = AestraUI::NUIRect(
        dialogX + (DIALOG_WIDTH - 180.0f) * 0.5f, dialogY + dialogHeight - buttonHeight - theme.spacingM, 180.0f,
        buttonHeight);
}

void MissingAssetsDialog::onRender(AestraUI::NUIRenderer& renderer) {
    if (!m_isVisible) return;

    calculateLayout();

    auto bounds = getBounds();
    const auto& theme = AestraUI::NUIThemeManager::getInstance().getCurrentTheme();

    namespace HS = AestraUI::HistorySheet;
    const bool skin = AestraUI::Skin::dark();
    if (skin) {
        HS::drawSheet(renderer, bounds, m_dialogRect);
    } else {
    renderer.fillRect(AestraUI::NUIRect(0, 0, bounds.width, bounds.height), theme.overlay);
    renderer.fillRoundedRect(m_dialogRect, theme.radiusL, theme.backgroundSecondary); // a dialog is a card (Design Spec, Dialog)
    renderer.strokeRoundedRect(m_dialogRect, theme.radiusL, theme.layout.dividerWidth, theme.borderStrong);
    }

    const float contentX = m_dialogRect.x + theme.spacingM;
    const float contentW = DIALOG_WIDTH - theme.spacingM * 2.0f;

    const Copy copy = describe(m_entries);
    float y = m_dialogRect.y + theme.spacingS;
    renderer.drawText(copy.title, AestraUI::NUIPoint(contentX, y), theme.fontSizeXL, theme.textPrimary);
    y = m_dialogRect.y + TITLE_H;
    renderer.drawText(copy.summary, AestraUI::NUIPoint(contentX, y), theme.fontSizeM, theme.textSecondary);
    y += SUMMARY_H;
    renderer.drawText(copy.hint, AestraUI::NUIPoint(contentX, y), theme.fontSizeS, theme.textMuted);

    for (size_t i = 0; i < m_entries.size() && static_cast<float>(i) < MAX_ROWS; ++i) {
        const auto& row = m_rowRects[i];
        const bool hovered = (static_cast<int>(i) == m_hoveredRow);
        const bool failed = m_failedPaths.count(m_entries[i].storedPath) != 0;
        if (skin) {
            AestraUI::Depth::listRow(renderer, row.pathRect, false, hovered);
        } else if (hovered) {
            renderer.fillRoundedRect(row.pathRect, theme.radiusS, theme.hover.withAlpha(0.35f));
        }
        // The file's name first, then as much of its folder as fits: a whole path ran under the button and out of the
        // box.
        const std::string& path = m_entries[i].storedPath;
        // The row's state at its right end: what is wrong with this file, in the colour of how much it matters.
        const bool mismatched = isMismatched(path);
        const std::string status = rowStatus(m_entries[i], mismatched);
        const float statusW = renderer.measureText(status, theme.fontSizeS).width;
        renderer.drawText(status, {row.pathRect.right() - statusW - 4.0f, row.pathRect.y + 3.0f}, theme.fontSizeS,
                          mismatched ? theme.error : (m_entries[i].changed ? theme.warning : theme.textMuted));
        const size_t slash =
            path.find_last_of(separatorsOf(path)); // a song from another system keeps its own separators
        const float textX = row.pathRect.x + 4.0f, textY = row.pathRect.y + 3.0f,
                    room = row.pathRect.width - 12.0f - statusW - 12.0f;
        const std::string name = AestraUI::ellipsizeMiddle(
            renderer, slash == std::string::npos ? path : path.substr(slash + 1), theme.fontSizeS, room);
        renderer.drawText(name, {textX, textY}, theme.fontSizeS, failed ? theme.error : theme.textPrimary);
        const float used = renderer.measureText(name, theme.fontSizeS).width + 12.0f;
        if (slash != std::string::npos && slash > 0 && room - used > 60.0f)
            renderer.drawText(folderTail(renderer, path.substr(0, slash), theme.fontSizeS, room - used), {textX + used, textY},
                              theme.fontSizeS, theme.textMuted);

        const bool pressed = (static_cast<int>(i) == m_pressedRow);
        if (skin) {
            HS::drawButton(renderer, row.buttonRect, failed ? "Retry..." : "Relink...", HS::ButtonKind::Secondary, hovered, pressed);
            continue;
        }
        const auto buttonBg = pressed ? theme.primaryPressed : (hovered ? theme.primaryHover : theme.primary);
        renderer.fillRoundedRect(row.buttonRect, theme.radiusS, buttonBg);
        renderer.drawTextCentered(failed ? "Retry..." : "Relink...", row.buttonRect, theme.fontSizeS,
                                  theme.textOnPrimary);
        if (mismatched) { // knowingly taking a file that is not the one saved: a plain button, not the primary one
            renderer.fillRoundedRect(row.useAnywayRect, theme.radiusS, theme.buttonBgDefault);
            renderer.strokeRoundedRect(row.useAnywayRect, theme.radiusS, theme.layout.dividerWidth, theme.borderStrong);
            renderer.drawTextCentered("Use anyway", row.useAnywayRect, theme.fontSizeS, theme.textSecondary);
        }
    }

    if (m_entries.size() > static_cast<std::size_t>(MAX_ROWS)) {
        renderer.drawText("...and " + std::to_string(m_entries.size() - static_cast<std::size_t>(MAX_ROWS)) +
                              " more. Relink the ones above; they share folders.",
                          AestraUI::NUIPoint(contentX, m_dialogRect.bottom() - FOOTER_H - theme.spacingS),
                          theme.fontSizeS, theme.textMuted);
    }

    if (skin) return HS::drawButton(renderer, m_dismissButtonRect, "Keep placeholders", HS::ButtonKind::Secondary, m_dismissHovered, m_dismissPressed);
    const auto dismissBg = m_dismissPressed ? theme.pressed : (m_dismissHovered ? theme.hover : theme.buttonBgDefault);
    renderer.fillRoundedRect(m_dismissButtonRect, theme.radiusM, dismissBg);
    renderer.strokeRoundedRect(m_dismissButtonRect, theme.radiusM, theme.layout.dividerWidth, theme.borderStrong);
    renderer.drawTextCentered(copy.dismiss, m_dismissButtonRect, theme.fontSizeM, theme.textSecondary);
}

bool MissingAssetsDialog::onMouseEvent(const AestraUI::NUIMouseEvent& event) {
    if (!m_isVisible) return false;

    calculateLayout();

    const float mx = event.position.x;
    const float my = event.position.y;

    int hoveredRow = -1;
    for (size_t i = 0; i < m_rowRects.size(); ++i) {
        if (m_rowRects[i].buttonRect.contains(mx, my) || m_rowRects[i].pathRect.contains(mx, my) ||
            m_rowRects[i].useAnywayRect.contains(mx, my)) {
            hoveredRow = static_cast<int>(i);
            break;
        }
    }
    const bool dismissHovered = m_dismissButtonRect.contains(mx, my);
    if (hoveredRow != m_hoveredRow || dismissHovered != m_dismissHovered) {
        m_hoveredRow = hoveredRow;
        m_dismissHovered = dismissHovered;
        setDirty(true);
    }

    if (event.button == AestraUI::NUIMouseButton::Left) {
        if (event.pressed) {
            const RowRects* row = hoveredRow >= 0 ? &m_rowRects[static_cast<std::size_t>(hoveredRow)] : nullptr;
            m_pressedUseAnyway = row && row->useAnywayRect.contains(mx, my);
            m_pressedRow = row && (row->buttonRect.contains(mx, my) || m_pressedUseAnyway) ? hoveredRow : -1;
            m_dismissPressed = dismissHovered;
            setDirty(true);
            return true;
        }
        if (event.released) {
            const int armedRow = m_pressedRow;
            const bool armedDismiss = m_dismissPressed;
            const bool armedUseAnyway = m_pressedUseAnyway;
            m_pressedRow = -1;
            m_pressedUseAnyway = false;
            m_dismissPressed = false;
            setDirty(true);
            const bool onArmedRow = armedRow >= 0 && armedRow < static_cast<int>(m_entries.size());
            if (onArmedRow && armedUseAnyway &&
                m_rowRects[static_cast<std::size_t>(armedRow)].useAnywayRect.contains(mx, my)) {
                // The user takes the file they picked, knowing it is not the one saved: hand it back to relink as is.
                MissingEntry entry = m_entries[static_cast<std::size_t>(armedRow)];
                const auto pick = m_mismatchPicks.find(entry.storedPath);
                if (pick != m_mismatchPicks.end() && m_relinkRequested) {
                    entry.acceptPath = pick->second;
                    if (m_relinkRequested(entry))
                        m_lastRequested = entry.storedPath;
                }
            } else if (onArmedRow && !armedUseAnyway &&
                       m_rowRects[static_cast<std::size_t>(armedRow)].buttonRect.contains(mx, my)) {
                // A new attempt clears the failed tag once the app takes it; the outcome tags it again. An unanswered
                // mismatch stays until the new pick comes back, so a cancel or a busy app keeps "Use anyway" (#264).
                const std::string stored = m_entries[static_cast<std::size_t>(armedRow)].storedPath;
                if (m_relinkRequested && m_relinkRequested(m_entries[static_cast<std::size_t>(armedRow)])) {
                    m_lastRequested = stored;
                    m_failedPaths.erase(stored);
                }
            } else if (armedDismiss && dismissHovered) {
                handleDismiss();
            }
            return true;
        }
    }

    // Modal: block everything else while visible.
    return true;
}

bool MissingAssetsDialog::onKeyEvent(const AestraUI::NUIKeyEvent& event) {
    if (!m_isVisible) return false;

    if (event.pressed && event.keyCode == AestraUI::NUIKeyCode::Escape) {
        // Escape = keep placeholders (the non-destructive default).
        handleDismiss();
    }
    // Block all key events while visible.
    return true;
}

void MissingAssetsDialog::handleDismiss() {
    const std::size_t stillMissing = m_entries.size();
    // Dismissal ends the session: in-flight relink workers must drop their
    // completions on arrival (Escape = keep placeholders, and a later show()
    // starts a session whose same-path rows must not be touched by them).
    ++m_generation;
    hide();
    if (m_onDismissed) {
        m_onDismissed(stillMissing);
    }
}

} // namespace Aestra

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "../AestraUI/Core/NUIComponent.h"
#include "../AestraUI/Widgets/NUICoreWidgets.h"
#include "../../AestraAudio/include/Models/ClipSource.h"

#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Aestra {

/**
 * @brief Modal report for audio assets that went missing or moved (T-7, C-004).
 *
 * Shown after a project load when the serializer reported missing assets. The
 * project still loads — affected sources stay as retryable placeholders and
 * their clips play silent — and this dialog makes that loud instead of a log
 * line, with a per-file relink path: the app hosts the native file picker and
 * the engine rebind (relinkSource + attachBuffer); the dialog only tracks
 * which entries are still missing.
 */
class MissingAssetsDialog : public AestraUI::NUIComponent {
public:
    /// One missing project asset. sourceId is the loaded (unloaded-buffer)
    /// source to rebind; invalid means no source matched the stored path.
    /// changed: the file is there but is not the one the project was saved with (#264); its clips play it as it is.
    /// acceptPath: set only on the entry "Use anyway" hands back, the file the user chose knowing it does not match.
    struct MissingEntry {
        std::string storedPath;
        Aestra::Audio::ClipSourceID sourceId;
        bool changed = false;
        std::string acceptPath;
    };

    /// The words the dialog shows for a list, kept apart from drawing so they can be checked.
    struct Copy {
        std::string title;
        std::string summary;
        std::string hint;
        std::string dismiss;
    };
    static Copy describe(const std::vector<MissingEntry>& entries);
    /// The short state at the end of a row: "Missing", "Changed since you saved", or, after a relink to a file that
    /// does not match what the project was saved with, "Doesn't match what you saved".
    static std::string rowStatus(const MissingEntry& entry, bool mismatched);

    /// Asks the app to relink an entry. Answers false when the app did not take the request, for example while
    /// another relink is still running, so the row keeps what it showed.
    using RelinkRequestedCallback = std::function<bool(const MissingEntry&)>;
    using DismissedCallback = std::function<void(std::size_t stillMissing)>;

    MissingAssetsDialog() {
        // Own m_isVisible shadows the base flag: start hidden at the base level too.
        setVisible(false);
    }
    ~MissingAssetsDialog() override = default;

    // NUIComponent interface
    void onRender(AestraUI::NUIRenderer& renderer) override;
    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override;
    bool onKeyEvent(const AestraUI::NUIKeyEvent& event) override;

    void show(std::vector<MissingEntry> entries, DismissedCallback onDismissed);
    void hide();
    /// Ends this list for good when another project opens: its rows, picks and any relink still running are dropped,
    /// so nothing from the last project can change the new one (#264).
    void endSession();
    bool isDialogVisible() const { return m_isVisible; }

    /// Session generation: bumped on every show() and every dismiss, so
    /// late-arriving relink completions can tell a stale session (user
    /// dismissed, new project loaded) from the live one.
    uint64_t generation() const { return m_generation; }

    /// Fired when the user asks to relink an entry; the app opens the native
    /// picker and performs the engine rebind, then reports the outcome back.
    void setRelinkRequestedCallback(RelinkRequestedCallback callback) { m_relinkRequested = std::move(callback); }

    /// Drop a row after a successful relink; closes the dialog when the last
    /// one goes. A failed relink stays listed and renders failed (retryable).
    void markRelinked(const std::string& storedPath);
    void markRelinkFailed(const std::string& storedPath);
    /// The file picked for @p storedPath is not the one the project was saved with. Nothing was relinked: the row
    /// says so and offers "Use anyway" for @p pickedPath, or Relink to choose another (#264).
    void markMismatch(const std::string& storedPath, const std::string& pickedPath);
    bool isMismatched(const std::string& storedPath) const { return m_mismatchPicks.count(storedPath) != 0; }

    /// Entry the user most recently asked to relink (used to tag "failed").
    std::string lastRequestedPath() const { return m_lastRequested; }

private:
    struct RowRects {
        AestraUI::NUIRect pathRect;
        AestraUI::NUIRect buttonRect;
        AestraUI::NUIRect useAnywayRect; ///< only on a row whose last pick did not match; empty otherwise
    };

    void calculateLayout();
    void handleDismiss();

    std::vector<MissingEntry> m_entries;
    std::vector<RowRects> m_rowRects;
    AestraUI::NUIRect m_dialogRect;
    AestraUI::NUIRect m_dismissButtonRect;
    std::string m_lastRequested;
    // Stored paths whose last relink attempt failed (undecodable pick, taken
    // path, empty decode). Failed rows stay listed for retry and render
    // visibly failed; cleared on retry, success, or a fresh show().
    std::unordered_set<std::string> m_failedPaths;
    // Stored path -> the file picked for it that did not match the project's fingerprint, awaiting "Use anyway".
    std::unordered_map<std::string, std::string> m_mismatchPicks;
    // Session generation for stale-completion rejection (see generation()).
    uint64_t m_generation{0};
    int m_hoveredRow{-1};
    bool m_dismissHovered{false};
    bool m_dismissPressed{false};
    int m_pressedRow{-1};
    bool m_pressedUseAnyway{false}; ///< the press on m_pressedRow is on its "Use anyway", not its Relink
    bool m_isVisible{false};

    RelinkRequestedCallback m_relinkRequested;
    DismissedCallback m_onDismissed;
};

} // namespace Aestra

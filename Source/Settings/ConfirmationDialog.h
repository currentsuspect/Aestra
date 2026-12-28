// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIComponent.h"
#include "NUICoreWidgets.h"
#include "HistorySheet.h"
#include <functional>
#include <string>
#include <vector>

namespace Aestra {

/**
 * @brief Dialog response options for user confirmation
 */
enum class DialogResponse {
    None,       // Dialog not yet answered
    Save,       // User chose to save
    DontSave,   // User chose to discard changes
    Cancel,     // User cancelled the action
    Confirm,    // User confirmed a generic destructive action
    SaveAsBranch // User chose to keep the work as a new version on a new branch (Versions switch)
};

/**
 * @brief Confirmation dialog for unsaved changes prompt
 * 
 * Displays a modal dialog with three options:
 * - Save: Save changes and proceed
 * - Don't Save: Discard changes and proceed
 * - Cancel: Return to the application
 */
class ConfirmationDialog : public AestraUI::NUIComponent {
public:
    using ResponseCallback = std::function<void(DialogResponse)>;
    
    ConfirmationDialog();
    ~ConfirmationDialog() override = default;
    
    // NUIComponent interface
    void onRender(AestraUI::NUIRenderer& renderer) override;
    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override;
    bool onKeyEvent(const AestraUI::NUIKeyEvent& event) override;
    
    /**
     * @brief Show the dialog with a custom message
     * @param title Dialog title (e.g., "Unsaved Changes")
     * @param message Dialog message (e.g., "Do you want to save before closing?")
     * @param callback Function called with user's response
     */
    void show(const std::string& title, const std::string& message, ResponseCallback callback);

    /**
     * @brief Show a generic two-button confirm dialog
     * @param title Dialog title (e.g., "Delete Lane")
     * @param message Dialog message (e.g., "This lane still contains 3 clips...")
     * @param confirmLabel Label of the primary action button (e.g., "Delete Lane")
     * @param callback Function called with user's response (Confirm or Cancel)
     */
    void showConfirm(const std::string& title, const std::string& message, const std::string& confirmLabel,
                     ResponseCallback callback);
    /// Adds a "Don't ask me again" box to the confirm being shown (call right after showConfirm). @p remember runs
    /// when the user confirms with the box ticked; cancelling remembers nothing. Space ticks it too.
    void offerDontAskAgain(std::function<void()> remember);
    AestraUI::NUIRect dontAskAgainRect() { calculateLayout(); return m_dontAskRect; }
    bool dontAskAgainTicked() const { return m_dontAskTicked; }

    /**
     * @brief Show the four-answer version switch prompt (SPEC-017 scope 5)
     *
     * - Save: write the working state into the open version, then switch
     * - Save as an alt: keep it as a new version on a new branch, then switch
     * - Discard: switch without saving
     * - Cancel: stay where you are (also Escape and a click outside)
     */
    void showVersionSwitch(const std::string& title, const std::string& message, ResponseCallback callback);
    
    /**
     * @brief Hide the dialog
     */
    void hide();
    
    /**
     * @brief Check if dialog is currently visible
     */
    bool isDialogVisible() const { return m_isVisible; }
    
    /**
     * @brief Get the last response (None if dialog still open)
     */
    DialogResponse getResponse() const { return m_response; }

    /// One unsaved step as the close prompt lists it.
    struct HistoryStep {
        std::string label;
        std::string clock;  ///< "20:46", empty when unknown
    };
    /// The history line under the sentence (canvas 9DiuPEuniZKskvFKSMqJQJ): the unsaved steps ending at now, and the
    /// last few listed by name. Set before show(); hide() clears it. Unsaved prompts only.
    void setHistory(AestraUI::HistorySheet::Line line, std::vector<HistoryStep> recentNewestFirst);
    /// The words on the three answers (defaults: "Don't save", "Keep working", "Save").
    void setLabels(const std::string& dontSave, const std::string& cancel, const std::string& save);
    /// Where an answer's button is, laid out for the current bounds (tests click these, not copied geometry).
    AestraUI::NUIRect buttonRect(DialogResponse response);
    /// Where the i-th listed history row is drawn, or an empty rect when it does not fit (tests check the list
    /// never runs under the answers).
    AestraUI::NUIRect historyRowRect(size_t i);
    
private:
    std::string m_title;
    std::string m_message;
    ResponseCallback m_callback;
    DialogResponse m_response;
    bool m_isVisible;
    bool m_isConfirmMode{false};
    std::string m_confirmLabel{"Delete"};
    bool m_isVersionMode{false};
    
    std::string m_dontSaveLabel{"Don't save"};
    std::string m_cancelLabel{"Keep working"};
    std::string m_saveLabel{"Save"};
    bool m_hasHistory{false};
    AestraUI::HistorySheet::Line m_line;
    std::vector<HistoryStep> m_recent;
    // Wrapped with the renderer at the last paint (no bleed); layout reuses them for hit tests.
    std::vector<std::string> m_titleLines;
    AestraUI::NUIRect m_closeRect;
    AestraUI::NUIRect m_lineBand;
    float m_titleY{0.0f};
    float m_messageY{0.0f};
    float m_listY{0.0f};
    float m_dividerY{0.0f};
    /// History rows that fit between the line and the footer. A short window clamps the sheet, so the
    /// prose list must not run under the answers; the count itself is already in the message.
    size_t m_visibleRecent{0};
    bool m_closeHovered{false};
    std::function<void()> m_rememberAnswer; ///< set only while a "Don't ask me again" box is offered
    bool m_dontAskTicked{false};
    bool m_dontAskHovered{false};
    bool m_dontAskPressed{false};
    AestraUI::NUIRect m_dontAskRect;
    bool m_keyboardFocus{false};  ///< the focus ring shows only after Left/Right, never as a resting outline

    // Button hover states
    bool m_saveHovered;
    bool m_dontSaveHovered;
    bool m_saveAsBranchHovered;
    bool m_cancelHovered;

    // Keyboard focus across the button row (0 = Cancel, 1 = Don't Save, 2 = Save; 4 buttons in version mode).
    // Left/Right move it; Enter activates the focused button.
    int m_focusIndex{2};
    // Button the mouse press landed on; the response fires on release so the
    // matching release is consumed too (no click-through to the app behind).
    DialogResponse m_pressedButton{DialogResponse::None};

    // Button rectangles (calculated during render)
    AestraUI::NUIRect m_saveButtonRect;
    AestraUI::NUIRect m_dontSaveButtonRect;
    AestraUI::NUIRect m_saveAsBranchButtonRect;
    AestraUI::NUIRect m_cancelButtonRect;
    AestraUI::NUIRect m_dialogRect;
    float m_messageCentreY = 0.0f; // the message line (and its dot) centre on this
    std::vector<std::string> m_messageLines; // wrapped/paragraphed message lines

    void handleResponse(DialogResponse response);
    void calculateLayout();
    // Maps a focus index / response to its button rect and vice-versa.
    DialogResponse responseForFocus(int index) const;
};

} // namespace Aestra

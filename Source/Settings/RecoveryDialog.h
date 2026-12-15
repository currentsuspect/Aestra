// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "../AestraUI/Core/NUIComponent.h"
#include "../AestraUI/Widgets/NUICoreWidgets.h"
#include "../Core/RecoveryInfo.h"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace Aestra {

/**
 * @brief Response options for the recovery dialog
 */
enum class RecoveryResponse {
    None,       // Dialog not yet answered
    Recover,        // User chose to recover the newest autosave
    RecoverAsAlt,   // Recover it and keep it as an alt, leaving the saved branch as it was
    OpenLastSaved,  // Open the last saved version; the autosave is kept as a rescued session, not thrown away
    Discard,        // Delete the autosave and start fresh (no longer offered by the card; kept for callers)
    Cancel          // User cancelled (continue with autosave loaded silently)
};

/**
 * @brief Recovery dialog shown on startup when autosave is detected
 * 
 * Prompts the user with options to:
 * - Recover: Load the autosave file
 * - Discard: Delete autosave and start with empty project
 */
class RecoveryDialog : public AestraUI::NUIComponent {
public:
    using ResponseCallback = std::function<void(RecoveryResponse)>;
    
    RecoveryDialog();
    ~RecoveryDialog() override = default;
    
    // NUIComponent interface
    void onRender(AestraUI::NUIRenderer& renderer) override;
    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override;
    bool onKeyEvent(const AestraUI::NUIKeyEvent& event) override;
    
    /**
     * @brief Show the dialog with autosave info
     * @param autosavePath Path to the detected autosave file
     * @param callback Function called with user's response
     */
    void show(const std::string& autosavePath, ResponseCallback callback, const RecoveryInfo::Info& info = {});

    struct UnfinishedRecordingRow {
        std::string partialPath;
        std::string label;
        AestraUI::NUIRect recoverRect;
        AestraUI::NUIRect deleteRect;
        bool recoverHovered{false};
        bool deleteHovered{false};
        // Listen before you decide (owner, 13 Dec 2026): play the recording right here, see its shape, jump in it.
        std::vector<float> peaks;      ///< 0..1, filled by setRecordingShape (read on a worker)
        double seconds{0.0};
        AestraUI::NUIRect playRect;
        AestraUI::NUIRect waveRect;
        bool playHovered{false};
    };
    /// How the card plays a recording: the app's preview engine, one at a time. All optional.
    struct RecordingPreview {
        std::function<bool(const std::string& partialPath)> toggle;    ///< play, or stop if it is playing; true when playing after
        std::function<bool(const std::string& partialPath)> isPlaying;
        std::function<double()> position;                              ///< seconds into the one playing
        std::function<void(const std::string& partialPath, double seconds)> playFrom;
        /// Seconds of @p partialPath the preview actually holds (0 when unknown/not decoded): the card marks
        /// the rest of the waveform unplayable and never seeks into it.
        std::function<double(const std::string& partialPath)> playableSeconds;
        std::function<void()> stop;
    };
    void setRecordingPreview(RecordingPreview preview) { m_preview = std::move(preview); }
    /// The recording's waveform and length, once a worker has read them (UI thread).
    void setRecordingShape(const std::string& partialPath, std::vector<float> peaks, double seconds);
    /// Where recording @p index's play button and waveform are, laid out for the current bounds (for tests).
    AestraUI::NUIRect recordingPlayRect(size_t index) { calculateLayout(); return index < m_unfinishedRows.size() ? m_unfinishedRows[index].playRect : AestraUI::NUIRect{}; }
    AestraUI::NUIRect recordingWaveRect(size_t index) { calculateLayout(); return index < m_unfinishedRows.size() ? m_unfinishedRows[index].waveRect : AestraUI::NUIRect{}; }
    AestraUI::NUIRect recordingDeleteRect(size_t index) { calculateLayout(); return index < m_unfinishedRows.size() ? m_unfinishedRows[index].deleteRect : AestraUI::NUIRect{}; }
    /// How many unfinished recordings the card lists (tests: a failed delete keeps its row).
    size_t unfinishedRecordingCount() const { return m_unfinishedRows.size(); }

    void setUnfinishedRecordings(std::vector<UnfinishedRecordingRow> rows,
                                 std::function<void(const std::string& partialPath)> onRecover,
                                 /// Reports whether the file is actually gone: the row is erased only then.
                                 std::function<bool(const std::string& partialPath)> onDelete);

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
    RecoveryResponse getResponse() const { return m_response; }

    /// Where an answer's button is, laid out for the current bounds (tests click these, not copied geometry).
    /// RecoveryResponse::Cancel is the close cross.
    AestraUI::NUIRect buttonRect(RecoveryResponse response);
    /// How an answer reads, and whether it is drawn as destructive (tests check the words, not copied strings).
    std::string answerLabel(RecoveryResponse response) const;
    bool answerIsDestructive(RecoveryResponse response) const;
    
    /**
     * @brief Check if an autosave file exists and return info
     * @param autosavePath Path to check
     * @return True if autosave exists and is valid
     */
    static bool detectAutosave(const std::string& autosavePath, std::string& outTimestamp);
    static bool detectAutosave(const std::string& autosavePath,
                               const std::string& recoveryMarkerPath,
                               const std::string& expectedSessionToken,
                               std::string& outTimestamp);
    
private:
    std::string m_autosavePath;
    std::string m_autosaveTimestamp;
    ResponseCallback m_callback;
    RecoveryResponse m_response;
    bool m_isVisible;
    
    // Button hover states
    bool m_recoverHovered;
    bool m_discardHovered;
    bool m_altHovered{false};
    RecoveryInfo::Info m_info;
    RecoveryResponse m_pressedResponse{RecoveryResponse::None};
    /// The control that took the press, kept apart from the response it would trigger: the close cross and
    /// Recover share a response, so releasing over the other one must not fire it.
    enum class PressedControl { None, Recover, RecoverAsAlt, OpenLastSaved, Close, Done };
    PressedControl m_pressedControl{PressedControl::None};
    
    // Button rectangles (calculated during render)
    AestraUI::NUIRect m_recoverButtonRect;
    AestraUI::NUIRect m_discardButtonRect;  // "Open last saved version"
    AestraUI::NUIRect m_altButtonRect;
    AestraUI::NUIRect m_dialogRect;

    enum class RecordingAction { None, Recover, Delete };

    std::vector<UnfinishedRecordingRow> m_unfinishedRows;
    size_t m_visibleUnfinishedRows{0};
    float m_recordingsTop{0.0f};
    std::function<void(const std::string& partialPath)> m_onRecoverRecording;
    std::function<bool(const std::string& partialPath)> m_onDeleteRecording;
    std::string m_pressedRecordingPath;
    RecordingAction m_pressedRecordingAction{RecordingAction::None};
    AestraUI::NUIRect m_doneButtonRect;
    bool m_doneHovered{false};
    RecordingPreview m_preview;
    void stopPreview();
    // The shared history sheet (HistorySheet.h): close cross, the line, copy wrapped at the last paint (no bleed).
    AestraUI::NUIRect m_closeRect;
    bool m_closeHovered{false};
    AestraUI::NUIRect m_lineBand;
    std::vector<std::string> m_titleLines, m_messageLines, m_captionLines, m_noteLines;
    float m_titleY{0.0f}, m_messageY{0.0f}, m_captionY{0.0f}, m_noteY{0.0f}, m_dividerY{0.0f};
    /// Which body sections the height budget kept (a short window drops the caption, then the line, before
    /// it ever lets copy reach the answers).
    bool m_showLine{true};
    bool m_showCaption{true};
    bool m_showNote{true};
    bool m_showRecordingsHeading{true};
    std::string titleText() const;
    std::string messageText() const;
    std::string captionText() const;
    std::string noteText() const;
    std::string primaryLabel() const;
    std::string quietLabel() const;

    bool recordingsOnly() const { return m_autosavePath.empty() && !m_unfinishedRows.empty(); }

    void handleResponse(RecoveryResponse response);
    void calculateLayout();
};

} // namespace Aestra

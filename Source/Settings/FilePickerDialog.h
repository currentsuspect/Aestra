// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "InAppFilePicker.h"
#include "ModalSheet.h"

#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace AestraUI {
class NUIIcon;
class NUITextInput;
}

namespace Aestra {

/**
 * @brief Aestra's own file picker (owner, 16 Dec 2026: picking a MIDI file or a sound should not send you out of
 * Aestra). The same sheet as File > Open: places on the left, the folder's contents on the right, search at the top,
 * the main button at the bottom right. A sound plays from its start each time you click it (a double click too) or
 * arrow onto it, so you hear it before you pick it; only the buttons or Enter pick. What it lists and what Enter or the main button hands back are FilePicking's rules; this only draws them.
 *
 * Browse… stays, as in File > Open, for a file somewhere the places don't reach.
 */
class FilePickerDialog : public ModalSheet {
public:
    FilePickerDialog();
    ~FilePickerDialog() override = default;

    void onRender(AestraUI::NUIRenderer& renderer) override;
    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override;
    bool onKeyEvent(const AestraUI::NUIKeyEvent& event) override;
    bool onCharacter(unsigned int codepoint, AestraUI::NUIModifiers modifiers = AestraUI::NUIModifiers::None) override;
    bool isDialogVisible() const override { return m_isVisible; }

    /// Show the sheet for @p request. A request made while it is up replaces the one before (that one is cancelled).
    void open(FilePickerRequest request);
    /// Close without picking (Esc).
    void cancel();

    /// The places on the left, asked for each time the sheet opens (the project's folder moves with the project).
    void setPlacesProvider(std::function<std::vector<FilePicking::Place>()> provider) { m_placesProvider = std::move(provider); }
    /// Play a sound (one voice: a new one replaces the last) and stop it. Without these, sounds don't play.
    void setOnAudition(std::function<void(const std::string& path)> cb) { m_onAudition = std::move(cb); }
    void setOnStopAudition(std::function<void()> cb) { m_onStopAudition = std::move(cb); }
    /// Whether the sound it last played is still playing (it stops by itself at its end or its time limit). Without
    /// it, a sound counts as playing until it is stopped here.
    void setIsAuditioning(std::function<bool()> cb) { m_isAuditioning = std::move(cb); }

    // For tests and screenshots.
    const std::string& currentFolder() const { return m_dir; }
    const std::vector<FilePicking::Entry>& rows() const { return m_rows; }
    int selectedRow() const { return m_selected; }
    const std::string& auditioning() const { return m_playing; }
    std::string typedName() const;
    const std::string& saveNote() const { return m_saveNote; }
    bool getRowCenter(size_t row, AestraUI::NUIPoint& out);

private:
    void finish(bool picked, const std::string& path, bool notify = true);
    void setFolder(const std::string& dir);
    void goUp();
    void rebuild();
    void select(int row, bool audition);
    void audition(const FilePicking::Entry& entry);
    void stopAudition();
    void syncAudition();   ///< forget a sound that has stopped by itself, so the next click or Space plays it again
    void activate();       ///< Enter / double click
    void pressMain();      ///< the main button
    void pressSound();     ///< a folder picker's second button ("Load this sound"): hands back the chosen sound
    void pressSave();      ///< saving: the folder you are in plus the typed name; asks once before replacing a file
    bool saving() const { return m_request.save; }
    void ensureSelectionVisible();
    void calculateLayout();
    const FilePicking::Entry* selectedEntry() const;

    bool m_isVisible{false};
    FilePickerRequest m_request;
    std::vector<FilePicking::Place> m_places;
    std::string m_dir, m_home;
    std::string m_query;
    std::vector<FilePicking::Entry> m_all;   ///< the folder's rows for this kind
    std::vector<FilePicking::Entry> m_rows;  ///< after the search
    std::map<FilePicking::Kind, std::string> m_lastFolder;  ///< where each kind of picker was last (this session)
    std::string m_playing;
    /// The play mark at the left of a sound: a small filled triangle drawn from an SVG (owner, 17 Dec 2026), made once.
    std::shared_ptr<AestraUI::NUIIcon> m_playIcon;
    int m_selected{-1}, m_hovered{-1}, m_hoveredPlace{-1}, m_scroll{0};
    bool m_hoveredUp{false}, m_hoveredBrowse{false}, m_hoveredMain{false}, m_hoveredClose{false}, m_hoveredSound{false};
    int m_lastClickedRow{-1};
    std::chrono::steady_clock::time_point m_lastClickTime{};

    std::shared_ptr<AestraUI::NUITextInput> m_search;
    std::shared_ptr<AestraUI::NUITextInput> m_name;  ///< saving: the file's name
    std::string m_saveNote;      ///< saving: why Save did nothing yet (no name, a file is already there)
    std::string m_replaceTarget; ///< saving: the file a second press of Save replaces
    std::string m_chosenFile;    ///< saving: the file chosen from the list, saved to exactly while its name is unedited
    std::string m_chosenShown;   ///< saving: the name the field showed for m_chosenFile
    std::function<std::vector<FilePicking::Place>()> m_placesProvider;
    std::function<void(const std::string&)> m_onAudition;
    std::function<void()> m_onStopAudition;
    std::function<bool()> m_isAuditioning;

    // Layout, recalculated for render and hit testing.
    AestraUI::NUIRect m_dialogRect, m_closeRect, m_searchRect, m_listRect, m_pathRect, m_upRect, m_noteRect;
    AestraUI::NUIRect m_mainRect, m_soundRect, m_browseRect, m_nameRect;
    float m_footerH = 72.0f;  ///< the footer, taller when a narrow window stacks the buttons
    std::vector<AestraUI::NUIRect> m_placeRects;
    std::vector<AestraUI::NUIRect> m_rowRects;  ///< visible rows; index = row - m_scroll
    int m_visibleRows{1};
    bool m_followSelection{false};  ///< scroll the selection into view at the next layout (not after a wheel scroll)
    int m_followedRows{-1};          ///< m_visibleRows the last time the selection was scrolled into view
};

} // namespace Aestra

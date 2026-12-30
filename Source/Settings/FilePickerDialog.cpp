// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "FilePickerDialog.h"
#include "../../AestraUI/Core/NUIAppIcons.h"

#include "../AestraUI/Base/NUIIcon.h"
#include "../AestraUI/Base/NUITextInput.h"
#include "../AestraUI/Graphics/NUIDepth.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "../AestraUI/Widgets/HistorySheet.h"
#include "../Components/TextFit.h"
#include "../Core/AuditionFiles.h"
#include "../Core/PathText.h"
#include "ProjectBrowserModel.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <system_error>

namespace Aestra {
namespace {

// The same sheet as File > Open (ProjectBrowserDialog), so the two read as one Aestra window.
constexpr float DIALOG_W = 840.0f;
constexpr float DIALOG_H = 568.0f;
constexpr float HEADER_H = 72.0f;
constexpr float FOOTER_H = 72.0f;
constexpr float RAIL_W = 220.0f;
constexpr float LIST_HEAD_H = 36.0f;
constexpr float NOTE_H = 30.0f;
constexpr float ROW_H = 40.0f;
constexpr float PLACE_H = 34.0f;
constexpr float GLYPH_W = 28.0f;  ///< the play/stop mark at the left of a sound
/// The play mark: one filled triangle, nothing else (owner, 17 Dec 2026: a minimal SVG with fill, not lines drawn by hand).
constexpr const char* kPlaySvg = AestraUI::Icons::kPlay;

std::string mainLabel(const FilePickerRequest& r) {
    if (!r.actionLabel.empty()) return r.actionLabel;
    return r.save ? "Save" : "Open";
}

std::string homeDirectory() {
#if defined(_WIN32)
    const char* home = std::getenv("USERPROFILE");
#else
    const char* home = std::getenv("HOME");
#endif
    return home && *home ? std::string(home) : std::string();
}

bool isSound(const FilePickerRequest& r, const FilePicking::Entry& e) { return FilePicking::isSoundRow(r.kind, !r.soundLabel.empty(), e); }

/// One line under the list that says how the picker works, in a producer's words. Hearing a sound never picks it.
std::string hintFor(const FilePickerRequest& r) {
    if (!r.hint.empty()) return r.hint;
    switch (r.kind) {
    case FilePicking::Kind::Audio: return "Click a sound to hear it from the start. It is used only when you press " + mainLabel(r) + ".";
    case FilePicking::Kind::Midi: return "Double-click a MIDI file, or choose it and press the button.";
    case FilePicking::Kind::Folder: return "Open a folder to look inside, or choose it and press the button.";
    case FilePicking::Kind::Project: return "Double-click a project, or choose it and press the button.";
    }
    return "";
}

} // namespace

FilePickerDialog::FilePickerDialog() {
    setVisible(false);
    m_home = homeDirectory();

    m_search = std::make_shared<AestraUI::NUITextInput>();
    m_search->setVisible(false);
    m_search->setPlaceholderText("Search this folder");
    m_search->setBackgroundVisible(false);
    m_search->setBorderWidth(0.0f);
    m_search->setJustification(AestraUI::NUITextInput::Justification::Left);
    m_search->setOnTextChange([this](const std::string& query) {
        m_query = query;
        m_selected = -1;
        m_lastClickedRow = -1;
        m_scroll = 0;
        m_rows = FilePicking::filter(m_all, m_query);
        setDirty(true);
    });
    addChild(m_search);

    m_name = std::make_shared<AestraUI::NUITextInput>();
    m_name->setVisible(false);
    m_name->setPlaceholderText("Name");
    m_name->setBackgroundVisible(false);
    m_name->setBorderWidth(0.0f);
    m_name->setJustification(AestraUI::NUITextInput::Justification::Left);
    m_name->setOnTextChange([this](const std::string&) {
        m_saveNote.clear();
        m_replaceTarget.clear();  // a new name needs its own "press again to replace"
        setDirty(true);
    });
    addChild(m_name);
}

std::string FilePickerDialog::typedName() const { return m_name ? m_name->getText() : std::string(); }

void FilePickerDialog::open(FilePickerRequest request) {
    // The earlier request is cancelled, never left hanging. It hears so only once this one is in place, so a cancel
    // that opens the picker again replaces this request through the same path, and no request goes unanswered.
    FilePickerRequest replaced;
    const bool replacing = m_isVisible;
    if (replacing) {
        stopAudition();
        if (!m_dir.empty()) m_lastFolder[m_request.kind] = m_dir;
        replaced = std::move(m_request);
    }
    m_request = std::move(request);
    m_isVisible = true;
    setVisible(true);
    m_search->setVisible(true);
    m_query.clear();
    if (!m_search->getText().empty()) m_search->setText("");
    m_hovered = m_hoveredPlace = -1;
    m_lastClickedRow = -1;
    m_saveNote.clear();
    m_replaceTarget.clear();
    m_name->setVisible(saving());
    m_name->setFocused(false);
    if (saving()) m_name->setText(m_request.saveName);

    m_places = m_placesProvider ? m_placesProvider() : FilePicking::places({}, m_home);
    const auto last = m_lastFolder.find(m_request.kind);
    std::string start = FilePicking::startFolder(m_request.startFolder, last == m_lastFolder.end() ? std::string() : last->second, m_places);
    if (start.empty()) start = m_home;
    setFolder(start);
    if (saving()) {  // the name is what you came to type; the search is a click away
        m_search->setFocused(false);
        m_name->setFocused(true);
        m_name->selectAll();
    } else {
        m_search->setFocused(true);
    }
    if (replacing && replaced.onCancel) replaced.onCancel();
}

void FilePickerDialog::cancel() {
    if (m_isVisible) finish(false, {});
}

void FilePickerDialog::finish(bool picked, const std::string& path, bool notify) {
    stopAudition();
    m_isVisible = false;
    setVisible(false);
    if (m_search) {
        m_search->setFocused(false);
        m_search->setVisible(false);
    }
    if (m_name) {
        m_name->setFocused(false);
        m_name->setVisible(false);
    }
    if (!m_dir.empty()) m_lastFolder[m_request.kind] = m_dir;
    // Hand the request off before calling it: the callback may open the picker again.
    FilePickerRequest request = std::move(m_request);
    m_request = {};
    if (!notify) return;
    if (picked) { if (request.onPick) request.onPick(path); }
    else if (request.onCancel) request.onCancel();
}

void FilePickerDialog::setFolder(const std::string& dir) {
    stopAudition();  // a sound from the folder you left stops with it
    std::error_code ec;
    const auto resolved = std::filesystem::weakly_canonical(dir, ec);
    m_dir = ec ? dir : PathText::nativeOrUtf8(resolved);
    // A "press again to replace" answers for the folder it was asked in; another folder asks again.
    m_saveNote.clear();
    m_replaceTarget.clear();
    m_chosenFile.clear();
    m_query.clear();
    if (m_search && !m_search->getText().empty()) m_search->setText("");
    rebuild();
}

void FilePickerDialog::rebuild() {
    m_all = FilePicking::list(m_dir, FilePicking::listKind(m_request.kind, !m_request.soundLabel.empty()));
    m_rows = FilePicking::filter(m_all, m_query);
    m_selected = -1;
    m_scroll = 0;
    m_lastClickedRow = -1;
    setDirty(true);
}

void FilePickerDialog::goUp() {
    const auto parent = std::filesystem::path(m_dir).parent_path();
    if (parent.empty() || parent == std::filesystem::path(m_dir)) return;
    const std::string from = m_dir;
    setFolder(PathText::nativeOrUtf8(parent));
    // Land on the folder you came out of, so Up then Enter goes back in.
    for (size_t i = 0; i < m_rows.size(); ++i)
        if (m_rows[i].path == from) { m_selected = static_cast<int>(i); ensureSelectionVisible(); break; }
}

const FilePicking::Entry* FilePickerDialog::selectedEntry() const {
    if (m_selected < 0 || static_cast<size_t>(m_selected) >= m_rows.size()) return nullptr;
    return &m_rows[static_cast<size_t>(m_selected)];
}

void FilePickerDialog::select(int row, bool playIt) {
    if (row < 0 || static_cast<size_t>(row) >= m_rows.size()) return;
    m_selected = row;
    ensureSelectionVisible();
    const auto& e = m_rows[static_cast<size_t>(row)];
    if (saving()) {
        // Choosing a file that is already here takes its name (Save then asks before replacing it).
        // Save goes to that exact file ("Song.AES", "Old.madproj") while the name is left as shown.
        if (!e.folder) {
            m_name->setText(FilePicking::saveName(e.path, m_request.saveExtension));
            m_chosenFile = e.path;
            m_chosenShown = typedName();
        }
    } else if (playIt && isSound(m_request, e)) {
        audition(e);
    }
    setDirty(true);
}

void FilePickerDialog::audition(const FilePicking::Entry& entry) {
    if (!m_onAudition) return;
    m_onAudition(entry.path);
    m_playing = entry.path;
    setDirty(true);
}

void FilePickerDialog::syncAudition() {
    if (!m_playing.empty() && m_isAuditioning && !m_isAuditioning()) {
        m_playing.clear();
        setDirty(true);
    }
}

void FilePickerDialog::stopAudition() {
    if (m_playing.empty()) return;
    if (m_onStopAudition) m_onStopAudition();
    m_playing.clear();
    setDirty(true);
}

void FilePickerDialog::activate() {
    if (saving()) {
        // Enter on a chosen folder opens it, unless you are typing the name: then it saves.
        const auto* e = selectedEntry();
        if (e && e->folder && !m_name->isFocused()) setFolder(e->path);
        else pressSave();
        return;
    }
    const auto a = FilePicking::activate(m_request.kind, selectedEntry(), m_dir, !m_request.soundLabel.empty());
    if (a.action == FilePicking::Activation::Action::Enter) setFolder(a.path);
    else if (a.action == FilePicking::Activation::Action::Pick) finish(true, a.path);
}

void FilePickerDialog::pressSave() {
    const std::string name = typedName();
    const std::string target = !m_chosenFile.empty() && name == m_chosenShown
                                   ? m_chosenFile
                                   : FilePicking::saveTarget(m_dir, name, m_request.saveExtension);
    if (target.empty()) {
        const auto first = name.find_first_not_of(" \t");
        if (first == std::string::npos) m_saveNote = "Type a name for the file.";
        else if (FilePicking::reservedName(name.substr(first))) m_saveNote = "Windows keeps that name for itself. Choose another name.";
        else m_saveNote = "A name can't have / \\ : * ? \" < > or | in it.";
        m_name->setFocused(true);
        setDirty(true);
        return;
    }
    if (m_request.newFolder) return finish(true, target); // the caller finds a free name beside what is here
    std::error_code ec;
    if (std::filesystem::is_directory(target, ec)) {
        m_saveNote = "There is a folder with that name here. Choose another name.";
        setDirty(true);
        return;
    }
    if (std::filesystem::exists(target, ec) && target != m_replaceTarget) {
        m_replaceTarget = target;  // asked once; the same name and Save again replaces it
        // What to do comes first, so a long name is what gets cut short, never the way to replace it.
        m_saveNote = "Press " + (m_request.actionLabel.empty() ? std::string("Save") : m_request.actionLabel) +
                     " again to replace \"" + PathText::utf8(std::filesystem::path(target).filename()) + "\"";
        setDirty(true);
        return;
    }
    finish(true, target);
}

void FilePickerDialog::pressMain() {
    if (saving()) { pressSave(); return; }
    if (m_request.kind == FilePicking::Kind::Folder) {
        const std::string folder = FilePicking::folderToUse(selectedEntry(), m_dir);
        if (!folder.empty()) finish(true, folder);
        return;
    }
    activate();  // a file picks; a chosen folder opens
}

void FilePickerDialog::pressSound() {
    const auto* e = selectedEntry();
    if (e && isSound(m_request, *e)) finish(true, e->path);  // nothing chosen, or a folder: the button does nothing
}

void FilePickerDialog::ensureSelectionVisible() {
    m_followSelection = true;  // again at the next layout, when the number of rows that fit is known
    if (m_selected < 0) return;
    const int visible = std::max(1, m_visibleRows);
    if (m_selected < m_scroll) m_scroll = m_selected;
    if (m_selected >= m_scroll + visible) m_scroll = m_selected - visible + 1;
    m_scroll = std::clamp(m_scroll, 0, std::max(0, static_cast<int>(m_rows.size()) - visible));
}

void FilePickerDialog::calculateLayout() {
    namespace HS = AestraUI::HistorySheet;
    const auto bounds = getBounds();
    const float dialogW = std::min(DIALOG_W, std::max(360.0f, bounds.width - 32.0f));
    const float dialogH = std::min(DIALOG_H, std::max(300.0f, bounds.height - 32.0f));
    m_dialogRect = AestraUI::NUIRect(std::round(bounds.x + (bounds.width - dialogW) * 0.5f),
                                     std::round(bounds.y + (bounds.height - dialogH) * 0.5f), dialogW, dialogH);
    m_closeRect = HS::closeRect(m_dialogRect);

    const float titleW = 200.0f;
    m_searchRect = AestraUI::NUIRect(m_dialogRect.x + 24.0f + titleW, m_dialogRect.y + 20.0f,
                                     std::max(80.0f, m_dialogRect.right() - 56.0f - (m_dialogRect.x + 24.0f + titleW)), 32.0f);

    // The buttons first: on a narrow window they stack, and the footer grows to hold them so none covers a row.
    const std::string main = mainLabel(m_request);
    std::vector<HS::Answer> answers{{main, HS::ButtonKind::Primary}};
    if (!m_request.soundLabel.empty()) answers.push_back({m_request.soundLabel, HS::ButtonKind::Secondary});
    if (m_request.onBrowse) answers.push_back({"Browse...", HS::ButtonKind::Secondary});
    m_footerH = std::max(FOOTER_H, HS::answersHeight(dialogW, answers) + (FOOTER_H - 36.0f));

    const float bodyY = m_dialogRect.y + HEADER_H, bodyBottom = m_dialogRect.bottom() - m_footerH;
    const float railW = std::min(RAIL_W, std::floor(dialogW * 0.3f));
    m_placeRects.clear();
    for (size_t i = 0; i < m_places.size(); ++i) {
        const float y = bodyY + 12.0f + 24.0f + static_cast<float>(i) * (PLACE_H + 2.0f);
        if (y + PLACE_H > bodyBottom - 8.0f) break;
        m_placeRects.push_back(AestraUI::NUIRect(m_dialogRect.x + 8.0f, y, railW - 16.0f, PLACE_H));
    }
    const float listX = m_dialogRect.x + railW + 1.0f, listW = m_dialogRect.right() - listX;
    m_upRect = AestraUI::NUIRect(listX + 12.0f, bodyY + 4.0f, 28.0f, LIST_HEAD_H - 8.0f);
    m_pathRect = AestraUI::NUIRect(listX + 20.0f, bodyY, std::max(0.0f, listW - 40.0f), LIST_HEAD_H);
    m_noteRect = AestraUI::NUIRect(listX + 20.0f, bodyBottom - NOTE_H, std::max(0.0f, listW - 40.0f), NOTE_H);
    m_listRect = AestraUI::NUIRect(listX + 8.0f, bodyY + LIST_HEAD_H, std::max(0.0f, listW - 16.0f),
                                   std::max(0.0f, bodyBottom - NOTE_H - (bodyY + LIST_HEAD_H)));
    m_visibleRows = std::max(1, static_cast<int>(m_listRect.height / ROW_H));
    m_rowRects.clear();
    const int rendered = std::max(0, std::min(static_cast<int>(m_rows.size()) - m_scroll, m_visibleRows));
    for (int i = 0; i < rendered; ++i)
        m_rowRects.push_back(AestraUI::NUIRect(m_listRect.x, m_listRect.y + static_cast<float>(i) * ROW_H, m_listRect.width, ROW_H - 2.0f));

    float answersH = 0.0f;
    const auto rects = HS::layoutAnswers(m_dialogRect, m_dialogRect.bottom() - 20.0f, answers, answersH);
    size_t next = 0;
    m_mainRect = rects[next++];
    m_soundRect = m_request.soundLabel.empty() ? AestraUI::NUIRect{} : rects[next++];
    m_browseRect = m_request.onBrowse ? rects[next] : AestraUI::NUIRect{};

    m_nameRect = {};
    if (saving()) {
        const float left = m_dialogRect.x + 24.0f + 48.0f;  // after the word "Name"
        const float right = (m_request.onBrowse ? std::min(m_browseRect.x, m_mainRect.x) : m_mainRect.x) - 16.0f;
        m_nameRect = AestraUI::NUIRect(left, m_mainRect.y + (m_mainRect.height - 32.0f) * 0.5f, std::max(60.0f, right - left), 32.0f);
        if (m_name) m_name->setBounds(AestraUI::NUIRect(m_nameRect.x + 8.0f, m_nameRect.y, m_nameRect.width - 12.0f, m_nameRect.height));
    }
    if (m_search)
        m_search->setBounds(AestraUI::NUIRect(m_searchRect.x + 26.0f, m_searchRect.y, m_searchRect.width - 32.0f, m_searchRect.height));
}

bool FilePickerDialog::getRowCenter(size_t row, AestraUI::NUIPoint& out) {
    calculateLayout();
    const int j = static_cast<int>(row) - m_scroll;
    if (j < 0 || j >= static_cast<int>(m_rowRects.size())) return false;
    const auto& r = m_rowRects[static_cast<size_t>(j)];
    out = {r.x + r.width * 0.5f, r.y + r.height * 0.5f};
    return true;
}

void FilePickerDialog::onRender(AestraUI::NUIRenderer& renderer) {
    namespace HS = AestraUI::HistorySheet;
    if (!m_isVisible) return;
    calculateLayout();
    syncAudition();
    // Follow the selection only when it changed or the list changed size: a wheel scroll away from it stays put.
    if (m_followSelection || m_followedRows != m_visibleRows) {
        ensureSelectionVisible();
        m_followSelection = false;
        m_followedRows = m_visibleRows;
    }
    m_scroll = std::clamp(m_scroll, 0, std::max(0, static_cast<int>(m_rows.size()) - m_visibleRows));
    calculateLayout();

    const auto& theme = AestraUI::NUIThemeManager::getInstance().getCurrentTheme();
    HS::drawSheet(renderer, getBounds(), m_dialogRect);
    HS::drawClose(renderer, m_closeRect, m_hoveredClose);
    renderer.drawText(ellipsizeEnd(renderer, m_request.title, 16.0f, 190.0f), {m_dialogRect.x + 24.0f, m_dialogRect.y + 27.0f}, 16.0f, theme.textPrimary);

    AestraUI::Depth::bed(renderer, m_searchRect, AestraUI::Depth::Radius::button(m_searchRect.height), AestraUI::Depth::Cut::Shallow);
    const float gx = m_searchRect.x + 14.0f, gy = m_searchRect.y + m_searchRect.height * 0.5f - 1.0f;
    renderer.strokeCircle({gx, gy}, 4.0f, 1.4f, theme.textMuted);
    renderer.drawLine({gx + 3.0f, gy + 3.0f}, {gx + 6.5f, gy + 6.5f}, 1.4f, theme.textMuted);

    const float bodyY = m_dialogRect.y + HEADER_H, bodyBottom = m_dialogRect.bottom() - m_footerH;
    renderer.fillRect({m_dialogRect.x, bodyY - 1.0f, m_dialogRect.width, 1.0f}, theme.divider);
    renderer.fillRect({m_dialogRect.x, bodyBottom, m_dialogRect.width, 1.0f}, theme.divider);
    const float railW = std::min(RAIL_W, std::floor(m_dialogRect.width * 0.3f));
    renderer.fillRect({m_dialogRect.x + railW, bodyY, 1.0f, bodyBottom - bodyY}, theme.divider);

    // --- Places.
    renderer.drawText(AestraUI::Skin::label("PLACES"), {m_dialogRect.x + 18.0f, bodyY + 16.0f}, 10.0f, theme.textMuted);
    for (size_t i = 0; i < m_placeRects.size(); ++i) {
        const auto& r = m_placeRects[i];
        const bool current = m_places[i].path == m_dir;
        if (current) renderer.fillRoundedRect(r, 3.0f, theme.selected);
        else if (static_cast<int>(i) == m_hoveredPlace) renderer.fillRoundedRect(r, 3.0f, theme.hover);
        renderer.drawText(ellipsizeEnd(renderer, m_places[i].name, 12.0f, r.width - 20.0f),
                          {r.x + 10.0f, std::round(renderer.calculateTextY(r, 12.0f))}, 12.0f,
                          current ? theme.textOnPrimary : theme.textPrimary);
    }

    // --- The heading: Up, and where you are.
    if (m_hoveredUp) renderer.fillRoundedRect(m_upRect, 3.0f, theme.hover);
    renderer.drawTextCentered("\xE2\x80\xB9", m_upRect, 14.0f, theme.textSecondary);
    const float headX = m_upRect.right() + 6.0f;
    const std::string heading = !m_query.empty() ? "Matches in " + locationLabel(m_dir, m_home) : locationLabel(m_dir, m_home);
    renderer.setClipRect(m_pathRect);
    renderer.drawText(ellipsizeMiddle(renderer, heading, 11.0f, m_pathRect.right() - headX),
                      {headX, std::round(renderer.calculateTextY(m_pathRect, 11.0f))}, 11.0f, theme.textSecondary);
    renderer.clearClipRect();

    // --- The rows: folders, then the files this picker is for.
    renderer.setClipRect(m_listRect);
    if (m_rows.empty()) {
        const std::string empty = m_query.empty() ? std::string("No ") + FilePicking::kindNoun(FilePicking::listKind(m_request.kind, !m_request.soundLabel.empty())) + " here"
                                                  : std::string("Nothing here matches");
        renderer.drawText(empty, {m_listRect.x + 12.0f, m_listRect.y + 12.0f}, 12.0f, theme.textMuted);
    }
    for (size_t j = 0; j < m_rowRects.size(); ++j) {
        const int index = m_scroll + static_cast<int>(j);
        if (index < 0 || static_cast<size_t>(index) >= m_rows.size()) break;
        const auto& e = m_rows[static_cast<size_t>(index)];
        const auto& r = m_rowRects[j];
        const bool chosen = index == m_selected;
        const AestraUI::NUIColor ink = chosen ? theme.textOnPrimary : theme.textPrimary;
        const AestraUI::NUIColor quiet = chosen ? theme.textOnPrimary.withAlpha(0.78f) : theme.textMuted;
        if (chosen) renderer.fillRoundedRect(r, 3.0f, theme.selected);
        else if (index == m_hovered) renderer.fillRoundedRect(r, 3.0f, theme.hover);

        float textX = r.x + 12.0f, right = r.right() - 12.0f;
        if (isSound(m_request, e)) {
            // Play mark (a stop square while this one is the one playing).
            const float cx = r.x + 12.0f + 7.0f, cy = r.y + r.height * 0.5f;
            if (e.path == m_playing) {
                renderer.fillRect({cx - 4.5f, cy - 4.5f, 9.0f, 9.0f}, ink);
            } else {
                if (!m_playIcon) m_playIcon = std::make_shared<AestraUI::NUIIcon>(kPlaySvg);
                m_playIcon->renderAt(renderer, {cx - 9.0f, cy - 9.0f, 18.0f, 18.0f}, quiet);
            }
            textX += GLYPH_W;
        }
        if (e.folder) {
            renderer.drawText("\xE2\x80\xBA", {right - 6.0f, std::round(renderer.calculateTextY(r, 14.0f))}, 14.0f, quiet);
            right -= 24.0f;
        } else {
            const std::string size = AuditionFiles::sizeLabel(e.bytes);
            const float sw = renderer.measureText(size, 11.0f).width;
            renderer.drawText(size, {right - sw, std::round(renderer.calculateTextY(r, 11.0f))}, 11.0f, quiet);
            right -= sw + 16.0f;
        }
        renderer.drawText(ellipsizeEnd(renderer, e.name, 13.0f, std::max(20.0f, right - textX)),
                          {textX, std::round(renderer.calculateTextY(r, 13.0f))}, 13.0f, ink);
    }
    renderer.clearClipRect();
    const bool noted = saving() && !m_saveNote.empty();
    const std::string hint = noted ? m_saveNote
                           : saving() && m_request.hint.empty() ? std::string("Type a name and press ") + mainLabel(m_request) + ". It goes in the folder shown above."
                                      : hintFor(m_request);
    renderer.drawText(ellipsizeEnd(renderer, hint, 11.0f, m_noteRect.width),
                      {m_noteRect.x, std::round(renderer.calculateTextY(m_noteRect, 11.0f))}, 11.0f,
                      noted ? theme.textPrimary : theme.textMuted);

    // --- Footer: what you would get, then Browse… and the main button.
    const FilePicking::Entry* chosen = selectedEntry();
    const bool folderPicker = m_request.kind == FilePicking::Kind::Folder;
    const bool canPick = saving() ? !FilePicking::saveTarget(m_dir, typedName(), m_request.saveExtension).empty()
                       : folderPicker ? !FilePicking::folderToUse(chosen, m_dir).empty() : (chosen && !chosen->folder);
    const std::string where = folderPicker ? FilePicking::folderToUse(chosen, m_dir) : (chosen ? chosen->path : m_dir);
    float leftmost = m_request.onBrowse ? std::min(m_browseRect.x, m_mainRect.x) : m_mainRect.x;
    if (!m_request.soundLabel.empty()) leftmost = std::min(leftmost, m_soundRect.x);
    const float pathRight = leftmost - 16.0f;
    if (saving()) {
        renderer.drawText("Name", {m_dialogRect.x + 24.0f, std::round(renderer.calculateTextY(m_nameRect, 12.0f))}, 12.0f, theme.textSecondary);
        AestraUI::Depth::bed(renderer, m_nameRect, AestraUI::Depth::Radius::button(m_nameRect.height), AestraUI::Depth::Cut::Shallow);
        if (m_name && m_name->isVisible()) m_name->onRender(renderer);
    } else if (!where.empty() && pathRight > m_dialogRect.x + 60.0f)
        renderer.drawText(ellipsizeMiddle(renderer, where, 11.0f, pathRight - (m_dialogRect.x + 24.0f)),
                          {m_dialogRect.x + 24.0f, std::round(renderer.calculateTextY(m_mainRect, 11.0f))}, 11.0f, theme.textMuted);
    if (m_request.onBrowse) HS::drawButton(renderer, m_browseRect, "Browse...", HS::ButtonKind::Secondary, m_hoveredBrowse, false);
    if (!m_request.soundLabel.empty()) {
        // Hands back the chosen sound instead of the folder; quiet until a sound is chosen.
        const bool soundChosen = chosen && isSound(m_request, *chosen);
        HS::drawButton(renderer, m_soundRect, m_request.soundLabel, soundChosen ? HS::ButtonKind::Secondary : HS::ButtonKind::Quiet,
                       soundChosen && m_hoveredSound, false);
    }
    HS::drawButton(renderer, m_mainRect, mainLabel(m_request),
                   canPick ? HS::ButtonKind::Primary : HS::ButtonKind::Secondary, canPick && m_hoveredMain, false);

    if (m_search && m_search->isVisible()) m_search->onRender(renderer);
}

bool FilePickerDialog::onMouseEvent(const AestraUI::NUIMouseEvent& event) {
    if (!m_isVisible) return false;
    calculateLayout();
    const AestraUI::NUIPoint p = event.position;
    const bool leftPress = event.pressed && event.button == AestraUI::NUIMouseButton::Left;

    if (event.wheelDelta != 0.0f && m_listRect.contains(p)) {
        const int maxScroll = std::max(0, static_cast<int>(m_rows.size()) - m_visibleRows);
        m_scroll = std::clamp(m_scroll + (event.wheelDelta > 0.0f ? -1 : 1), 0, maxScroll);
        m_followSelection = false;
        setDirty(true);
        return true;
    }

    const bool inSearch = m_searchRect.contains(p);
    const bool inName = saving() && m_nameRect.contains(p);
    if (m_search && m_search->onMouseEvent(event) && inSearch) return true;
    if (inName && m_name && m_name->onMouseEvent(event)) return true;
    if (leftPress && !inSearch && m_search) m_search->setFocused(false);
    if (leftPress && !inName && m_name) m_name->setFocused(false);

    m_hoveredClose = m_closeRect.contains(p);
    m_hoveredMain = m_mainRect.contains(p);
    m_hoveredBrowse = m_request.onBrowse && m_browseRect.contains(p);
    m_hoveredSound = !m_request.soundLabel.empty() && m_soundRect.contains(p);
    m_hoveredUp = m_upRect.contains(p);
    m_hoveredPlace = -1;
    for (int i = 0; i < static_cast<int>(m_placeRects.size()); ++i)
        if (m_placeRects[static_cast<size_t>(i)].contains(p)) { m_hoveredPlace = i; break; }
    m_hovered = -1;
    for (int i = 0; i < static_cast<int>(m_rowRects.size()); ++i)
        if (m_rowRects[static_cast<size_t>(i)].contains(p)) { m_hovered = m_scroll + i; break; }
    setDirty(true);

    if (!leftPress) return true;  // modal: nothing underneath hears it

    if (m_hoveredClose) { cancel(); return true; }
    if (m_hoveredBrowse) {
        auto browse = m_request.onBrowse;
        finish(false, {}, false);  // the system picker takes over and answers instead
        if (browse) browse();
        return true;
    }
    if (m_hoveredMain) { pressMain(); return true; }
    if (m_hoveredSound) { pressSound(); return true; }
    if (m_hoveredUp) { goUp(); return true; }
    if (m_hoveredPlace >= 0) { setFolder(m_places[static_cast<size_t>(m_hoveredPlace)].path); return true; }
    if (m_hovered >= 0) {
        const int row = m_hovered;
        const auto now = std::chrono::steady_clock::now();
        const bool doubleClick = event.doubleClick || (m_lastClickedRow == row && now - m_lastClickTime < std::chrono::milliseconds(500));
        m_lastClickedRow = doubleClick ? -1 : row;
        m_lastClickTime = now;
        const auto& e = m_rows[static_cast<size_t>(row)];
        syncAudition();
        // Every click on a sound plays it again from the start, a double click too; only a button (or Enter) picks it.
        const auto c = FilePicking::click(m_request.kind, !m_request.soundLabel.empty(), saving(), e, doubleClick);
        select(row, c.play);
        if (c.activate) activate();
        return true;
    }
    return true;
}

bool FilePickerDialog::onKeyEvent(const AestraUI::NUIKeyEvent& event) {
    if (!m_isVisible) return false;
    if (!event.pressed) return true;
    using KC = AestraUI::NUIKeyCode;
    // While saving, typing goes to the name unless the search was clicked.
    const bool searching = m_search && m_search->isFocused();
    AestraUI::NUITextInput* typing = (saving() && !searching) ? m_name.get() : m_search.get();
    switch (event.keyCode) {
    case KC::Escape: cancel(); return true;
    case KC::Enter:
        // A held Enter repeats its key-down: only a fresh press acts, so the press that asked "replace it?" can't
        // also answer it, and holding Enter does not walk down through folders.
        if (!event.repeat) activate();
        return true;
    case KC::Up: select(m_selected < 0 ? static_cast<int>(m_rows.size()) - 1 : std::max(0, m_selected - 1), true); return true;
    case KC::Down: select(m_selected < 0 ? 0 : std::min(static_cast<int>(m_rows.size()) - 1, m_selected + 1), true); return true;
    case KC::Backspace:
        if (typing == m_search.get() && m_search->getText().empty()) goUp();
        else if (typing) typing->onKeyEvent(event);
        return true;
    case KC::Space:
        // Space stops the sound that is playing, whatever is chosen now, or plays the chosen sound again, while the
        // search field is empty.
        if (!saving() && m_search && m_search->getText().empty()) {
            if (event.repeat) return true;  // a held Space neither stops and restarts nor types
            syncAudition();
            if (!m_playing.empty()) { stopAudition(); return true; }
            if (const auto* e = selectedEntry(); e && isSound(m_request, *e)) {
                audition(*e);
                return true;
            }
        }
        break;
    case KC::Left: case KC::Right: case KC::Delete: case KC::Home: case KC::End:
        if (typing) typing->onKeyEvent(event);
        return true;
    default: break;
    }
    if (typing && typing->isFocused()) typing->onKeyEvent(event);
    return true;
}

bool FilePickerDialog::onCharacter(unsigned int codepoint, AestraUI::NUIModifiers modifiers) {
    if (!m_isVisible || !m_search) return true;
    if (codepoint < 32 || codepoint == 127) return true;
    AestraUI::NUITextInput* typing = m_search->isFocused() ? m_search.get()
                                   : (saving() && m_name && m_name->isFocused()) ? m_name.get() : nullptr;
    if (!typing) return true;
    if (codepoint > 126) {
        // The fields hold plain letters only for now: say so, rather than drop an accented letter without a word.
        if (typing == m_name.get()) {
            m_saveNote = m_request.onBrowse ? "Accented letters can't be typed here yet. Browse... saves with any name."
                                            : "Accented letters can't be typed here yet.";
            setDirty(true);
        }
        return true;
    }
    // Space with an empty search is the play key (onKeyEvent), not the first character of a search.
    if (typing == m_search.get() && !saving() && codepoint == ' ' && m_search->getText().empty()) return true;
    AestraUI::NUIKeyEvent event;
    event.keyCode = AestraUI::NUIKeyCode::Unknown;
    event.character = static_cast<char>(codepoint);
    event.pressed = true;
    event.modifiers = modifiers;
    typing->onKeyEvent(event);
    return true;
}

} // namespace Aestra

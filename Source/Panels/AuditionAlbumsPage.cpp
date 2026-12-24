// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AuditionAlbumsPage.h"

#include "../../AestraCore/include/AestraLog.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Core/NUIWheel.h"
#include "../AestraUI/External/stb_image.h"
#include "AuditionAlbumsWords.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>

using namespace AestraUI;

namespace Aestra {

std::vector<uint8_t> readAlbumPicture(const std::string& file, int& size);

namespace {
namespace fs = std::filesystem;
constexpr int kPictureSize = 512;     ///< covers are kept this big, whatever came off the camera
constexpr size_t kFewLoose = 6;       ///< loose songs shown before "Show all"
constexpr size_t kMostSongs = 400;    ///< projects described at most, newest first
constexpr double kTwice = 0.4;        ///< seconds between the presses of a double click
constexpr double kNotesPause = 0.8;   ///< notes are saved this long after the last letter

NUIComponent* rootOf(NUIComponent* c) { while (c && c->getParent()) c = c->getParent(); return c; }

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string fileName(const std::string& path) { return fs::u8path(path).filename().u8string(); }

} // namespace

/// The middle square of the picture, at most kPictureSize across, as RGBA. Empty if it is not a picture.
std::vector<uint8_t> readAlbumPicture(const std::string& file, int& size) {
    std::ifstream in(fs::u8path(file), std::ios::binary);
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    int w = 0, h = 0, channels = 0;
    if (bytes.empty() || bytes.size() > 200u * 1024u * 1024u) return {};
    uint8_t* px = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &w, &h, &channels, 4);
    if (!px) return {};
    const int side = std::min(w, h), left = (w - side) / 2, top = (h - side) / 2;
    size = std::min(side, kPictureSize);
    std::vector<uint8_t> out(static_cast<size_t>(size) * static_cast<size_t>(size) * 4u);
    for (int y = 0; y < size; ++y) {
        const int y0 = static_cast<int>(static_cast<int64_t>(y) * side / size), y1 = std::max(y0 + 1, static_cast<int>(static_cast<int64_t>(y + 1) * side / size));
        for (int x = 0; x < size; ++x) { // each pixel is the average of the ones it stands for
            const int x0 = static_cast<int>(static_cast<int64_t>(x) * side / size), x1 = std::max(x0 + 1, static_cast<int>(static_cast<int64_t>(x + 1) * side / size));
            uint64_t sum[4] = {0, 0, 0, 0};
            for (int sy = y0; sy < y1; ++sy)
                for (int sx = x0; sx < x1; ++sx) {
                    const uint8_t* p = px + (static_cast<size_t>(top + sy) * static_cast<size_t>(w) + static_cast<size_t>(left + sx)) * 4u;
                    for (int c = 0; c < 4; ++c) sum[c] += p[c];
                }
            const uint64_t n = static_cast<uint64_t>(y1 - y0) * static_cast<uint64_t>(x1 - x0);
            for (size_t c = 0; c < 4; ++c) out[(static_cast<size_t>(y) * static_cast<size_t>(size) + static_cast<size_t>(x)) * 4u + c] = static_cast<uint8_t>(sum[c] / n);
        }
    }
    stbi_image_free(px);
    return out;
}

// ---------------------------------------------------------------------------------------------------------------
// The worker
// ---------------------------------------------------------------------------------------------------------------

void AuditionAlbumsPage::run(const std::shared_ptr<Work>& work, std::function<std::function<void()>()> job) {
    std::lock_guard<std::mutex> lock(work->mutex);
    work->jobs.push_back(std::move(job));
    if (work->running) return;
    work->running = true;
    std::thread([work]() {
        for (;;) {
            std::function<std::function<void()>()> next;
            {
                std::lock_guard<std::mutex> hold(work->mutex);
                if (work->jobs.empty()) { work->running = false; return; }
                next = std::move(work->jobs.front());
                work->jobs.pop_front();
            }
            std::function<void()> then;
            try { then = next(); } catch (const std::exception& e) { Log::warning(std::string("[Albums] ") + e.what()); }
            if (!then) continue;
            std::lock_guard<std::mutex> hold(work->mutex);
            work->done.push_back(std::move(then));
        }
    }).detach();
}

void AuditionAlbumsPage::finish(const std::shared_ptr<Work>& work) {
    std::vector<std::function<void()>> done;
    {
        std::lock_guard<std::mutex> lock(work->mutex);
        done.swap(work->done);
    }
    for (auto& then : done) then();
    if (!done.empty()) setDirty(true);
}

void AuditionAlbumsPage::change(std::function<Albums::Outcome()> edit, std::string said) {
    run(m_edits, [this, edit = std::move(edit), said = std::move(said)]() -> std::function<void()> {
        const Albums::Outcome out = edit();
        return [this, out, said]() {
            if (!out.ok) say(out.error.empty() ? "That could not be saved." : out.error, true);
            else if (!said.empty()) say(said);
        };
    });
    readOpenAlbum(); // what is on the disk, whether or not the change was kept
    refresh();
}

// ---------------------------------------------------------------------------------------------------------------
// What the pages show
// ---------------------------------------------------------------------------------------------------------------

AuditionAlbumsPage::AuditionAlbumsPage() {
    const auto field = [this](const std::string& hint) {
        auto f = std::make_shared<NUITextInput>();
        f->setPlaceholderText(hint);
        f->setBackgroundVisible(false);
        f->setBorderWidth(0.0f);
        f->setJustification(NUITextInput::Justification::Left);
        f->setVisible(false);
        addChild(f);
        return f;
    };
    m_name = field("Name it");
    m_name->setShowPlaceholderWhenFocused(true); // it opens ready to type, so it has to say what goes there
    m_name->setTextSize(34.0f);
    m_name->setPadding(0.0f);
    m_name->setMaxLength(80);
    m_name->setOnReturnKey([this]() { m_name->setFocused(false); });
    m_search = field("Find a project or sound");
    m_search->setOnTextChange([this](const std::string&) { m_scroll = 0.0f; setDirty(true); });
    m_search->setOnEscapeKey([this]() { m_search->setText(""); m_search->setFocused(false); });
    m_notes = field("What this album is about, what is left to do...");
    m_notes->setMultiline(true);
    m_notes->setWordWrap(true);
    m_notes->setTextSize(13.0f);
    m_notes->setOnTextChange([this](const std::string&) { m_notesChanged = true; m_notesIdle = 0.0; });
    m_notes->setOnFocusLost([this]() { saveNotes(); });
    m_edit = field("");
    m_edit->setMaxLength(80);
    m_edit->setOnReturnKey([this]() { endEdit(true); });
    m_edit->setOnEscapeKey([this]() { endEdit(false); });
}

AuditionAlbumsPage::~AuditionAlbumsPage() {
    closeMenu();
    // The app is closing with a sentence half a second old: write it now, there is no later.
    if (m_notesChanged && m_viewRead) Albums::saveAlbumNotes(m_open, m_notes->getText());
}

void AuditionAlbumsPage::setHooks(AuditionAlbumsHooks hooks) {
    m_hooks = std::move(hooks);
    if (m_root.empty()) m_root = m_hooks.albumsRoot; // a folder chosen on the page is kept
    refresh();
}

void AuditionAlbumsPage::refresh() {
    if (m_hooks.indexFile.empty()) return;
    auto list = m_hooks.knownProjects ? m_hooks.knownProjects() : std::function<std::vector<Albums::KnownProject>()>();
    run(m_edits, [this, list, index = m_hooks.indexFile]() -> std::function<void()> {
        auto read = std::make_shared<Shelf>();
        const auto folders = Albums::readIndex(index, &read->damaged);
        read->cards = Albums::cards(folders);
        const auto known = list ? list() : std::vector<Albums::KnownProject>();
        auto sorted = Albums::looseSongs(known, {}); // every one of them once, newest first
        if (sorted.size() > kMostSongs) sorted.resize(kMostSongs);
        std::map<std::string, bool> loose;
        for (const auto& p : Albums::looseSongs(known, folders)) loose[p.path] = true;
        for (const auto& p : sorted) {
            if (loose.count(p.path)) read->loose.push_back(read->songs.size());
            read->songs.push_back(Albums::describe(p.path, p.modifiedMs));
            if (!p.name.empty()) read->songs.back().name = p.name;
        }
        read->read = true;
        return [this, read]() { m_shelf = std::move(*read); };
    });
}

void AuditionAlbumsPage::readOpenAlbum() {
    if (m_open.empty()) return;
    run(m_edits, [this, folder = m_open]() -> std::function<void()> {
        auto v = std::make_shared<Albums::View>(Albums::readAlbum(folder));
        return [this, v]() {
            if (v->folder != m_open) return; // another album was opened meanwhile
            const bool first = !m_viewRead;
            m_view = std::move(*v);
            m_viewRead = true;
            if (first) { // later reads leave the notes alone: they may be half typed
                m_notes->setText(m_view.notes);
                m_notes->setReadOnly(m_view.readOnly);
                m_notesChanged = false;
            }
            m_scroll = std::min(m_scroll, maxScroll());
        };
    });
}

std::vector<size_t> AuditionAlbumsPage::shownCards() const {
    std::vector<size_t> out;
    for (size_t i = 0; i < m_shelf.cards.size(); ++i)
        if (Albums::matches(m_filter, m_shelf.cards[i].kind)) out.push_back(i);
    return out;
}

std::vector<size_t> AuditionAlbumsPage::shownLoose() const {
    std::vector<size_t> out = m_shelf.loose;
    if (!m_allLoose && out.size() > kFewLoose) out.resize(kFewLoose);
    return out;
}

std::vector<size_t> AuditionAlbumsPage::offered() const {
    const std::string wanted = lower(m_search->getText());
    std::vector<size_t> out; // files added by hand first, then the known projects
    for (size_t i = 0; i < m_added.size() + m_shelf.songs.size(); ++i) {
        const auto& s = i < m_added.size() ? m_added[i] : m_shelf.songs[i - m_added.size()];
        if (wanted.empty() || lower(s.name).find(wanted) != std::string::npos) out.push_back(i);
    }
    return out;
}

int AuditionAlbumsPage::pickOf(const std::string& file) const {
    for (size_t i = 0; i < m_picks.size(); ++i) if (m_picks[i].file == file) return static_cast<int>(i);
    return -1;
}

std::string AuditionAlbumsPage::makerFolder() const {
    const std::string name = AlbumsWords::trimmed(m_name->getText());
    return Albums::newAlbumFolder(m_root, name.empty() ? "New album" : name);
}

AuditionAlbumsLayout::Shelf AuditionAlbumsPage::shelfLayout() const { return AuditionAlbumsLayout::shelf(getBounds(), m_scroll, shownCards().size(), shownLoose().size()); }
AuditionAlbumsLayout::Maker AuditionAlbumsPage::makerLayout() const {
    return AuditionAlbumsLayout::maker(getBounds(), m_scroll, offered().size() + 1, m_picks.size()); // and "Choose a file"
}
AuditionAlbumsLayout::Album AuditionAlbumsPage::albumLayout() const { return AuditionAlbumsLayout::album(getBounds(), m_scroll, m_view.rows.size()); }

float AuditionAlbumsPage::maxScroll() const {
    if (m_mode == Mode::Shelf) { const auto l = shelfLayout(); return AuditionAlbumsLayout::maxScroll(l.height, l.view.height); }
    if (m_mode == Mode::Maker) { const auto l = makerLayout(); return AuditionAlbumsLayout::maxScroll(l.height, l.list.height); }
    const auto l = albumLayout();
    return AuditionAlbumsLayout::maxScroll(l.height, l.list.height);
}

void AuditionAlbumsPage::say(std::string message, bool problem) {
    m_message = std::move(message);
    m_problem = problem;
    m_messageLeft = problem ? 7.0 : 3.5;
    setDirty(true);
}

void AuditionAlbumsPage::setPlaying(const std::string& file) {
    if (file == m_playing) return;
    m_playing = file;
    setDirty(true);
}

// ---------------------------------------------------------------------------------------------------------------
// Moving between the pages
// ---------------------------------------------------------------------------------------------------------------

void AuditionAlbumsPage::setMode(Mode mode) {
    leave();
    m_mode = mode;
    m_scroll = 0.0f;
    m_hoverItem = m_hoverSong = m_hoverSwitch = -1;
    m_hot.clear();
    placeFields();
    setDirty(true);
}

void AuditionAlbumsPage::leave() {
    endEdit(false);
    saveNotes();
    for (auto* f : {m_name.get(), m_search.get(), m_notes.get()}) if (f->isFocused()) f->setFocused(false);
    m_pressed = m_drag = Drag::None;
    closeMenu();
}

void AuditionAlbumsPage::showShelf() {
    setMode(Mode::Shelf);
    m_open.clear();
    refresh();
}

void AuditionAlbumsPage::showMaker() {
    setMode(Mode::Maker);
    m_picks.clear();
    m_added.clear();
    m_coverPick.clear();
    m_making = false;
    m_name->setText("");
    m_search->setText("");
    m_name->setFocused(true); // the first thing to do is to name it
}

void AuditionAlbumsPage::showAlbum(const std::string& folder) {
    setMode(Mode::Album);
    m_open = folder;
    m_view = {};
    m_viewRead = false;
    m_selected.clear();
    m_notes->setText("");
    m_notesChanged = false;
    readOpenAlbum();
}

void AuditionAlbumsPage::placeFields() {
    m_name->setVisible(m_mode == Mode::Maker);
    m_search->setVisible(m_mode == Mode::Maker);
    if (m_mode == Mode::Maker) {
        const auto l = makerLayout();
        m_name->setBounds(l.name);
        m_search->setBounds(l.search);
    }
    const auto l = albumLayout();
    m_notes->setVisible(m_mode == Mode::Album && m_viewRead && l.rail.width > 0.0f);
    if (m_notes->isVisible()) m_notes->setBounds(l.notes);
    m_edit->setVisible(m_mode == Mode::Album && m_editing != Edit::None);
    if (m_edit->isVisible())
        for (size_t i = 0; i < m_view.rows.size(); ++i)
            if (m_view.rows[i].id == m_editId)
                m_edit->setBounds(m_editing == Edit::Stage ? l.stage(i) : Rect{l.titleX - 8.0f, l.rows[i].y + 8.0f, l.stageX - l.titleX - 8.0f, l.rows[i].height - 16.0f});
}

void AuditionAlbumsPage::onUpdate(double deltaTime) {
    NUIComponent::onUpdate(deltaTime);
    m_clock += deltaTime;
    finish(m_edits);
    finish(m_looks);
    if (m_notesChanged && (m_notesIdle += deltaTime) > kNotesPause) saveNotes();
    if (m_messageLeft > 0.0 && (m_messageLeft -= deltaTime) <= 0.0) setDirty(true);
    if (!isVisible()) return;
    placeFields();
    if (!m_finding.empty() || (m_mode == Mode::Album && !m_playing.empty())) setDirty(true); // something is moving
}

// ---------------------------------------------------------------------------------------------------------------
// What they do
// ---------------------------------------------------------------------------------------------------------------

void AuditionAlbumsPage::togglePick(const Albums::Song& song) {
    const int at = pickOf(song.file);
    if (at >= 0) m_picks.erase(m_picks.begin() + at);
    else m_picks.push_back(song);
    setDirty(true);
}

void AuditionAlbumsPage::create() {
    const std::string name = AlbumsWords::trimmed(m_name->getText());
    if (m_making) return;
    if (name.empty()) { m_name->setFocused(true); say("Give it a name first.", true); return; }
    m_making = true;
    std::vector<std::string> files;
    for (const auto& p : m_picks) files.push_back(p.file);
    run(m_edits, [this, name, files, index = m_hooks.indexFile, folder = makerFolder(), kind = std::string(AlbumsWords::kKinds[m_kind]), cover = m_coverPick]() -> std::function<void()> {
        const Albums::Outcome made = Albums::createFrom(index, folder, name, kind, cover, files);
        return [this, made, name]() {
            m_making = false;
            if (!made.ok) { say(made.error.empty() ? "The album could not be made." : made.error, true); return; }
            if (m_mode == Mode::Maker) showAlbum(made.folder);
            refresh();
            if (!made.error.empty()) say(made.error, true);
            else if (!made.skipped.empty()) say("Made, but " + AlbumsWords::list(made.skipped) + " could not be read.", true);
        };
    });
}

void AuditionAlbumsPage::playFrom(size_t row) {
    std::vector<PlayItem> items;
    size_t start = 0;
    for (size_t i = 0; i < m_view.rows.size(); ++i) {
        const auto& r = m_view.rows[i];
        if (r.song.audio.empty()) continue; // nothing bounced yet: the album goes on to the next song
        if (i < row) start = items.size() + 1;
        items.push_back({r.song.audio, r.title, "Track " + std::to_string(i + 1) + " of " + std::to_string(m_view.rows.size()) + " \xc2\xb7 " + m_view.name});
    }
    if (row < m_view.rows.size() && m_view.rows[row].song.audio.empty() && row > 0) { say("Bounce " + m_view.rows[row].title + " to hear it here.", true); return; }
    if (items.empty()) { say("Nothing to play yet. Bounce a song and it plays here.", true); return; }
    if (m_onPlay) m_onPlay(items, std::min(start, items.size() - 1));
}

void AuditionAlbumsPage::addToOpen(const std::string& file) {
    if (file.empty() || m_open.empty()) return;
    change([folder = m_open, file]() { return Albums::addSong(folder, file); }, "Added " + fs::u8path(file).stem().u8string());
}

void AuditionAlbumsPage::addTo(const std::string& folder, const std::string& albumName, const Albums::Song& song) {
    change([folder, file = song.file]() { return Albums::addSong(folder, file); }, "Added " + song.name + " to " + albumName);
}

void AuditionAlbumsPage::find(const Albums::Row& row) {
    if (!m_finding.empty()) return;
    m_finding = row.id;
    run(m_looks, [this, folder = m_open, id = row.id, title = row.title, project = row.song.project, roots = m_hooks.searchRoots]() -> std::function<void()> {
        const Albums::Resolution r = Albums::findSong(folder, id, roots);
        return [this, r, folder, id, title]() {
            m_finding.clear();
            if (folder != m_open) return;
            const auto take = [this, folder, id, title](const std::string& file) {
                change([folder, id, file]() { return Albums::relinkSong(folder, id, file); }, title + " is back: " + fileName(file));
            };
            if (r.state == Albums::LinkState::Moved || r.state == Albums::LinkState::Found) { take(r.path); return; }
            const auto choose = [this, take]() { if (m_hooks.pickProject) m_hooks.pickProject(take); };
            if (r.state == Albums::LinkState::Missing) { say("Aestra couldn't find it. Show it where " + title + " is now.", true); choose(); return; }
            // It could be one of these; only the producer knows.
            openMenu(m_pointer, [&](NUIContextMenu& menu) {
                for (size_t i = 0; i < r.candidates.size() && i < 8; ++i) {
                    const std::string file = r.candidates[i];
                    menu.addItem(fileName(file) + "  in " + fileName(fs::u8path(file).parent_path().u8string()), [take, file]() { take(file); });
                }
                menu.addSeparator();
                menu.addItem("Somewhere else...", choose);
            });
        };
    });
}

void AuditionAlbumsPage::startEdit(Edit what, const Albums::Row& row) {
    m_editing = what;
    m_editId = row.id;
    m_edit->setText(what == Edit::Title ? row.title : Albums::stageName(row.stage));
    placeFields();
    m_edit->setFocused(true);
    m_edit->selectAll();
}

void AuditionAlbumsPage::endEdit(bool keep) {
    if (m_editing == Edit::None) return;
    const Edit what = m_editing;
    m_editing = Edit::None;
    m_edit->setVisible(false);
    if (m_edit->isFocused()) m_edit->setFocused(false);
    const std::string text = AlbumsWords::trimmed(m_edit->getText());
    if (!keep || text.empty()) return;
    change([what, text, folder = m_open, id = m_editId]() { return what == Edit::Title ? Albums::renameSong(folder, id, text) : Albums::setStage(folder, id, text); });
}

void AuditionAlbumsPage::saveNotes() {
    if (!m_notesChanged || !m_viewRead) return;
    m_notesChanged = false;
    run(m_edits, [this, folder = m_open, text = m_notes->getText()]() -> std::function<void()> {
        const Albums::Outcome out = Albums::saveAlbumNotes(folder, text);
        return [this, out]() { if (!out.ok) say(out.error.empty() ? "The notes could not be saved." : out.error, true); };
    });
}

void AuditionAlbumsPage::pickCoverFor(const std::string& folder) {
    if (!m_hooks.pickPicture) return;
    m_hooks.pickPicture([this, folder](const std::string& file) {
        if (folder.empty()) m_coverPick = file;
        else change([folder, file]() { return Albums::setCover(folder, file); });
        setDirty(true);
    });
}

// ---------------------------------------------------------------------------------------------------------------
// Menus
// ---------------------------------------------------------------------------------------------------------------

void AuditionAlbumsPage::closeMenu() {
    if (m_menu) if (auto* p = m_menu->getParent()) p->removeChild(m_menu);
    m_menu.reset();
}

void AuditionAlbumsPage::openMenu(const Point& at, const std::function<void(NUIContextMenu&)>& fill) {
    closeMenu();
    m_menu = std::make_shared<NUIContextMenu>();
    fill(*m_menu);
    if (auto* root = rootOf(this)) { root->addChild(m_menu); m_menu->showAt(at); root->repaint(); }
}

void AuditionAlbumsPage::songMenu(const Albums::Song& song, const Point& at) {
    openMenu(at, [&](NUIContextMenu& menu) {
        for (size_t i = 0; i < m_shelf.cards.size() && i < 10; ++i) {
            const auto& c = m_shelf.cards[i];
            if (c.state == Albums::LoadState::Ok) menu.addItem("Add to " + c.name, [this, folder = c.folder, name = c.name, song]() { addTo(folder, name, song); });
        }
        if (!m_shelf.cards.empty()) menu.addSeparator();
        if (m_hooks.openProject) menu.addItem("Open project", [this, file = song.file]() { m_hooks.openProject(file); });
    });
}

void AuditionAlbumsPage::cardMenu(const Albums::Card& card, const Point& at) {
    openMenu(at, [&](NUIContextMenu& menu) {
        menu.addItem("Open", [this, folder = card.folder]() { showAlbum(folder); });
        if (card.state == Albums::LoadState::Ok) menu.addItem("Change cover...", [this, folder = card.folder]() { pickCoverFor(folder); });
        menu.addSeparator();
        menu.addItem("Take off this page", [this, folder = card.folder, name = card.name]() {
            change([index = m_hooks.indexFile, folder]() {
                Albums::Outcome out;
                out.ok = Albums::removeFromIndex(index, folder);
                if (!out.ok) out.error = "The list of albums could not be saved.";
                return out;
            }, name + " is off this page. Its folder was not touched.");
        });
    });
}

void AuditionAlbumsPage::rowMenu(size_t index, const Point& at) {
    const Albums::Row row = m_view.rows[index];
    m_selected = row.id;
    openMenu(at, [&](NUIContextMenu& menu) {
        menu.addItem("Play from here", [this, index]() { if (index < m_view.rows.size()) playFrom(index); });
        if (row.found && row.song.project && m_hooks.openProject) menu.addItem("Open project", [this, file = row.song.file]() { m_hooks.openProject(file); });
        if (m_view.readOnly) return;
        menu.addSeparator();
        menu.addItem("Rename", [this, row]() { startEdit(Edit::Title, row); });
        menu.addItem("Take off the album", [this, folder = m_open, row]() {
            change([folder, id = row.id]() { return Albums::removeSong(folder, id); }, row.title + " is off the album. Its project was not touched.");
        });
    });
}

void AuditionAlbumsPage::stageMenu(size_t index, const Point& at) {
    if (m_view.readOnly) return;
    const Albums::Row row = m_view.rows[index];
    openMenu(at, [&](NUIContextMenu& menu) {
        for (const auto& stage : Albums::statuses()) {
            auto item = std::make_shared<NUIContextMenuItem>(Albums::stageName(stage));
            item->setChecked(stage == row.stage);
            item->setOnClick([this, folder = m_open, id = row.id, stage]() { change([folder, id, stage]() { return Albums::setStage(folder, id, stage); }); });
            menu.addItem(item);
        }
        menu.addSeparator();
        menu.addItem("Your own...", [this, row]() { startEdit(Edit::Stage, row); });
    });
}

void AuditionAlbumsPage::addMenu(const Point& at) {
    openMenu(at, [&](NUIContextMenu& menu) {
        size_t shown = 0;
        for (const size_t i : m_shelf.loose) {
            if (shown++ == 8) break;
            menu.addItem(m_shelf.songs[i].name, [this, file = m_shelf.songs[i].file]() { addToOpen(file); });
        }
        if (shown) menu.addSeparator();
        if (m_hooks.pickProject) menu.addItem("Choose a project...", [this]() { m_hooks.pickProject([this](const std::string& f) { addToOpen(f); }); });
        if (m_hooks.pickSound) menu.addItem("Choose a sound...", [this]() { m_hooks.pickSound([this](const std::string& f) { addToOpen(f); }); });
    });
}

// ---------------------------------------------------------------------------------------------------------------
// The mouse
// ---------------------------------------------------------------------------------------------------------------

void AuditionAlbumsPage::hover(const Point& p) {
    m_hot.clear();
    m_hoverItem = m_hoverSong = m_hoverSwitch = -1;
    const auto pick = [&](const Rect& r, const char* name) { if (r.contains(p)) m_hot = name; };
    const auto segment = [&](const Rect& r, int count) { if (r.contains(p)) m_hoverSwitch = std::clamp(static_cast<int>((p.x - r.x) / r.width * static_cast<float>(count)), 0, count - 1); };
    const auto item = [&](const std::vector<Rect>& rects, const Rect& in, int& out) {
        for (size_t i = 0; i < rects.size() && in.contains(p); ++i) if (rects[i].contains(p)) out = static_cast<int>(i);
    };
    if (m_mode == Mode::Shelf) {
        const auto l = shelfLayout();
        pick(l.newAlbum, "new");
        pick(l.showAll, "all");
        segment(l.filter, AlbumsWords::kFilterCount);
        std::vector<Rect> tiles;
        for (size_t i = 0; i < l.covers.size(); ++i) tiles.push_back(l.tile(i));
        item(tiles, l.view, m_hoverItem);
        item(l.songs, l.view, m_hoverSong);
    } else if (m_mode == Mode::Maker) {
        const auto l = makerLayout();
        pick(l.crumb, "back"); pick(l.cover, "cover"); pick(l.change, "change"); pick(l.cancel, "cancel"); pick(l.create, "create");
        segment(l.kinds, AlbumsWords::kKindCount);
        item(l.rows, l.list, m_hoverItem);
        item(l.order, l.rail, m_hoverSong);
    } else {
        const auto l = albumLayout();
        pick(l.crumb, "back"); pick(l.cover, "cover"); pick(l.play, "play"); pick(l.add, "add");
        item(l.rows, l.list, m_hoverItem);
        if (m_hoverItem >= 0) {
            const size_t i = static_cast<size_t>(m_hoverItem);
            pick(l.stage(i), "stage");
            if (m_view.rows[i].linked && !m_view.rows[i].found) pick(l.find(i), "find");
        }
    }
}

bool AuditionAlbumsPage::pressShelf(const Point& p, bool right) {
    const auto l = shelfLayout();
    const auto cards = shownCards();
    const auto loose = shownLoose();
    if (m_hoverItem >= 0) {
        const auto& card = m_shelf.cards[cards[static_cast<size_t>(m_hoverItem)]];
        if (right) cardMenu(card, p);
        else showAlbum(std::string(card.folder));
        return true;
    }
    if (m_hoverSong >= 0) {
        if (right) songMenu(m_shelf.songs[loose[static_cast<size_t>(m_hoverSong)]], p);
        else { m_pressed = Drag::LooseSong; m_pressIndex = loose[static_cast<size_t>(m_hoverSong)]; }
        return true;
    }
    if (right) return true;
    if (m_hot == "new") showMaker();
    else if (m_hot == "all" && m_shelf.loose.size() > kFewLoose) { m_allLoose = !m_allLoose; m_scroll = std::min(m_scroll, maxScroll()); }
    else if (m_hoverSwitch >= 0) { m_filter = static_cast<Albums::Filter>(m_hoverSwitch); m_scroll = 0.0f; }
    return true;
}

bool AuditionAlbumsPage::pressMaker(const Point&) {
    if (m_hoverItem >= 0) {
        const auto rows = offered();
        const size_t row = static_cast<size_t>(m_hoverItem);
        if (row < rows.size()) {
            const size_t i = rows[row];
            togglePick(i < m_added.size() ? m_added[i] : m_shelf.songs[i - m_added.size()]);
        } else if (m_hooks.pickSound) { // the last row: a sound from anywhere
            m_hooks.pickSound([this](const std::string& file) {
                run(m_looks, [this, file]() -> std::function<void()> {
                    const Albums::Song song = Albums::describe(file);
                    return [this, song]() {
                        if (m_mode != Mode::Maker || pickOf(song.file) >= 0) return;
                        m_added.insert(m_added.begin(), song);
                        m_picks.push_back(song);
                    };
                });
            });
        }
        return true;
    }
    if (m_hoverSong >= 0) { m_pressed = Drag::PickOrder; m_pressIndex = static_cast<size_t>(m_hoverSong); return true; }
    if (m_hot == "back" || m_hot == "cancel") showShelf();
    else if (m_hot == "create") create();
    else if (m_hot == "cover") pickCoverFor({});
    else if (m_hot == "change" && m_hooks.pickFolder) m_hooks.pickFolder([this](const std::string& folder) { m_root = folder; setDirty(true); });
    else if (m_hoverSwitch >= 0) m_kind = m_hoverSwitch;
    return true;
}

bool AuditionAlbumsPage::pressAlbum(const Point& p, bool right, bool twice) {
    if (m_hoverItem >= 0) {
        const size_t i = static_cast<size_t>(m_hoverItem);
        if (right) rowMenu(i, p);
        else if (m_hot == "find") find(m_view.rows[i]);
        else if (m_hot == "stage") stageMenu(i, {albumLayout().stage(i).x, albumLayout().stage(i).bottom()});
        else {
            m_selected = m_view.rows[i].id;
            if (twice) playFrom(i);
            else if (!m_view.readOnly) { m_pressed = Drag::AlbumRow; m_pressIndex = i; }
        }
        return true;
    }
    if (right) return true;
    if (m_hot == "back") showShelf();
    else if (m_hot == "play") playFrom(0);
    else if (m_hot == "add" && !m_view.readOnly) addMenu({albumLayout().add.x, albumLayout().add.bottom() + 4.0f});
    else if (m_hot == "cover" && !m_view.readOnly) pickCoverFor(m_open);
    else m_selected.clear();
    return true;
}

void AuditionAlbumsPage::drop(const Point& p) {
    const Drag what = m_drag;
    m_drag = m_pressed = Drag::None;
    if (what == Drag::LooseSong && m_dropCard >= 0 && m_pressIndex < m_shelf.songs.size()) {
        const auto& card = m_shelf.cards[static_cast<size_t>(m_dropCard)];
        addTo(card.folder, card.name, m_shelf.songs[m_pressIndex]);
    } else if (what == Drag::PickOrder && m_pressIndex < m_picks.size()) {
        const auto song = m_picks[m_pressIndex];
        m_picks.erase(m_picks.begin() + static_cast<std::ptrdiff_t>(m_pressIndex));
        const size_t to = std::min(m_gap > m_pressIndex ? m_gap - 1 : m_gap, m_picks.size());
        m_picks.insert(m_picks.begin() + static_cast<std::ptrdiff_t>(to), song);
    } else if (what == Drag::AlbumRow && m_pressIndex < m_view.rows.size()) {
        const size_t to = m_gap > m_pressIndex ? m_gap - 1 : m_gap;
        if (to != m_pressIndex) {
            const auto row = m_view.rows[m_pressIndex]; // moved on screen at once; the file follows
            m_view.rows.erase(m_view.rows.begin() + static_cast<std::ptrdiff_t>(m_pressIndex));
            m_view.rows.insert(m_view.rows.begin() + static_cast<std::ptrdiff_t>(std::min(to, m_view.rows.size())), row);
            change([folder = m_open, id = row.id, to]() { return Albums::moveSong(folder, id, to); });
        }
    }
    m_dropCard = -1;
    hover(p);
}

bool AuditionAlbumsPage::onMouseEvent(const NUIMouseEvent& event) {
    if (!isVisible()) return false;
    const Point p = event.position;
    if (m_menu) { // an open menu gets the first word
        if (m_menu->onMouseEvent(event)) return true;
        if (event.pressed) { closeMenu(); setDirty(true); return true; }
    }
    m_pointer = p;

    if (m_drag != Drag::None || m_pressed != Drag::None) {
        if (event.released && event.button == NUIMouseButton::Left) {
            if (m_drag != Drag::None) drop(p);
            m_pressed = Drag::None;
            setDirty(true);
            return true;
        }
        if (event.type == NUIMouseEventType::Move) {
            if (m_drag == Drag::None && std::hypot(p.x - m_pressAt.x, p.y - m_pressAt.y) > 6.0f) m_drag = m_pressed;
            if (m_drag == Drag::LooseSong) {
                m_dropCard = -1;
                const auto l = shelfLayout();
                const auto cards = shownCards();
                for (size_t i = 0; i < l.covers.size(); ++i)
                    if (l.tile(i).contains(p) && l.view.contains(p) && m_shelf.cards[cards[i]].state == Albums::LoadState::Ok) m_dropCard = static_cast<int>(cards[i]);
            }
            if (m_drag == Drag::PickOrder) m_gap = AuditionAlbumsLayout::gapAt(makerLayout().order, p.y);
            if (m_drag == Drag::AlbumRow) m_gap = AuditionAlbumsLayout::gapAt(albumLayout().rows, p.y);
            setDirty(true);
            return true;
        }
    }
    if (!getBounds().contains(p)) return false;

    // The text boxes first; a press anywhere else gives the keyboard back.
    for (const auto& f : {m_name, m_search, m_notes, m_edit}) {
        if (!f->isVisible()) continue;
        if (f->getBounds().contains(p) || (event.type == NUIMouseEventType::Move && f->isFocused())) {
            if (event.pressed && !f->isFocused()) f->setFocused(true);
            if (f->onMouseEvent(event) || f->getBounds().contains(p)) { hover(p); setDirty(true); return true; }
        } else if (event.pressed && f->isFocused()) {
            if (f == m_edit) endEdit(true);
            else f->setFocused(false);
        }
    }

    if (event.type == NUIMouseEventType::Move) { hover(p); setDirty(true); return true; }
    if (event.type == NUIMouseEventType::Scroll) {
        m_scroll = std::clamp(m_scroll - event.wheelDelta * kWheelNotchPx, 0.0f, maxScroll());
        hover(p);
        setDirty(true);
        return true;
    }
    if (!event.pressed || (event.button != NUIMouseButton::Left && event.button != NUIMouseButton::Right)) return true;
    hover(p); // the page may have changed under a still pointer
    m_pressAt = p;
    const bool right = event.button == NUIMouseButton::Right;
    setDirty(true);
    if (m_mode == Mode::Shelf) return pressShelf(p, right);
    if (m_mode == Mode::Maker) return right || pressMaker(p);
    const std::string on = m_hoverItem >= 0 ? m_view.rows[static_cast<size_t>(m_hoverItem)].id : std::string();
    const bool twice = !right && !on.empty() && on == m_lastPressed && m_clock - m_lastPress < kTwice;
    m_lastPress = twice ? -10.0 : m_clock;
    m_lastPressed = on;
    return pressAlbum(p, right, twice);
}

} // namespace Aestra

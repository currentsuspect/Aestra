// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "../AestraUI/Core/NUIComponent.h"
#include "../Core/AlbumView.h"
#include "../Core/AuditionAlbumsHooks.h"
#include "AuditionAlbumsLayout.h"
#include "NUIContextMenu.h"
#include "NUITextInput.h"

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace Aestra {

/**
 * @brief Audition's album pages (owner approved the drawings 24 Dec 2026): the shelf of albums with the songs on none of
 * them, the page a new album is made on, and one album's own page. Albums are read and written on a worker; the page
 * draws what came back last, so a slow disk never holds up the window.
 */
class AuditionAlbumsPage : public AestraUI::NUIComponent {
public:
    enum class Mode { Shelf, Maker, Album };
    struct PlayItem {
        std::string file, title, line; ///< line is the second one in the player: "Track 3 of 6 · Night Shift"
    };

    AuditionAlbumsPage();
    ~AuditionAlbumsPage() override;

    void onRender(AestraUI::NUIRenderer& renderer) override;
    void onUpdate(double deltaTime) override;
    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override;

    void setHooks(AuditionAlbumsHooks hooks);
    /// Plays these in order, starting at the index.
    void setOnPlay(std::function<void(const std::vector<PlayItem>&, size_t)> cb) { m_onPlay = std::move(cb); }
    /// The file that is playing now, so its row can say so.
    void setPlaying(const std::string& file);
    /// Read the albums and the known projects again (when the page is shown, and after a bounce).
    void refresh();
    /// Leaving the page: keep what was typed, and give the keyboard back.
    void leave();
    bool dragActive() const { return m_drag != Drag::None; }

    Mode mode() const { return m_mode; }
    void showShelf();
    void showMaker();
    void showAlbum(const std::string& folder);

private:
    using Rect = AestraUI::NUIRect;
    using Point = AestraUI::NUIPoint;
    enum class Drag { None, LooseSong, PickOrder, AlbumRow };
    enum class Edit { None, Stage, Title };

    struct Shelf {
        std::vector<Albums::Card> cards;
        std::vector<Albums::Song> songs; ///< every known project, newest first
        std::vector<size_t> loose;       ///< the ones on no album
        bool damaged = false;            ///< the list of albums is there but cannot be read
        bool read = false;
    };
    struct Picture {
        uint32_t texture = 0;
        std::vector<uint8_t> rgba; ///< waiting for the renderer
        int size = 0;
        bool asked = false;
    };
    /// Jobs run one after another on their own thread and give back what to do on the UI thread. Shared with it, so a
    /// page that is gone before a job ends is not touched.
    struct Work {
        std::mutex mutex;
        std::deque<std::function<std::function<void()>()>> jobs;
        std::vector<std::function<void()>> done;
        bool running = false;
    };
    static void run(const std::shared_ptr<Work>& work, std::function<std::function<void()>()> job);
    void finish(const std::shared_ptr<Work>& work);
    /// Runs a change to an album, says why if it fails, then reads the album again.
    void change(std::function<Albums::Outcome()> edit, std::string said = {});

    // What the pages show.
    std::vector<size_t> shownCards() const;
    std::vector<size_t> shownLoose() const;
    std::vector<size_t> offered() const; ///< songs on the New album page, filtered by its search
    int pickOf(const std::string& file) const;
    std::string makerFolder() const;
    AuditionAlbumsLayout::Shelf shelfLayout() const;
    AuditionAlbumsLayout::Maker makerLayout() const;
    AuditionAlbumsLayout::Album albumLayout() const;
    float maxScroll() const;
    void say(std::string message, bool problem = false);

    // What they do.
    void setMode(Mode mode);
    void placeFields();
    void togglePick(const Albums::Song& song);
    void create();
    void readOpenAlbum();
    void playFrom(size_t row);
    void addToOpen(const std::string& file);
    void addTo(const std::string& folder, const std::string& albumName, const Albums::Song& song);
    void find(const Albums::Row& row);
    void startEdit(Edit what, const Albums::Row& row);
    void endEdit(bool keep);
    void saveNotes();
    void openMenu(const Point& at, const std::function<void(AestraUI::NUIContextMenu&)>& fill);
    void closeMenu();
    void songMenu(const Albums::Song& song, const Point& at);
    void cardMenu(const Albums::Card& card, const Point& at);
    void rowMenu(size_t row, const Point& at);
    void stageMenu(size_t row, const Point& at);
    void addMenu(const Point& at);
    void pickCoverFor(const std::string& folder);
    void hover(const Point& p);
    bool pressShelf(const Point& p, bool right);
    bool pressMaker(const Point& p);
    bool pressAlbum(const Point& p, bool right, bool twice);
    void drop(const Point& p);

    // Drawing (AuditionAlbumsDraw.cpp).
    void drawShelf(AestraUI::NUIRenderer& r);
    void drawMaker(AestraUI::NUIRenderer& r);
    void drawAlbum(AestraUI::NUIRenderer& r);
    void drawPicture(AestraUI::NUIRenderer& r, const Rect& at, const std::string& file, const std::string& name, const AestraUI::NUIColor& bed);
    void drawDragged(AestraUI::NUIRenderer& r);
    void drawMessage(AestraUI::NUIRenderer& r);

    AuditionAlbumsHooks m_hooks;
    std::function<void(const std::vector<PlayItem>&, size_t)> m_onPlay;
    std::shared_ptr<Work> m_edits = std::make_shared<Work>(); ///< reading and changing albums, in order
    std::shared_ptr<Work> m_looks = std::make_shared<Work>(); ///< pictures and searches, which may take a while

    Mode m_mode{Mode::Shelf};
    float m_scroll{0.0f};
    Shelf m_shelf;
    Albums::Filter m_filter{Albums::Filter::All};
    bool m_allLoose{false};

    int m_kind{0};
    std::string m_coverPick, m_root;
    std::vector<Albums::Song> m_picks;
    std::vector<Albums::Song> m_added; ///< files chosen by hand on the New album page
    bool m_making{false};

    std::string m_open; ///< the album on screen
    Albums::View m_view;
    bool m_viewRead{false};
    std::string m_selected; ///< the row's id
    bool m_notesChanged{false};
    double m_notesIdle{0.0};
    std::string m_finding; ///< the id of the song being looked for

    std::string m_hot; ///< which button is under the pointer
    int m_hoverItem{-1}, m_hoverSong{-1}, m_hoverSwitch{-1};
    Point m_pointer, m_pressAt;
    Drag m_pressed{Drag::None}, m_drag{Drag::None};
    size_t m_pressIndex{0};
    int m_dropCard{-1};
    size_t m_gap{0};

    std::string m_message, m_playing;
    bool m_problem{false};
    double m_messageLeft{0.0};
    double m_clock{0.0}, m_lastPress{-10.0};
    std::string m_lastPressed;

    std::shared_ptr<AestraUI::NUITextInput> m_name, m_search, m_notes, m_edit;
    Edit m_editing{Edit::None};
    std::string m_editId;
    std::shared_ptr<AestraUI::NUIContextMenu> m_menu;
    std::map<std::string, Picture> m_pictures;
};

} // namespace Aestra

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

/**
 * @file AuditionHub.h
 * @brief The Audition mode's shell (FD-26, V81-A): navigation at the left, a player bar along the bottom, and pages
 * of tiles between them: the project's bounces and the reference tracks. The queue is one page of the hub; the bar
 * along the bottom is the one player, on every page.
 */

#include "../AestraUI/Core/NUIComponent.h"
#include "../Core/AuditionCompare.h"
#include "../Core/AuditionLibrary.h"
#include "AuditionAlbumsPage.h"
#include "AuditionBounceTile.h"
#include "AuditionEngine.h"
#include "AuditionFilesPage.h"
#include "AuditionHubLayout.h"
#include "AuditionQueuePage.h"
#include "NUIContextMenu.h"

#include <atomic>
#include <functional>
#include <map>
#include <optional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace Aestra {

class AuditionHub : public AestraUI::NUIComponent {
public:
    using Page = AuditionHubLayout::Page;

    explicit AuditionHub(std::shared_ptr<Audio::AuditionEngine> engine);
    ~AuditionHub() override;

    void onRender(AestraUI::NUIRenderer& renderer) override;
    void onUpdate(double deltaTime) override;
    void onResize(int width, int height) override;
    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override;
    bool onKeyEvent(const AestraUI::NUIKeyEvent& event) override;

    // What the queue page always did; the app's existing wiring keeps working through these.
    void setOnPlayRequest(std::function<void()> cb);
    void setOnActiveTrackPathChanged(std::function<void(const std::string&)> cb);
    void addFileToQueue(const std::string& filePath, bool isReference = false);
    void addTimelineTrack(uint32_t trackId, const std::string& trackName);

    struct Project {
        std::string name;
        std::string path;
    };
    void setProjectProvider(std::function<Project()> provider) { m_projectProvider = std::move(provider); }
    void setLibraryFile(std::string file);
    /// The user asked to import a reference: the app picks a file and calls addReference.
    void setOnImportReference(std::function<void()> cb) { m_onImportReference = std::move(cb); }
    /// The user asked to bounce the timeline now: the app starts a job off the UI thread and hands it back at once.
    void setOnBounceNow(std::function<std::shared_ptr<BounceJob>()> cb) { m_onBounceNow = std::move(cb); }
    void addReference(const std::string& path);
    /// Albums: where they are kept, and the pickers the pages open.
    void setAlbumsHooks(AuditionAlbumsHooks hooks) { m_albums->setHooks(std::move(hooks)); }

    /// Re-read the project's bounces and the reference list (the hub does this when it is shown, and every few seconds).
    void refresh();
    void setPage(Page page);
    Page getPage() const { return m_page; }
    const std::vector<AuditionLibrary::Item>& versions() const { return m_versions; }
    const std::vector<AuditionLibrary::Item>& references() const { return m_references; }
    void play(const AuditionLibrary::Item& item);
    /// The page of one mix or reference: starts it playing and measures it.
    void openItem(const AuditionLibrary::Item& item);
    /// Set a reference beside the open item: both are measured, the reference is turned to the mix's level, and A/B works.
    void chooseReference(const AuditionLibrary::Item& reference);
    void clearReference();
    bool hasResult() const { return m_result != nullptr; }
    const AuditionCompare::Result* result() const { return m_result.get(); }
    double referenceNudgeDb() const { return m_nudgeDb; }
    void nudgeReference(double db);

    /// Which tab of the item page is showing (Overview, Tonal, Dynamics, Stereo, Sections).
    using ItemTab = AuditionHubLayout::Tab;
    void setItemTab(ItemTab tab) { m_tab = tab; m_tabScroll = 0.0f; setDirty(true); }
    ItemTab itemTab() const { return m_tab; }

    bool filesDragActive() const { return (m_files && m_files->dragActive()) || (m_albums && m_albums->dragActive()); }

    // For tests and hit-testing.
    bool getNavCenter(Page page, AestraUI::NUIPoint& out) const;
    bool getTileCenter(size_t shelf, size_t tile, AestraUI::NUIPoint& out) const;

private:
    struct Tile {
        enum class Kind { Item, BounceNow, Import } kind = Kind::Item;
        AuditionLibrary::Item item;
    };
    struct ShelfModel {
        std::string title;
        std::string link;   ///< the quiet text at the right of the header ("Import...")
        std::vector<Tile> tiles;
    };
    std::vector<ShelfModel> shelfModels() const;
    std::vector<AuditionLibrary::Item> filtered(const std::vector<AuditionLibrary::Item>& items) const;
    AestraUI::NUIRect pageArea() const;
    float shelvesTop() const;

    void renderNav(AestraUI::NUIRenderer& r, const AuditionHubLayout::Frame& f);
    void renderPage(AestraUI::NUIRenderer& r, const AuditionHubLayout::Frame& f);
    void renderPlayer(AestraUI::NUIRenderer& r, const AuditionHubLayout::Frame& f);
    void renderBounceFill(AestraUI::NUIRenderer& r, const AestraUI::NUIRect& cover); ///< the running bounce, filling up
    void openListenOnMenu(const AestraUI::NUIPoint& at);
    void applyPendingReferences();
    std::vector<AuditionHubLayout::Shelf> layoutShelves() const;
    void layoutPlayerTexts();

    std::shared_ptr<Audio::AuditionEngine> m_engine;
    std::shared_ptr<AuditionQueuePage> m_queuePage;
    std::function<void(const std::string&)> m_onActiveTrackPathChanged;
    std::string m_lastEnginePath;
    std::shared_ptr<AuditionFilesPage> m_files;
    std::shared_ptr<AuditionAlbumsPage> m_albums;
    void playAlbum(const std::vector<AuditionAlbumsPage::PlayItem>& items, size_t start);
    void layoutQueuePage();

    // The item page and the comparison.
    void renderItemPage(AestraUI::NUIRenderer& r, const AuditionHubLayout::Frame& f);
    bool itemPageMouse(const AestraUI::NUIMouseEvent& event, const AuditionHubLayout::Frame& f);
    void openReferenceMenu(const AestraUI::NUIPoint& at);
    // The tabs other than Overview (AuditionHubTabs.cpp).
    void renderItemTab(AestraUI::NUIRenderer& r, const AuditionHubLayout::ItemFrame& p, const AuditionCompare::Side* mix);
    bool itemTabMouse(const AestraUI::NUIMouseEvent& event, const AuditionHubLayout::ItemFrame& p);
    ItemTab m_tab{ItemTab::Overview};
    float m_tabScroll{0.0f};    ///< how far the open tab is scrolled
    float m_tabContentH{0.0f};  ///< how tall the open tab drew, for the scroll limit
    void ensureSide(const std::string& path);
    void applySides();       ///< fold finished measurements in, and (re)build the comparison
    void rebuildResult();
    void applyToEngine();
    bool compareActive() const { return m_ref.has_value(); }
    AuditionLibrary::Item m_item;
    bool m_hasItem{false};
    std::optional<AuditionLibrary::Item> m_ref;
    std::shared_ptr<const AuditionCompare::Result> m_result;
    std::map<std::string, std::shared_ptr<const AuditionCompare::Side>> m_sides;
    struct SideShared {
        std::mutex mutex;
        std::vector<std::shared_ptr<const AuditionCompare::Side>> done;
        std::vector<std::string> failed;
        std::atomic<int> working{0};
    };
    std::shared_ptr<SideShared> m_sideShared = std::make_shared<SideShared>();
    std::vector<std::string> m_requested;
    double m_nudgeDb{0.0};
    Page m_page{Page::Home};
    std::string m_search;
    float m_scroll{0.0f};
    int m_hoverNav{-1};
    int m_hoverShelf{-1}, m_hoverTile{-1};
    std::string m_hoverControl;
    unsigned m_tick{0};

    std::function<Project()> m_projectProvider;
    std::function<void()> m_onImportReference;
    std::function<std::shared_ptr<BounceJob>()> m_onBounceNow;
    AuditionBounceTile m_bounceTile;
    std::string m_bounceReplaced; ///< the badge a click was about to replace, for the line after
    std::string m_openBadge; ///< "v1" when the open version has a bounce, else empty (read in refresh)
    std::function<void()> m_onPlayRequest;
    void requestPlay(); ///< asks the app to silence other previews before the hub starts a track
    std::string m_libraryFile;
    std::vector<AuditionLibrary::Item> m_versions, m_references;
    std::string m_projectName;

    AuditionLibrary::Item m_now;
    bool m_hasNow{false};

    // References are measured off the UI thread; the results wait here until the UI thread applies them. Shared with
    // the worker so a hub that is gone before the measuring is done is not touched.
    struct Shared {
        std::mutex mutex;
        std::vector<AuditionLibrary::Reference> pending;
        std::atomic<int> measuring{0};
    };
    std::shared_ptr<Shared> m_shared = std::make_shared<Shared>();
    std::vector<AuditionLibrary::Reference> m_refList;

    std::shared_ptr<AestraUI::NUIContextMenu> m_menu;
};

} // namespace Aestra

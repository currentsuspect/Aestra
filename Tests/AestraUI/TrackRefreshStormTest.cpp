// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// #994 / #673: a storm of track-row rebuilds must leave no freed row reachable.
//
// #994 is a heap-corruption abort (glibc "free(): chunks in smallbin corrupted")
// caught during Arsenal playback while refreshTracks() rebuilt every track row
// about eleven times a minute. It has never been reproduced on demand. This test
// drives that storm through the real TrackManagerUI hierarchy, in-process and
// deterministic, so a sanitizer build names any row or lane that is used after
// a rebuild freed it:
//
//   - full rebuilds from paint (lazy), from the history path and from menus;
//   - paint passes through a renderer that keeps a texture ledger, so a texture
//     drawn after it was deleted is counted rather than silently ignored;
//   - pointer traffic over headers and clips, including right-click menus that
//     stay open across a rebuild and are then clicked;
//   - model edits that skip the rebuild (Muse undo and Muse lane edits do not go
//     through refreshAfterHistoryChange(), #994 hunt round 1).
//
// It also settles the first box of #673: after each rebuild settles, the number
// of live track rows equals the number of rows the manager shows.

#include "../Support/NullRenderer.h"
#include "NUIComponent.h"
#include "NUIContextMenu.h"
#include "NUIThemeSystem.h"
#include "PatternManager.h"
#include "PlaylistModel.h"
#include "TrackManager.h"
#include "TrackManagerUI.h"
#include "TrackUIComponent.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

using namespace Aestra::Audio;

namespace {

int g_failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        std::cout << "[FAIL] " << message << '\n';
        ++g_failures;
    }
}

/** @brief Fixed-seed generator: the storm is the same on every run and every platform. */
struct Rng {
    uint64_t state;
    explicit Rng(uint64_t seed) : state(seed) {}
    uint32_t next() {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        return static_cast<uint32_t>(state);
    }
    uint32_t below(uint32_t n) { return n == 0 ? 0 : next() % n; }
    float unit() { return static_cast<float>(next() & 0xFFFFFF) / static_cast<float>(0x1000000); }
};

/**
 * @brief NullRenderer with a texture ledger.
 *
 * Each live texture owns a heap copy of its pixels, as the GL driver does, so a
 * sanitizer sees the same allocation pattern. A draw of a texture that was
 * deleted (or never existed) is counted: in the GL renderer that draws a freed
 * name or, once the name is reused, a different image.
 */
class LedgerRenderer : public Aestra::Testing::NullRenderer {
public:
    uint32_t createTexture(const uint8_t* data, int width, int height) override {
        if (width <= 0 || height <= 0)
            return 0;
        std::vector<uint8_t> pixels(static_cast<size_t>(width) * static_cast<size_t>(height) * 4u, 0);
        if (data)
            std::copy(data, data + pixels.size(), pixels.begin());
        const uint32_t id = m_next++;
        m_live.emplace(id, std::move(pixels));
        return id;
    }
    void deleteTexture(uint32_t id) override {
        if (id != 0)
            m_live.erase(id);
    }
    void drawTexture(uint32_t id, const AestraUI::NUIRect&, const AestraUI::NUIRect&) override {
        if (id == 0)
            return;
        if (m_live.find(id) == m_live.end())
            ++staleDraws;
    }
    int staleDraws = 0;

private:
    std::unordered_map<uint32_t, std::vector<uint8_t>> m_live;
    uint32_t m_next = 1;
};

/// One renderer for the whole run, as in the app: the SVG icon cache is process-wide and
/// keeps texture names across managers, so a second renderer would see names it never made.
LedgerRenderer& sharedRenderer() {
    static LedgerRenderer renderer;
    return renderer;
}

AestraUI::NUIMouseEvent mouse(AestraUI::NUIMouseEventType type, AestraUI::NUIPoint at,
                              AestraUI::NUIMouseButton button = AestraUI::NUIMouseButton::None) {
    AestraUI::NUIMouseEvent event;
    event.type = type;
    event.position = at;
    event.button = button;
    event.pressed = type == AestraUI::NUIMouseEventType::Down;
    event.released = type == AestraUI::NUIMouseEventType::Up;
    return event;
}

std::shared_ptr<AestraUI::NUIContextMenu> visibleMenu(const AestraUI::NUIComponent& node) {
    for (const auto& child : node.getChildren()) {
        if (auto menu = std::dynamic_pointer_cast<AestraUI::NUIContextMenu>(child)) {
            if (menu->isVisible())
                return menu;
        }
        if (child) {
            if (auto nested = visibleMenu(*child))
                return nested;
        }
    }
    return nullptr;
}

size_t countRows(const AestraUI::NUIComponent& node) {
    size_t n = 0;
    for (const auto& child : node.getChildren())
        if (std::dynamic_pointer_cast<TrackUIComponent>(child))
            ++n;
    return n;
}

constexpr float kWidth = 1400.0f;
constexpr float kHeight = 900.0f;

struct Fixture {
    std::shared_ptr<TrackManager> trackManager;
    std::shared_ptr<AestraUI::NUIComponent> root;
    std::shared_ptr<TrackManagerUI> manager;
    std::vector<PatternID> patterns;
    int auditionSends = 0;
    size_t auditionNameBytes = 0;

    void build(int trackCount) {
        trackManager = std::make_shared<TrackManager>();
        manager = std::make_shared<TrackManagerUI>(trackManager);
        manager->setBounds(AestraUI::NUIRect(0.0f, 0.0f, kWidth, kHeight));
        root = std::make_shared<AestraUI::NUIComponent>();
        root->setBounds(AestraUI::NUIRect(0.0f, 0.0f, kWidth, kHeight));
        root->addChild(manager);
        manager->setOnSendToAudition([this](uint32_t, const std::string& name) {
            ++auditionSends;
            auditionNameBytes += name.size(); // reads the lane's name the way the app does
        });

        auto& patternManager = trackManager->getPatternManager();
        for (int p = 0; p < 4; ++p) {
            MidiPayload payload;
            for (int n = 0; n < 12; ++n)
                payload.notes.push_back(MidiNote{36 + n, n * 0.25, 0.25, 0.8f});
            patterns.push_back(patternManager.createMidiPattern("Pattern " + std::to_string(p), 4.0, payload));
        }
        for (int t = 0; t < trackCount; ++t)
            manager->addTrack("Track " + std::to_string(t + 1));
        addClips();
        manager->refreshTracks();
    }

    void addClips() {
        auto& playlist = trackManager->getPlaylistModel();
        for (size_t i = 0; i < playlist.getLaneCount(); ++i) {
            const auto laneId = playlist.getLaneId(i);
            playlist.addClipFromPattern(laneId, patterns[i % patterns.size()], static_cast<double>(i % 8), 4.0);
        }
    }

    void frame(LedgerRenderer& renderer) {
        root->onUpdate(1.0 / 60.0);
        root->onRender(renderer);
    }
};

/** @brief One step of the storm. Returns a short name for the failure report. */
const char* stormStep(Fixture& f, LedgerRenderer& renderer, Rng& rng) {
    auto& history = f.trackManager->getCommandHistory();
    auto& playlist = f.trackManager->getPlaylistModel();
    const AestraUI::NUIPoint at(rng.unit() * kWidth, rng.unit() * kHeight);
    const AestraUI::NUIPoint header(rng.unit() * 180.0f, rng.unit() * kHeight);

    switch (rng.below(12)) {
    case 0: // Ctrl+Z / Ctrl+Y through the app's history path: undo, then rebuild everything
        if (rng.below(2) ? history.undo() : history.redo())
            f.manager->refreshTracks();
        return "history+rebuild";
    case 1: // Muse undo/redo: the model changes, no rebuild follows
        (void)(rng.below(2) ? history.undo() : history.redo());
        return "history without rebuild";
    case 2: // A lane added outside the UI (Muse, import): the lane vector may move
        playlist.createLane("Muse lane");
        return "lane added without rebuild";
    case 3: { // A lane removed outside the UI
        if (playlist.getLaneCount() > 4)
            playlist.removeLane(playlist.getLaneId(rng.below(static_cast<uint32_t>(playlist.getLaneCount()))));
        return "lane removed without rebuild";
    }
    case 4: // Add a track through the UI (command + rebuild)
        f.manager->addTrack("Storm track");
        return "addTrack";
    case 5: // Right-click a header: opens the track menu, which outlives a rebuild
        AestraUI::NUIComponent::dispatchMouseEvent(
            f.root.get(), mouse(AestraUI::NUIMouseEventType::Down, header, AestraUI::NUIMouseButton::Right));
        AestraUI::NUIComponent::dispatchMouseEvent(
            f.root.get(), mouse(AestraUI::NUIMouseEventType::Up, header, AestraUI::NUIMouseButton::Right));
        return "header right-click";
    case 6: { // Click an entry of whatever menu is open, as the producer would after the rebuild
        auto menu = visibleMenu(*f.root);
        if (!menu)
            return "no menu";
        const auto items = menu->getItems();
        if (items.empty())
            return "empty menu";
        const auto& item = items[rng.below(static_cast<uint32_t>(items.size()))];
        if (item && item->isEnabled() && item->getOnClick()) {
            const auto onClick = item->getOnClick();
            menu->hide();
            onClick();
        }
        return "menu item";
    }
    case 7: // Left press-move-release anywhere (header keys, clips, empty grid)
        AestraUI::NUIComponent::dispatchMouseEvent(
            f.root.get(), mouse(AestraUI::NUIMouseEventType::Down, at, AestraUI::NUIMouseButton::Left));
        AestraUI::NUIComponent::dispatchMouseEvent(f.root.get(), mouse(AestraUI::NUIMouseEventType::Move, at));
        AestraUI::NUIComponent::dispatchMouseEvent(
            f.root.get(), mouse(AestraUI::NUIMouseEventType::Up, at, AestraUI::NUIMouseButton::Left));
        return "left click";
    case 8: // Hover sweep
        AestraUI::NUIComponent::dispatchMouseEvent(f.root.get(), mouse(AestraUI::NUIMouseEventType::Move, at));
        return "hover";
    case 9: // A rebuild requested from paint
        f.manager->refreshTracks();
        f.frame(renderer);
        return "rebuild+paint";
    default:
        f.frame(renderer);
        return "paint";
    }
}

void testRebuildStormLeavesNoFreedRowReachable() {
    Fixture f;
    f.build(50);
    LedgerRenderer& renderer = sharedRenderer();
    f.frame(renderer);

    Rng rng(0x994u);
    constexpr int kSteps = 4000;
    for (int step = 0; step < kSteps; ++step) {
        stormStep(f, renderer, rng);
        if (step % 7 == 0)
            f.frame(renderer);
    }
    // Settle: one rebuild and paint, then every row the manager shows is a live row.
    f.manager->refreshTracks();
    f.frame(renderer);

    check(renderer.staleDraws == 0,
          "no texture is drawn after it was deleted (stale draws: " + std::to_string(renderer.staleDraws) + ")");
    check(TrackUIComponent::liveInstanceCount() == static_cast<int>(countRows(*f.manager)),
          "#673: live track rows (" + std::to_string(TrackUIComponent::liveInstanceCount()) +
              ") equal the rows shown (" + std::to_string(countRows(*f.manager)) + ") after the storm settles");
    std::cout << "storm: " << kSteps << " steps, " << f.manager->refreshCount() << " rebuilds, "
              << f.auditionSends << " audition sends\n";
}

// The Send to Audition entry of a track menu must not read a lane that moved
// after the menu was built. PlaylistModel keeps lanes in a vector, so adding a
// lane can move every lane; a row callback that kept a PlaylistLane* then reads
// freed memory (ASan: heap-use-after-free) or another lane's name.
void testSendToAuditionAfterLaneVectorMoves() {
    Fixture f;
    f.build(3);
    LedgerRenderer& renderer = sharedRenderer();
    f.frame(renderer);

    // Open the first row's menu.
    const AestraUI::NUIPoint header(40.0f, 0.0f);
    std::shared_ptr<TrackUIComponent> firstRow;
    for (const auto& child : f.manager->getChildren()) {
        if (auto row = std::dynamic_pointer_cast<TrackUIComponent>(child)) {
            firstRow = row;
            break;
        }
    }
    check(firstRow != nullptr, "the manager shows a track row");
    if (!firstRow)
        return;
    const auto rowBounds = firstRow->getBounds();
    const AestraUI::NUIPoint at(rowBounds.x + 30.0f, rowBounds.y + rowBounds.height * 0.5f);
    AestraUI::NUIComponent::dispatchMouseEvent(
        f.root.get(), mouse(AestraUI::NUIMouseEventType::Down, at, AestraUI::NUIMouseButton::Right));
    AestraUI::NUIComponent::dispatchMouseEvent(
        f.root.get(), mouse(AestraUI::NUIMouseEventType::Up, at, AestraUI::NUIMouseButton::Right));
    auto menu = visibleMenu(*f.root);
    check(menu != nullptr, "right-click on a header opens the track menu");
    if (!menu)
        return;

    // The lane vector grows past its capacity while the menu is open (a Muse edit, an import).
    auto& playlist = f.trackManager->getPlaylistModel();
    const std::string firstName = playlist.getLane(firstRow->getLaneId())->name;
    for (int i = 0; i < 64; ++i)
        playlist.createLane("Moved " + std::to_string(i));

    std::function<void()> send;
    for (const auto& item : menu->getItems())
        if (item && item->getText() == "Send track to Audition")
            send = item->getOnClick();
    check(static_cast<bool>(send), "the track menu offers Send Track to Audition");
    if (!send)
        return;
    f.auditionNameBytes = 0;
    send();
    check(f.auditionSends == 1, "Send Track to Audition reaches the app once");
    check(f.auditionNameBytes == firstName.size(), "the audition send names the lane the menu was opened on");
}

// Rename Track must not touch the row the menu was opened on once a rebuild has
// freed it. Rebuilds are lazy and come from paint, so one can run while the menu
// is open; the entry then has to find the lane's current row, not keep the old one.
void testRenameAfterRebuildWhileMenuOpen() {
    Fixture f;
    f.build(3);
    LedgerRenderer& renderer = sharedRenderer();
    f.frame(renderer);

    AestraUI::NUIPoint at;
    PlaylistLaneID laneId;
    {
        std::shared_ptr<TrackUIComponent> firstRow;
        for (const auto& child : f.manager->getChildren())
            if ((firstRow = std::dynamic_pointer_cast<TrackUIComponent>(child)))
                break;
        check(firstRow != nullptr, "the manager shows a track row");
        if (!firstRow)
            return;
        const auto rowBounds = firstRow->getBounds();
        at = AestraUI::NUIPoint(rowBounds.x + 30.0f, rowBounds.y + rowBounds.height * 0.5f);
        laneId = firstRow->getLaneId();
    } // hold no reference: only the manager owns the row
    AestraUI::NUIComponent::dispatchMouseEvent(
        f.root.get(), mouse(AestraUI::NUIMouseEventType::Down, at, AestraUI::NUIMouseButton::Right));
    AestraUI::NUIComponent::dispatchMouseEvent(
        f.root.get(), mouse(AestraUI::NUIMouseEventType::Up, at, AestraUI::NUIMouseButton::Right));
    auto menu = visibleMenu(*f.root);
    check(menu != nullptr, "right-click on a header opens the track menu");
    if (!menu)
        return;

    const int rowsBefore = TrackUIComponent::liveInstanceCount();
    f.manager->refreshTracks(); // every row of the old generation is freed here
    f.frame(renderer);
    check(TrackUIComponent::liveInstanceCount() == rowsBefore, "a rebuild replaces rows one for one");

    std::function<void()> rename;
    for (const auto& item : menu->getItems())
        if (item && item->getText() == "Rename Track")
            rename = item->getOnClick();
    check(static_cast<bool>(rename), "the track menu offers Rename Track");
    if (!rename)
        return;
    menu->hide();
    rename(); // ASan: heap-use-after-free when the entry kept the freed row
    f.frame(renderer);
    check(f.trackManager->getPlaylistModel().getLane(laneId) != nullptr, "the lane is still there after rename starts");
}

// Closing the window with a track menu open. The menu hangs off the root, and the
// row that opened it detaches it in its destructor. When the root itself is torn
// down, the row goes while the root's child list is being destroyed, so the row
// must find the menu already let go of; otherwise it erases from that list mid-
// destruction and the menu is released twice (ASan: heap-use-after-free, glibc:
// a corrupted heap). Seen on ClipContextMenuReachabilityTest's teardown under ASan.
struct RowThatClosesItsMenu : AestraUI::NUIComponent {
    std::shared_ptr<AestraUI::NUIComponent> menu;
    bool* menuStillAttached = nullptr;
    ~RowThatClosesItsMenu() override {
        *menuStillAttached = menu->getParent() != nullptr;
        if (auto* parent = menu->getParent()) // what NUIContextMenu::detach does
            parent->removeChild(menu);
    }
};

void testTeardownWithMenuOpenReleasesItOnce() {
    bool menuStillAttached = false;
    {
        auto root = std::make_shared<AestraUI::NUIComponent>();
        auto row = std::make_shared<RowThatClosesItsMenu>();
        row->menu = std::make_shared<AestraUI::NUIComponent>();
        row->menuStillAttached = &menuStillAttached;
        root->addChild(row);
        root->addChild(row->menu);
    } // the root goes first, then its children
    check(!menuStillAttached, "a component being torn down lets go of its children before they are destroyed");
}

} // namespace

int main() {
    AestraUI::NUIThemeManager::getInstance();
    testSendToAuditionAfterLaneVectorMoves();
    testRenameAfterRebuildWhileMenuOpen();
    testTeardownWithMenuOpenReleasesItOnce();
    testRebuildStormLeavesNoFreedRowReachable();
    if (g_failures > 0) {
        std::cout << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "TrackRefreshStormTest passed\n";
    return 0;
}

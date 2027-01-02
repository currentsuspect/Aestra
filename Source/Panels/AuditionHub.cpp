// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "../AestraUI/Graphics/NUIDepth.h"
#include "../AestraUI/Core/NUISkin.h"
#include "AuditionHub.h"
#include "../AestraUI/Core/NUIWheel.h"
#include "AuditionFit.h"
#include "AuditionCover.h"

#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "../../AestraCore/include/AestraLog.h"
#include "Analysis/AudioAnalysis.h"
#include "IO/MiniAudioDecoder.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <thread>

using namespace AestraUI;

namespace Aestra {

namespace {

uint64_t nowMs() {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
}

std::string mmss(double seconds) {
    const int total = static_cast<int>(std::max(0.0, seconds));
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d:%02d", total / 60, total % 60);
    return buf;
}

NUIComponent* rootOf(NUIComponent* c) {
    while (c && c->getParent()) c = c->getParent();
    return c;
}

const char* pageName(AuditionHubLayout::Page p) {
    switch (p) {
        case AuditionHubLayout::Page::Home: return "Home";
        case AuditionHubLayout::Page::Project: return "This project";
        case AuditionHubLayout::Page::References: return "References";
        case AuditionHubLayout::Page::Queue: return "Files & queue";
        case AuditionHubLayout::Page::Search: return "Search";
        case AuditionHubLayout::Page::Item: return "";
    }
    return "";
}

} // namespace

AuditionHub::AuditionHub(std::shared_ptr<Audio::AuditionEngine> engine) : m_engine(std::move(engine)) {
    m_queuePage = std::make_shared<AuditionQueuePage>(m_engine);
    m_queuePage->setOnPlayIndex([this](size_t) { m_hasNow = false; if (m_onPlayRequest) m_onPlayRequest(); setDirty(true); });
    m_queuePage->setVisible(false);
    addChild(m_queuePage);
    m_files = std::make_shared<AuditionFilesPage>();
    m_files->setVisible(false);
    addChild(m_files);
    m_files->setOnPlay([this](const std::string& path) {
        AuditionLibrary::Item item;
        item.kind = AuditionLibrary::Item::Kind::Stem;
        item.id = "f:" + path;
        item.title = std::filesystem::path(path).stem().string();
        item.path = path;
        item.seed = AuditionLibrary::seedOf(item.title);
        play(item);
    });
    m_files->setOnAddReference([this](const std::string& path) { addReference(path); setPage(Page::References); });
}

AuditionHub::~AuditionHub() {
    if (m_menu) {
        if (auto* parent = m_menu->getParent()) parent->removeChild(m_menu);
    }
}

void AuditionHub::setOnPlayRequest(std::function<void()> cb) { m_onPlayRequest = std::move(cb); }
// Before the hub starts a track: the app silences every other preview, so a bounce or clip loop never plays under it.
void AuditionHub::requestPlay() { if (m_onPlayRequest) m_onPlayRequest(); }
void AuditionHub::setOnActiveTrackPathChanged(std::function<void(const std::string&)> cb) { m_onActiveTrackPathChanged = std::move(cb); }
void AuditionHub::addFileToQueue(const std::string& filePath, bool isReference) { if (m_engine) m_engine->addToQueue(filePath, isReference); }
void AuditionHub::addTimelineTrack(uint32_t trackId, const std::string& trackName) {
    if (m_engine) m_engine->addTimelineTrack(trackId, trackName);
    setPage(Page::Queue);  // "Send to Audition" lands where the thing it sent is
}

/// The Queue page: the files column at the left, the queue it feeds beside it.
void AuditionHub::layoutQueuePage() {
    const NUIRect area = pageArea();
    const float filesW = std::min(380.0f, area.width * 0.42f);
    m_files->setBounds({area.x, area.y, filesW, area.height});
    m_files->setVisible(m_page == Page::Queue);
    m_queuePage->setBounds({area.x + filesW, area.y, area.width - filesW, area.height});
}

void AuditionHub::setLibraryFile(std::string file) {
    m_libraryFile = std::move(file);
    m_refList = m_libraryFile.empty() ? std::vector<AuditionLibrary::Reference>{} : AuditionLibrary::load(m_libraryFile);
    refresh();
}

void AuditionHub::refresh() {
    const Project project = m_projectProvider ? m_projectProvider() : Project{};
    m_projectName = project.name;
    m_files->setProjectDir(project.path.empty() ? std::string() : std::filesystem::path(project.path).parent_path().string());
    m_versions.clear();
    m_openBadge.clear();
    if (!project.path.empty()) {
        const auto manifest = TakeManager::loadManifest(project.path);
        m_versions = AuditionLibrary::versionItems(project.name, project.path, manifest, nowMs());
        // The bounce tile says "Bounce again" when a click would replace the open version's bounce.
        if (const auto* open = manifest.ok ? manifest.activeTake() : nullptr)
            for (const auto& v : m_versions)
                if (v.id == "v:" + open->id) m_openBadge = v.badge;
    }
    m_references.clear();
    for (const auto& r : m_refList) m_references.push_back(AuditionLibrary::itemOf(r));
    std::sort(m_references.begin(), m_references.end(), [](const auto& a, const auto& b) { return a.title < b.title; });
    setDirty(true);
}

void AuditionHub::addReference(const std::string& path) {
    if (path.empty() || !std::filesystem::exists(path)) return;
    for (const auto& r : m_refList) if (r.path == path) return;
    auto shared = m_shared;
    ++shared->measuring;
    std::thread([shared, path]() {
        AuditionLibrary::Reference ref;
        ref.path = path;
        ref.title = std::filesystem::path(path).stem().string();
        ref.addedMs = nowMs();
        std::vector<float> audio;
        uint32_t rate = 0, channels = 0;
        if (Audio::decodeAudioFile(path, audio, rate, channels) && channels > 0 && rate > 0) {
            ref.seconds = static_cast<double>(audio.size() / channels) / rate;
            const double lufs = Audio::analyzeAudio(audio, channels, rate).integratedLufs;
            if (lufs > -69.0) { ref.lufs = lufs; ref.hasLufs = true; }
        }
        std::lock_guard<std::mutex> lock(shared->mutex);
        shared->pending.push_back(std::move(ref));
        --shared->measuring;
    }).detach();
}

void AuditionHub::applyPendingReferences() {
    std::vector<AuditionLibrary::Reference> done;
    {
        std::lock_guard<std::mutex> lock(m_shared->mutex);
        done.swap(m_shared->pending);
    }
    if (done.empty()) return;
    for (auto& r : done) {
        const bool known = std::any_of(m_refList.begin(), m_refList.end(), [&](const auto& e) { return e.path == r.path; });
        if (!known) m_refList.push_back(std::move(r));
    }
    if (!m_libraryFile.empty() && !AuditionLibrary::save(m_libraryFile, m_refList)) Log::warning("[Audition] Could not save the reference list");
    refresh();
}

void AuditionHub::setPage(Page page) {
    if (page == m_page) return;
    m_page = page;
    m_scroll = 0.0f;
    m_queuePage->setVisible(page == Page::Queue);
    m_files->setVisible(page == Page::Queue);
    setFocused(page == Page::Search);
    if (page != Page::Search) m_search.clear();
    setDirty(true);
}

void AuditionHub::play(const AuditionLibrary::Item& item) {
    if (!m_engine || item.path.empty()) return;
    m_now = item;
    m_hasNow = true;
    if (m_onPlayRequest) m_onPlayRequest();
    const auto& queue = m_engine->getQueue();
    size_t index = queue.size();
    for (size_t i = 0; i < queue.size(); ++i) if (queue[i].filePath == item.path) { index = i; break; }
    if (index == queue.size()) {
        m_engine->addToQueue(item.path, item.kind == AuditionLibrary::Item::Kind::Reference);
        index = m_engine->getQueue().size() - 1;
    }
    m_engine->jumpToTrack(index);
    m_engine->play();
    setDirty(true);
}

// ---------------------------------------------------------------------------------------------------------------
// Model of the shelves, and their geometry
// ---------------------------------------------------------------------------------------------------------------

std::vector<AuditionLibrary::Item> AuditionHub::filtered(const std::vector<AuditionLibrary::Item>& items) const {
    if (m_search.empty()) return items;
    const auto lower = [](std::string s) { for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return s; };
    const std::string needle = lower(m_search);
    std::vector<AuditionLibrary::Item> out;
    for (const auto& i : items)
        if (lower(i.title + " " + i.subtitle + " " + i.badge).find(needle) != std::string::npos) out.push_back(i);
    return out;
}

std::vector<AuditionHub::ShelfModel> AuditionHub::shelfModels() const {
    std::vector<ShelfModel> out;
    const auto itemTiles = [](const std::vector<AuditionLibrary::Item>& items) {
        std::vector<Tile> tiles;
        for (const auto& i : items) tiles.push_back({Tile::Kind::Item, i});
        return tiles;
    };
    ShelfModel project{m_projectName.empty() ? "This project" : "This project", m_versions.empty() ? "" : "All " + std::to_string(m_versions.size()) + (m_versions.size() == 1 ? " version" : " versions"), {}};
    ShelfModel refs{"References", "Import...", {}};
    switch (m_page) {
        case Page::Home:
            project.tiles = itemTiles(m_versions);
            if (m_onBounceNow) project.tiles.push_back({Tile::Kind::BounceNow, {}});
            refs.tiles = itemTiles(m_references);
            out = {project, refs};
            break;
        case Page::Project:
            project.link.clear();
            project.tiles = itemTiles(m_versions);
            if (m_onBounceNow) project.tiles.push_back({Tile::Kind::BounceNow, {}});
            out = {project};
            break;
        case Page::References:
            refs.tiles = itemTiles(m_references);
            refs.tiles.push_back({Tile::Kind::Import, {}});
            refs.link.clear();
            out = {refs};
            break;
        case Page::Search: {
            ShelfModel found{"Results", "", {}};
            found.tiles = itemTiles(filtered(m_versions));
            for (auto& t : itemTiles(filtered(m_references))) found.tiles.push_back(std::move(t));
            out = {found};
            break;
        }
        case Page::Queue: case Page::Item: break;
    }
    return out;
}

NUIRect AuditionHub::pageArea() const { return AuditionHubLayout::frame(getBounds()).content; }

float AuditionHub::shelvesTop() const { return m_page == Page::Home ? 112.0f : m_page == Page::Search ? 90.0f : 70.0f; }

std::vector<AuditionHubLayout::Shelf> AuditionHub::layoutShelves() const {
    const auto models = shelfModels();
    std::vector<size_t> counts;
    for (const auto& m : models) counts.push_back(m.tiles.size());
    const NUIRect content = pageArea();
    return AuditionHubLayout::shelves(content, content.y + shelvesTop() - m_scroll, counts);
}

bool AuditionHub::getNavCenter(Page page, NUIPoint& out) const {
    const auto f = AuditionHubLayout::frame(getBounds());
    const NUIRect& r = f.navItems[static_cast<size_t>(page)];
    out = {r.x + r.width * 0.5f, r.y + r.height * 0.5f};
    return true;
}

bool AuditionHub::getTileCenter(size_t shelf, size_t tile, NUIPoint& out) const {
    const auto shelves = layoutShelves();
    if (shelf >= shelves.size() || tile >= shelves[shelf].tiles.size()) return false;
    const NUIRect cover = shelves[shelf].cover(tile);
    out = {cover.x + cover.width * 0.5f, cover.y + cover.height * 0.5f};
    return true;
}

// ---------------------------------------------------------------------------------------------------------------
// Frame loop
// ---------------------------------------------------------------------------------------------------------------

void AuditionHub::onResize(int width, int height) {
    NUIComponent::onResize(width, height);
    layoutQueuePage();
}

void AuditionHub::onUpdate(double deltaTime) {
    NUIComponent::onUpdate(deltaTime);
    if (!isVisible()) return;
    applyPendingReferences();
    applySides();
    if (m_onActiveTrackPathChanged && m_engine) {  // tell whoever lists files which one is playing
        const auto current = m_engine->getCurrentItem();
        const std::string path = current && m_engine->isPlaying() ? current->filePath : std::string();
        if (path != m_lastEnginePath) { m_lastEnginePath = path; m_onActiveTrackPathChanged(path); }
    }
    if (++m_tick % 180 == 0) refresh();
    const bool hadLine = !m_bounceTile.message.empty();
    if (m_bounceTile.step(deltaTime, [this]() {
            refresh();
            const std::string& badge = m_openBadge;
            if (badge.empty()) return std::string("Bounced. Press play on it to listen.");
            return m_bounceReplaced == badge ? "Replaced " + badge + " with the timeline as it is now."
                                             : "Bounced " + badge + ". Press play on it to listen.";
        }) || hadLine != !m_bounceTile.message.empty() || m_bounceTile.busy())
        setDirty(true);
    if (m_engine && m_engine->isPlaying()) setDirty(true);  // the position moves
    layoutQueuePage();
}

void AuditionHub::onRender(NUIRenderer& r) {
    if (!isVisible()) return;
    const auto f = AuditionHubLayout::frame(getBounds());
    auto& theme = NUIThemeManager::getInstance();
    r.fillRect(getBounds(), theme.getColor("backgroundPrimary"));
    renderNav(r, f);
    if (m_page == Page::Queue) renderChildren(r);
    else if (m_page == Page::Item) renderItemPage(r, f);
    else renderPage(r, f);
    renderPlayer(r, f);
    if (m_menu) m_menu->onRender(r);
}

void AuditionHub::renderNav(NUIRenderer& r, const AuditionHubLayout::Frame& f) {
    auto& theme = NUIThemeManager::getInstance();
    const bool skin = Skin::dark();
    if (skin) Depth::panel(r, {f.nav.x + 3.0f, f.nav.y + 4.0f, f.nav.width - 6.0f, f.nav.height - 8.0f}, 8.0f);
    else {
        r.fillRect(f.nav, theme.getColor("backgroundPrimary")); // the sidebar is the bed; the open page is a card on it
        r.fillRect({f.nav.right() - 1.0f, f.nav.y, 1.0f, f.nav.height}, theme.getColor("borderSubtle"));
    }
    r.drawText("Audition", {f.nav.x + 24.0f, f.nav.y + 26.0f}, 20.0f, theme.getColor("textPrimary"));
    for (int i = 0; i < AuditionHubLayout::kPages; ++i) {
        const NUIRect& rect = f.navItems[static_cast<size_t>(i)];
        const bool active = static_cast<int>(m_page) == i;
        if (active && skin) Depth::key(r, {rect.x + 2.0f, rect.y + 2.0f, rect.width - 4.0f, rect.height - 4.0f}, 7.0f);
        else if (active) r.fillRect(rect, theme.getColor("backgroundSecondary"));
        else if (m_hoverNav == i && skin) r.fillRoundedRect({rect.x + 2.0f, rect.y + 2.0f, rect.width - 4.0f, rect.height - 4.0f}, 7.0f, theme.getColor("surfaceTertiary"));
        else if (m_hoverNav == i) r.fillRect(rect, theme.getColor("surfaceTertiary"));
        r.drawText(pageName(static_cast<Page>(i)), {rect.x + 20.0f, std::round(r.calculateTextY(rect, 13.0f))}, 13.0f,
                   active ? theme.getColor("textPrimary") : theme.getColor("textSecondary"));
        if (active && !skin) r.fillRect({rect.x, rect.y + 6.0f, 3.0f, rect.height - 12.0f}, theme.getColor("accentPrimary"));
    }
}

void AuditionHub::renderPage(NUIRenderer& r, const AuditionHubLayout::Frame& f) {
    auto& theme = NUIThemeManager::getInstance();
    const NUIColor text = theme.getColor("textPrimary"), muted = theme.getColor("textSecondary"), rule = theme.getColor("borderSubtle");
    const NUIRect content = f.content;
    r.setClipRect(content);
    if (Skin::dark()) Depth::panel(r, {content.x + 2.0f, content.y + 4.0f, content.width - 5.0f, content.height - 8.0f}, 8.0f);

    // The heading, and a search box on the pages where you look for something.
    const std::string heading = m_page == Page::Home ? "Listen" : m_page == Page::Project ? (m_projectName.empty() ? "This project" : m_projectName)
                                : m_page == Page::References ? "References" : "Search";
    r.drawText(heading, {content.x + AuditionHubLayout::kPad, content.y + 26.0f - m_scroll}, 34.0f, text);
    if (m_page == Page::Home || m_page == Page::Search) {
        const NUIRect box{content.right() - AuditionHubLayout::kPad - 320.0f, content.y + 34.0f, 320.0f, 36.0f};
        if (Skin::dark()) Depth::bed(r, box, 8.0f, Depth::Cut::Shallow);
        else r.fillRect(box, theme.getColor("surfaceTertiary"));
        if (m_page == Page::Search && Skin::dark()) r.strokeRoundedRect(box, 8.0f, 1.0f, theme.getColor("selectionEdge"));
        else if (m_page == Page::Search) r.strokeRect(box, 1.0f, theme.getColor("selectionEdge"));
        const std::string shown = m_search.empty() ? "Search bounces, references" : m_search + (m_page == Page::Search ? "|" : "");
        r.drawText(shown, {box.x + 14.0f, std::round(r.calculateTextY(box, 12.0f))}, 12.0f, m_search.empty() ? muted.withAlpha(0.7f) : text);
    }

    const auto models = shelfModels();
    const auto shelves = layoutShelves();
    const std::string nowPath = m_hasNow && m_engine && m_engine->isPlaying() ? m_now.path : std::string();
    for (size_t s = 0; s < models.size() && s < shelves.size(); ++s) {
        const auto& model = models[s];
        const auto& shelf = shelves[s];
        if (m_page == Page::Home) r.drawText(model.title, {shelf.header.x, shelf.header.y + 12.0f}, 20.0f, text);  // a page of one shelf is headed by the page
        if (!model.link.empty()) {
            const float lw = r.measureText(model.link, 11.0f).width;
            r.drawText(model.link, {shelf.header.right() - lw, shelf.header.y + 20.0f}, 11.0f, muted);
        }
        if (model.tiles.empty()) {
            const std::string none = model.title == "References" ? "Import a track you want to compare against." : "Nothing here yet.";
            r.drawText(none, {shelf.header.x, shelf.header.bottom() + 4.0f}, 12.0f, muted.withAlpha(0.8f));
        }
        for (size_t t = 0; t < model.tiles.size() && t < shelf.tiles.size(); ++t) {
            const Tile& tile = model.tiles[t];
            const NUIRect cover = shelf.cover(t);
            const bool hot = static_cast<int>(s) == m_hoverShelf && static_cast<int>(t) == m_hoverTile;
            if (tile.kind == Tile::Kind::Item) {
                drawCover(r, cover, tile.item.seed);
                if (hot) r.fillRect(cover, NUIColor::white().withAlpha(0.06f));
                const bool playing = !nowPath.empty() && tile.item.path == nowPath;
                if (playing) r.strokeRect(cover, 2.0f, theme.getColor("accentPrimary"));
                if (hot || playing) {  // the play affordance
                    const NUIPoint c{cover.right() - 30.0f, cover.bottom() - 30.0f};
                    r.fillCircle(c, 18.0f, theme.getColor("accentPrimary"));
                    for (int col = 0; col < 9; ++col) {
                        const float half = 7.0f * (1.0f - static_cast<float>(col) / 9.0f);
                        r.fillRect({c.x - 3.0f + static_cast<float>(col), c.y - half, 1.0f, half * 2.0f}, theme.getColor("textOnPrimary"));
                    }
                }
                r.drawText(fitText(r, tile.item.title, 13.0f, cover.width), {cover.x, cover.bottom() + 10.0f}, 13.0f, text);
                float x = cover.x;
                if (!tile.item.badge.empty()) {
                    const bool ref = tile.item.kind == AuditionLibrary::Item::Kind::Reference;
                    const float bw = r.measureText(tile.item.badge, 9.5f).width + 12.0f;
                    r.fillRoundedRect({x, cover.bottom() + 30.0f, bw, 15.0f}, Skin::dark() ? 5.0f : 0.0f, ref ? theme.getColor("warning") : theme.getColor("accentPrimary"));
                    r.drawText(tile.item.badge, {x + 6.0f, cover.bottom() + 32.0f}, 9.5f, ref ? NUIColor(0.1f, 0.07f, 0.02f, 1.0f) : theme.getColor("textOnPrimary"));
                    x += bw + 8.0f;
                }
                r.drawText(fitText(r, tile.item.subtitle, 11.0f, cover.right() - x), {x, cover.bottom() + 31.0f}, 11.0f, muted);
            } else {
                r.fillRect(cover, hot ? theme.getColor("surfaceTertiary") : NUIColor(0, 0, 0, 0));
                // A dashed outline: this is a place to put something, not something.
                const float dash = 6.0f, gap = 5.0f;
                for (float d = 0.0f; d < cover.width; d += dash + gap) {
                    const float len = std::min(dash, cover.width - d);
                    r.fillRect({cover.x + d, cover.y, len, 1.0f}, muted.withAlpha(0.6f));
                    r.fillRect({cover.x + d, cover.bottom() - 1.0f, len, 1.0f}, muted.withAlpha(0.6f));
                    r.fillRect({cover.x, cover.y + d, 1.0f, len}, muted.withAlpha(0.6f));
                    r.fillRect({cover.right() - 1.0f, cover.y + d, 1.0f, len}, muted.withAlpha(0.6f));
                }
                const bool bounce = tile.kind == Tile::Kind::BounceNow;
                const std::string replaces = bounce ? m_openBadge : std::string();
                const std::string label = !bounce ? "Import a reference..." : m_bounceTile.busy() ? "Bouncing..." : AuditionBounceTile::label(replaces);
                const float lw = r.measureText(label, 12.0f).width;
                r.drawText(label, {cover.x + (cover.width - lw) * 0.5f, cover.bottom() - 26.0f}, 12.0f, text);
                std::string sub = bounce ? AuditionBounceTile::sub(replaces, m_versions.size()) : "Any audio file";
                NUIColor subColor = muted;
                if (bounce && !m_bounceTile.message.empty()) {
                    // What the click did, where the eye already is: under the tile it clicked.
                    sub = m_bounceTile.message;
                    using S = AuditionBounceTile::State;
                    subColor = m_bounceTile.state == S::Failed ? theme.getColor("warning")
                               : m_bounceTile.state == S::Done ? theme.getColor("accentText") : text;
                    if (m_bounceTile.busy()) renderBounceFill(r, cover);
                }
                r.drawText(sub, {cover.x, cover.bottom() + 12.0f}, 11.0f, subColor);
            }
        }
    }
    if (m_shared->measuring.load() > 0) r.drawText("Measuring a reference...", {content.x + AuditionHubLayout::kPad, content.bottom() - 28.0f}, 11.5f, muted);
    (void)rule;
    r.clearClipRect();
}

void AuditionHub::renderBounceFill(NUIRenderer& r, const NUIRect& cover) {
    // The render fills the tile from the bottom as it goes (owner, 2026-11-08: "an animation filling up the render").
    // Loading the song comes first and reports no progress, so until then a soft band sweeps across instead.
    auto& theme = NUIThemeManager::getInstance();
    const NUIColor accent = theme.getColor("selectionEdge");
    r.fillRect(cover, theme.getColor("surfaceTertiary"));
    const float progress = std::clamp(m_bounceTile.progress(), 0.0f, 1.0f);
    const float wave = static_cast<float>(m_tick % 90) / 90.0f; // ~1.5 s per sweep at 60 fps
    if (progress <= 0.0f) {
        const float band = cover.width * 0.35f;
        const float x = cover.x - band + (cover.width + band) * wave;
        const float left = std::max(cover.x, x), right = std::min(cover.right(), x + band);
        if (right > left) r.fillRect({left, cover.y, right - left, cover.height}, theme.getColor("selectionFill"));
    } else {
        const float h = cover.height * progress;
        r.fillRect({cover.x, cover.bottom() - h, cover.width, h}, theme.getColor("selectionFill"));
        // The rising edge breathes a little, so a slow render still looks alive between progress updates.
        const float glow = 0.65f + 0.35f * std::sin(wave * 6.2831853f);
        r.fillRect({cover.x, cover.bottom() - h, cover.width, 2.0f}, NUIColor::lerp(theme.getColor("selectionFill"), accent, glow));
    }
    const std::string label = progress <= 0.0f ? "Loading the song..." : "Bouncing... " + std::to_string(static_cast<int>(progress * 100.0f)) + "%";
    const float lw = r.measureText(label, 12.0f).width;
    r.drawText(label, {cover.x + (cover.width - lw) * 0.5f, cover.bottom() - 26.0f}, 12.0f, theme.getColor("textPrimary"));
}

void AuditionHub::renderPlayer(NUIRenderer& r, const AuditionHubLayout::Frame& f) {
    auto& theme = NUIThemeManager::getInstance();
    const NUIColor text = theme.getColor("textPrimary"), muted = theme.getColor("textSecondary"), rule = theme.getColor("borderSubtle");
    const bool skin = Skin::dark();
    if (skin) Depth::panel(r, {f.player.x + 3.0f, f.player.y, f.player.width - 6.0f, f.player.height - 3.0f}, 8.0f);
    else {
        r.fillRect(f.player, theme.getColor("backgroundSecondary"));
        r.fillRect({f.player.x, f.player.y, f.player.width, 1.0f}, rule);
    }

    // What is loaded: the item chosen here, else whatever the queue is playing.
    std::string title = "Nothing playing", sub, badge;
    uint32_t seed = 0;
    bool ref = false, hasLufs = false;
    double lufs = 0.0, fallbackSeconds = 0.0;
    if (m_hasNow) {
        title = m_now.title; sub = m_now.subtitle; badge = m_now.badge; seed = m_now.seed; ref = m_now.kind == AuditionLibrary::Item::Kind::Reference;
        hasLufs = m_now.hasLufs; lufs = m_now.lufs; fallbackSeconds = m_now.seconds;
    } else if (m_engine) {
        if (const auto item = m_engine->getCurrentItem()) { title = item->title.empty() ? std::filesystem::path(item->filePath).stem().string() : item->title; sub = item->artist; seed = AuditionLibrary::seedOf(title); fallbackSeconds = item->durationSeconds; }
    }
    // A generated cover belongs to a song. With nothing loaded the slot is plain, not somebody's artwork.
    if (m_hasNow || seed != 0) drawCover(r, f.cover, seed);
    else r.fillRect(f.cover, theme.getColor("surfaceTertiary"));
    r.drawText(fitText(r, title, 13.0f, f.transportPrev.x - 20.0f - (f.cover.right() + 14.0f)), {f.cover.right() + 14.0f, f.cover.y + 8.0f}, 13.0f, text);
    float x = f.cover.right() + 14.0f;
    if (!badge.empty()) {
        const std::string label = ref ? badge : Skin::label("MIX") + " " + badge;
        const float bw = r.measureText(label, 9.5f).width + 12.0f;
        r.fillRoundedRect({x, f.cover.y + 30.0f, bw, 15.0f}, Skin::dark() ? 5.0f : 0.0f, ref ? theme.getColor("warning") : theme.getColor("accentPrimary"));
        r.drawText(label, {x + 6.0f, f.cover.y + 32.0f}, 9.5f, ref ? NUIColor(0.1f, 0.07f, 0.02f, 1.0f) : theme.getColor("textOnPrimary"));
        x += bw + 8.0f;
    }
    r.setClipRect({x, f.player.y, std::max(0.0f, f.transportPrev.x - x - 20.0f), f.player.height});
    r.drawText(sub, {x, f.cover.y + 31.0f}, 11.0f, muted);
    r.clearClipRect();

    // Transport: previous, play or pause, next.
    const bool playing = m_engine && m_engine->isPlaying();
    const auto glyphBar = [&](const NUIRect& b, bool prev) {
        const NUIPoint c{b.x + b.width * 0.5f, b.y + b.height * 0.5f};
        const bool over = m_hoverControl == (prev ? "prev" : "next");
        const NUIColor col = over ? text : muted;
        if (skin) Depth::key(r, {c.x - 15.0f, c.y - 15.0f, 30.0f, 30.0f}, 7.0f, over);
        r.fillRect({c.x + (prev ? -7.0f : 5.0f), c.y - 7.0f, 2.0f, 14.0f}, col);
        for (int i = 0; i < 10; ++i) {  // a triangle one column at a time, pointing away from the bar's side
            const float half = 7.0f * (prev ? static_cast<float>(i) / 10.0f : 1.0f - static_cast<float>(i) / 10.0f);
            r.fillRect({c.x + (prev ? -4.0f : -5.0f) + static_cast<float>(i), c.y - half, 1.0f, half * 2.0f}, col);
        }
    };
    glyphBar(f.transportPrev, true);
    glyphBar(f.transportNext, false);
    const NUIPoint pc{f.transportPlay.x + f.transportPlay.width * 0.5f, f.transportPlay.y + f.transportPlay.height * 0.5f};
    if (skin) Depth::lightKey(r, {pc.x - 21.0f, pc.y - 21.0f, 42.0f, 42.0f}, 21.0f, m_hoverControl == "play");
    else r.fillCircle(pc, 20.0f, m_hoverControl == "play" ? NUIColor::white() : NUIColor(0.93f, 0.91f, 0.87f, 1.0f));
    const NUIColor ink(0.05f, 0.04f, 0.03f, 1.0f);
    if (playing) {
        r.fillRect({pc.x - 6.0f, pc.y - 7.0f, 4.0f, 14.0f}, ink);
        r.fillRect({pc.x + 2.0f, pc.y - 7.0f, 4.0f, 14.0f}, ink);
    } else {
        for (int i = 0; i < 11; ++i) {
            const float half = 8.0f * (1.0f - static_cast<float>(i) / 11.0f);
            r.fillRect({pc.x - 4.0f + static_cast<float>(i), pc.y - half, 1.0f, half * 2.0f}, ink);
        }
    }

    // The seek bar, with the time at each end.
    const double duration = m_engine && m_engine->getDurationSeconds() > 0.0 ? m_engine->getDurationSeconds() : fallbackSeconds;
    const double pos = m_engine ? m_engine->getPositionSeconds() : 0.0;
    const float frac = duration > 0.0 ? static_cast<float>(std::clamp(pos / duration, 0.0, 1.0)) : 0.0f;
    const float barY = f.seek.y + f.seek.height * 0.5f;
    r.drawText(mmss(pos), {f.seek.x - 44.0f, barY - 6.0f}, 10.5f, muted);
    r.drawText(mmss(duration), {f.seek.right() + 10.0f, barY - 6.0f}, 10.5f, muted);
    if (skin) Depth::bed(r, {f.seek.x, barY - 3.0f, f.seek.width, 6.0f}, 3.0f, Depth::Cut::Slot);
    else r.fillRect({f.seek.x, barY - 1.5f, f.seek.width, 3.0f}, theme.getColor("surfaceRaised"));
    r.fillRect({f.seek.x, barY - 1.5f, f.seek.width * frac, 3.0f}, NUIColor(0.93f, 0.91f, 0.87f, 1.0f));
    if (skin && duration > 0.0) {
        const NUIRect cap{std::round(f.seek.x + f.seek.width * frac) - 10.0f, std::round(barY) - 7.0f, 20.0f, 14.0f};
        Depth::key(r, cap, 4.0f);
        r.fillRect({cap.x + 9.0f, cap.y + 3.0f, 2.0f, 8.0f}, text);
    }

    // A (the mix) and B (the reference), the preset it is heard through, and how loud it is.
    if (skin) Depth::bed(r, {f.toggleA.x - 2.0f, f.toggleA.y - 2.0f, f.toggleB.right() - f.toggleA.x + 4.0f, f.toggleA.height + 4.0f}, 9.0f, Depth::Cut::Shallow);
    const auto segment = [&](const NUIRect& b, const std::string& a, const std::string& label, bool on, bool enabled, bool amber = false) {
        if (skin && on && !amber) Depth::key(r, b, 7.0f);
        else if (skin && on) r.fillRoundedRect(b, 7.0f, theme.getColor("warning"));
        else if (!skin) r.fillRect(b, on ? (amber ? theme.getColor("warning") : theme.getColor("accentPrimary")) : theme.getColor("surfaceTertiary"));
        const std::string full = a + " \xc2\xb7 " + label;
        const float tw = r.measureText(full, 11.5f).width;
        r.drawText(full, {b.x + (b.width - tw) * 0.5f, std::round(r.calculateTextY(b, 11.5f))}, 11.5f,
                   on ? (amber ? NUIColor(0.1f, 0.07f, 0.02f, 1.0f) : skin ? text : theme.getColor("textOnPrimary")) : (enabled ? muted : theme.getColor("textDisabled")));
    };
    const bool hasRef = m_engine && m_engine->hasReference();
    const bool onRef = hasRef && m_engine->getListenSide() == Audio::AuditionEngine::ListenSide::Reference;
    segment(f.toggleA, "A", "Mix", !onRef, true);
    segment(f.toggleB, "B", "Ref", onRef, hasRef, true);
    Depth::button(r, f.listenOn, m_hoverControl == "listen", theme.getColor(m_hoverControl == "listen" ? "surfaceRaised" : "surfaceTertiary"));
    const std::string preset = m_engine ? m_engine->getDSPPreset().name : "Studio";
    r.drawText(fitText(r, preset, 12.0f, f.listenOn.width - 14.0f - 30.0f), // room for the arrow on the right
               {f.listenOn.x + 14.0f, std::round(r.calculateTextY(f.listenOn, 12.0f))}, 12.0f, text);
    const float cx = f.listenOn.right() - 16.0f, cy = f.listenOn.y + f.listenOn.height * 0.5f;
    r.drawLine({cx - 3.5f, cy - 1.5f}, {cx, cy + 2.0f}, 1.3f, muted);
    r.drawLine({cx, cy + 2.0f}, {cx + 3.5f, cy - 1.5f}, 1.3f, muted);
    if (hasLufs) {
        char buf[24];
        std::snprintf(buf, sizeof buf, "%.1f", lufs);
        const float mid = f.listenOn.y + f.listenOn.height * 0.5f; // level with the listening preset beside it
        r.drawText(buf, {f.loudness.x, r.labelTop(mid, 12.0f, f.loudness.y + 2.0f)}, 12.0f, text);
        r.drawText("LUFS", {f.loudness.x + r.measureText(buf, 12.0f).width + 4.0f, r.labelTop(mid, 12.0f, 0.0f) + (Skin::dark() ? std::round(r.getFontMetrics(12.0f).ascent) - std::round(r.getFontMetrics(10.0f).ascent) : f.loudness.y + 4.0f)}, 10.0f, muted);
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------------------------------------------

void AuditionHub::openListenOnMenu(const NUIPoint& at) {
    if (!m_engine) return;
    if (m_menu) { if (auto* p = m_menu->getParent()) p->removeChild(m_menu); }
    m_menu = std::make_shared<NUIContextMenu>();
    const std::string current = m_engine->getDSPPreset().name;
    const auto add = [&](const std::string& label, const std::string& hint, Audio::AuditionDSPPreset preset) {
        auto item = std::make_shared<NUIContextMenuItem>(label);
        item->setShortcut(hint);
        item->setChecked(preset.name == current);
        item->setOnClick([this, preset]() { m_engine->setDSPPreset(preset); setDirty(true); });
        m_menu->addItem(item);
    };
    add("Studio", "Bypass. What you mixed.", Audio::AuditionDSPPreset::Bypass());
    add("Streaming", "-14 LUFS, limited", Audio::AuditionDSPPreset::Streaming());
    add("Lossless", "-16 LUFS, no limiter", Audio::AuditionDSPPreset::Lossless());
    add("Video platform", "-14 LUFS, rolled off", Audio::AuditionDSPPreset::VideoPlatform());
    add("Compressed stream", "-14 LUFS, low bitrate", Audio::AuditionDSPPreset::CompressedStream());
    add("Car", "bass up, treble down", Audio::AuditionDSPPreset::Car());
    add("Earbuds", "mild lift", Audio::AuditionDSPPreset::Earbuds());
    if (auto* root = rootOf(this)) {
        root->addChild(m_menu);
        m_menu->showAt(at);
        root->repaint();
    }
}

bool AuditionHub::onMouseEvent(const NUIMouseEvent& event) {
    if (!isVisible()) return false;
    if (m_files->dragActive()) return m_files->onMouseEvent(event);  // a file being dragged to the queue

    if (m_menu) {  // a menu that is open gets the first word
        if (m_menu->onMouseEvent(event)) return true;
        if (event.pressed) {
            if (auto* p = m_menu->getParent()) p->removeChild(m_menu);
            m_menu.reset();
            setDirty(true);
        }
    }

    const auto f = AuditionHubLayout::frame(getBounds());
    const NUIPoint p = event.position;
    if (!getBounds().contains(p)) return false;

    if (event.type == NUIMouseEventType::Move) {
        if (f.player.contains(p)) {
            showHints(event, {{f.toggleA, "A\nYour mix"}, // the order a click looks in: a narrow player lays Next over A
                              {f.toggleB, "B\nThe reference, to compare your mix with"},
                              {f.transportPrev, "Previous"},
                              {f.transportPlay, "Play or pause"},
                              {f.transportNext, "Next"},
                              {f.listenOn, "Listen on\nHear it as it sounds on other speakers"},
                              {NUIRect(f.seek.x, f.seek.y - 6.0f, f.seek.width, f.seek.height + 12.0f), "Click to jump there"}});
        } else {
            hideRemoteTooltip(this);
        }
        m_hoverNav = -1;
        for (int i = 0; i < AuditionHubLayout::kPages; ++i) if (f.navItems[static_cast<size_t>(i)].contains(p)) m_hoverNav = i;
        m_hoverControl.clear();
        if (f.transportPrev.contains(p)) m_hoverControl = "prev";
        else if (f.transportNext.contains(p)) m_hoverControl = "next";
        else if (f.transportPlay.contains(p)) m_hoverControl = "play";
        else if (f.listenOn.contains(p)) m_hoverControl = "listen";
        m_hoverShelf = m_hoverTile = -1;
        if (m_page != Page::Queue && f.content.contains(p)) {
            const auto shelves = layoutShelves();
            for (size_t s = 0; s < shelves.size(); ++s)
                for (size_t t = 0; t < shelves[s].tiles.size(); ++t)
                    if (shelves[s].tiles[t].contains(p)) { m_hoverShelf = static_cast<int>(s); m_hoverTile = static_cast<int>(t); }
        }
        setDirty(true);
    }

    // The player bar and the navigation belong to the hub on every page.
    if (event.pressed && event.button == NUIMouseButton::Left) {
        for (int i = 0; i < AuditionHubLayout::kPages; ++i)
            if (f.navItems[static_cast<size_t>(i)].contains(p)) { setPage(static_cast<Page>(i)); return true; }
        if (f.player.contains(p)) {
            if (!m_engine) return true;
            if (f.toggleA.contains(p)) m_engine->setListenSide(Audio::AuditionEngine::ListenSide::Mix);
            else if (f.toggleB.contains(p)) { if (m_engine->hasReference()) m_engine->setListenSide(Audio::AuditionEngine::ListenSide::Reference); }
            else if (f.transportPlay.contains(p)) { if (!m_engine->isPlaying()) requestPlay(); m_engine->togglePlayPause(); setDirty(true); }
            else if (f.transportPrev.contains(p)) { requestPlay(); m_engine->previousTrack(); }
            else if (f.transportNext.contains(p)) { requestPlay(); m_engine->nextTrack(); }
            else if (f.listenOn.contains(p)) openListenOnMenu({f.listenOn.x, f.listenOn.y - 8.0f - 7.0f * 28.0f});
            else if (NUIRect(f.seek.x, f.seek.y - 6.0f, f.seek.width, f.seek.height + 12.0f).contains(p))
                m_engine->seekNormalized(std::clamp((p.x - f.seek.x) / f.seek.width, 0.0f, 1.0f));
            return true;
        }
    }

    if (m_page == Page::Queue) return NUIComponent::onMouseEvent(event);
    if (m_page == Page::Item) { itemPageMouse(event, f); return true; }

    if (event.type == NUIMouseEventType::Scroll && f.content.contains(p)) {
        const float top = f.content.y + shelvesTop();
        const float contentH = AuditionHubLayout::contentHeight(layoutShelves(), top - m_scroll) + shelvesTop();
        m_scroll = std::clamp(m_scroll - event.wheelDelta * AestraUI::kWheelNotchPx, 0.0f, std::max(0.0f, contentH - f.content.height));
        setDirty(true);
        return true;
    }

    if (event.pressed && event.button == NUIMouseButton::Left && f.content.contains(p)) {
        if ((m_page == Page::Home || m_page == Page::Search) &&
            NUIRect(f.content.right() - AuditionHubLayout::kPad - 320.0f, f.content.y + 34.0f, 320.0f, 36.0f).contains(p)) {
            setPage(Page::Search);
            return true;
        }
        const auto models = shelfModels();
        const auto shelves = layoutShelves();
        for (size_t s = 0; s < shelves.size() && s < models.size(); ++s) {
            if (models[s].link == "Import..." && NUIRect(shelves[s].header.right() - 90.0f, shelves[s].header.y, 90.0f, 40.0f).contains(p)) {
                if (m_onImportReference) m_onImportReference();
                return true;
            }
            for (size_t t = 0; t < shelves[s].tiles.size() && t < models[s].tiles.size(); ++t) {
                if (!shelves[s].tiles[t].contains(p)) continue;
                const Tile& tile = models[s].tiles[t];
                if (tile.kind == Tile::Kind::Item) openItem(tile.item);
                else if (tile.kind == Tile::Kind::BounceNow) { if (!m_bounceTile.busy()) m_bounceReplaced = m_openBadge; m_bounceTile.press(m_onBounceNow); setDirty(true); }
                else if (m_onImportReference) m_onImportReference();
                return true;
            }
        }
    }
    return true;  // the hub is solid: nothing under it should hear a click meant for it
}

bool AuditionHub::onKeyEvent(const NUIKeyEvent& event) {
    if (!isVisible()) return false;
    if (m_page != Page::Search && event.pressed && m_engine) {  // the arrows move through the queue on every page
        if (event.keyCode == NUIKeyCode::Left) { requestPlay(); m_engine->previousTrack(); return true; }
        if (event.keyCode == NUIKeyCode::Right) { requestPlay(); m_engine->nextTrack(); return true; }
    }
    if (m_page == Page::Search && event.pressed) {
        if (event.keyCode == NUIKeyCode::Escape) { m_search.clear(); setPage(Page::Home); return true; }
        if (event.keyCode == NUIKeyCode::Backspace) { if (!m_search.empty()) m_search.pop_back(); setDirty(true); return true; }
        if (event.character >= 32 && event.character < 127) { m_search.push_back(event.character); m_scroll = 0.0f; setDirty(true); return true; }
    }
    return false;
}

} // namespace Aestra

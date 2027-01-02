// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The Patterns list (owner, 29 Dec 2026): one row for each idea with a picture of its notes, opened it shows the
// versions, what changed in each and where the song plays it. What belongs together is decided in PatternIdeas.h.
#include "PatternBrowserPanel.h"

#include "../../AestraUI/Core/NUIAppIcons.h"
#include "../AestraUI/Core/NUIDragDrop.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Graphics/NUIDepth.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "../Components/TextFit.h"
#include "NUIContextMenu.h"
#include "NUIIcon.h"
#include "TrackManager.h"
#include "Widgets/TrackColorPalette.h"

#include <chrono>
#include <cmath>

namespace Aestra {
namespace Audio {

namespace {
using AestraUI::NUIColor;
using AestraUI::NUIRect;
namespace Depth = AestraUI::Depth;
namespace Skin = AestraUI::Skin;
using Kind = PatternBrowserPanel::PatternRow::Kind;

constexpr float kIdeaHeight = 44.0f, kVersionHeight = 54.0f, kPiecesHeight = 40.0f, kPieceHeight = 36.0f;
constexpr float kIndent = 14.0f;       ///< versions sit under their idea
constexpr float kPictureWidth = 60.0f; ///< the notes
constexpr float kArrowRoom = 40.0f;    ///< the count and the arrow, which open the row
constexpr float kPlaySize = 18.0f;
constexpr size_t kPictureNotes = 160;

NUIRect pictureRect(const NUIRect& row, Kind kind) {
    const float indent = kind == Kind::Idea ? 0.0f : kIndent;
    const float height = kind == Kind::Piece ? 22.0f : 28.0f;
    return {row.x + 9.0f + indent, std::round(row.center().y - height * 0.5f), kPictureWidth, height};
}
NUIRect playRect(const NUIRect& row, Kind kind) {
    const auto picture = pictureRect(row, kind);
    return {std::round(picture.center().x - kPlaySize * 0.5f), std::round(picture.center().y - kPlaySize * 0.5f), kPlaySize, kPlaySize};
}
void drawArrow(AestraUI::NUIRenderer& renderer, const NUIRect& row, bool open, const NUIColor& color) {
    static const auto right = [] { auto i = std::make_shared<AestraUI::NUIIcon>(); i->loadSVG(AestraUI::Icons::kChevronRight); return i; }();
    static const auto down = [] { auto i = std::make_shared<AestraUI::NUIIcon>(); i->loadSVG(AestraUI::Icons::kChevronDown); return i; }();
    const auto& icon = open ? down : right;
    icon->setColor(color);
    icon->setBounds({row.right() - 20.0f, std::round(row.center().y - 7.0f), 14.0f, 14.0f});
    icon->onRender(renderer);
}
} // namespace

double PatternBrowserPanel::beatsPerBar() const {
    return m_trackManager ? std::max(1.0, static_cast<double>(m_trackManager->getTimelineClock().getBeatsPerBar())) : 4.0;
}

std::string PatternBrowserPanel::patternName(uint64_t patternId) const {
    const auto* pattern = m_trackManager ? m_trackManager->getPatternManager().getPattern(PatternID{patternId}) : nullptr;
    return pattern ? pattern->name : std::string{};
}

// What the list is made from, as one number: every note, name and length, and where the song plays each pattern.
size_t PatternBrowserPanel::patternSignature() const {
    if (!m_trackManager) return 0;
    size_t sum = std::hash<double>{}(beatsPerBar());
    const auto mix = [](size_t& into, auto value) { into ^= std::hash<decltype(value)>{}(value) + 0x9e3779b9u + (into << 6) + (into >> 2); };
    m_trackManager->getPatternManager().forEachPattern([&](const PatternSource& p) {
        if (!p.isMidi()) return;
        size_t one = std::hash<uint64_t>{}(p.id.value); // patterns come in no set order, so each is summed on its own
        mix(one, p.name);
        mix(one, p.lengthBeats);
        mix(one, p.swing);
        for (const auto& [unit, swing] : p.unitSwing) {
            mix(one, unit);
            mix(one, swing);
        }
        for (const auto& n : std::get<MidiPayload>(p.payload).notes) {
            mix(one, n.startBeat);
            mix(one, n.durationBeats);
            mix(one, n.pitch + n.pitchOffset);
            mix(one, n.unitId);
            mix(one, n.velocity);
        }
        sum += one;
    });
    m_trackManager->getPlaylistModel().withLanes([&](const auto& lanes) {
        for (const auto& lane : lanes)
            for (const auto& clip : lane.clips) {
                size_t one = std::hash<uint64_t>{}(clip.patternId.value);
                mix(one, clip.startBeat);
                sum += one;
            }
        return 0;
    });
    return sum;
}

// The timeline's rule (ClipPaint::laneIdentity): the lane's own colour, else its mixer channel's.
uint32_t PatternBrowserPanel::laneColor(const PlaylistLaneID& laneId) const {
    const auto* lane = m_trackManager->getPlaylistModel().getLane(laneId);
    if (!lane) return 0;
    if (const auto* track = lane->soundUnit != 0 ? m_trackManager->getTrack(lane->trackId) : nullptr)
        if (const auto* head = m_trackManager->getPlaylistModel().getLane(track->primaryLaneId()); head && head->soundUnit == 0) lane = head;
    const uint32_t channelId = m_trackManager->resolveLaneChannelId(lane->id);
    for (size_t i = 0; channelId != 0 && i < m_trackManager->getChannelCount(); ++i)
        if (const auto* channel = m_trackManager->getChannel(i); channel && channel->getChannelId() == channelId)
            return AestraUI::laneIdentityARGB(lane->colorRGBA, channel->getTrackColorIndex(), channel->getColor(), i);
    return AestraUI::laneIdentityARGB(lane->colorRGBA, -1, 0, static_cast<size_t>(std::max(0, lane->index)));
}

uint32_t PatternBrowserPanel::ideaColor(size_t shown) const {
    const auto it = m_ideaColors.find(m_shownIdeas[shown].key);
    return it != m_ideaColors.end() ? it->second : 0;
}

void PatternBrowserPanel::refreshPatterns() {
    m_ideas.clear();
    m_pictures.clear();
    m_ideaColors.clear();
    m_patternSignature = patternSignature();
    if (m_trackManager) {
        std::unordered_map<uint64_t, std::vector<double>> plays;
        std::unordered_map<uint64_t, std::map<PlaylistLaneID, size_t>> lanesOf; // for a pattern: each lane's clips of it
        m_trackManager->getPlaylistModel().withLanes([&](const auto& lanes) {
            for (const auto& lane : lanes)
                for (const auto& clip : lane.clips) {
                    plays[clip.patternId.value].push_back(clip.startBeat);
                    ++lanesOf[clip.patternId.value][lane.id];
                }
            return 0;
        });
        std::unordered_map<uint64_t, uint32_t> channelColors; // by channel id
        for (size_t c = 0; c < m_trackManager->getChannelCount(); ++c)
            if (const auto* channel = m_trackManager->getChannel(c)) channelColors[channel->getChannelId()] = AestraUI::paletteIndexToARGB(channel->getTrackColorIndex());
        const auto& units = m_trackManager->getUnitManager();
        std::unordered_map<uint64_t, uint64_t> defaultUnit; // a sound's own pattern keeps its colour while empty
        for (const auto id : units.getAllUnitIDs())
            if (const auto* unit = units.getUnit(id)) defaultUnit[unit->defaultPatternId.value] = id;

        std::vector<PatternIdeas::Fact> facts;
        m_trackManager->getPatternManager().forEachPattern([&](const PatternSource& p) {
            if (!p.isMidi() || m_removedPatternIds.count(p.id.value) != 0) return;
            PatternIdeas::Fact fact;
            fact.id = p.id.value;
            fact.parent = p.copiedFrom.value;
            fact.name = p.name;
            fact.lengthBeats = p.lengthBeats;
            fact.swing = p.swing;
            fact.soundSwing.insert(p.unitSwing.begin(), p.unitSwing.end());
            fact.notes = std::get<MidiPayload>(p.payload).notes;
            if (const auto it = plays.find(fact.id); it != plays.end()) fact.plays = it->second;

            NotePicture picture;
            std::map<uint64_t, size_t> bySound;
            std::set<std::pair<uint64_t, int>> lines;
            int low = 127, high = 0;
            for (const auto& n : fact.notes) {
                ++bySound[n.unitId];
                lines.insert({n.unitId, n.pitch + n.pitchOffset});
                low = std::min(low, n.pitch + n.pitchOffset);
                high = std::max(high, n.pitch + n.pitchOffset);
            }
            uint64_t sound = 0;
            for (const auto& [unit, notes] : bySound)
                if (sound == 0 || notes > bySound[sound]) sound = unit;
            if (const auto it = defaultUnit.find(fact.id); sound == 0 && it != defaultUnit.end()) sound = it->second;
            if (const auto* unit = units.getUnit(static_cast<UnitID>(sound)))
                if (const auto it = channelColors.find(unit->targetMixerChannelId); it != channelColors.end()) picture.colorArgb = it->second;
            // A kit gets a line for each sound; a melody is drawn by pitch, never stretched over less than eight keys.
            const bool kit = bySound.size() > 3;
            const float span = kit ? static_cast<float>(lines.size()) : static_cast<float>(std::max(8, high - low + 1));
            const float from = kit ? 0.0f : static_cast<float>(low) - (span - static_cast<float>(high - low + 1)) * 0.5f;
            const size_t step = fact.notes.size() / kPictureNotes + 1;
            for (size_t i = 0; i < fact.notes.size() && fact.lengthBeats > 0.0; i += step) {
                const auto& n = fact.notes[i];
                const int key = n.pitch + n.pitchOffset;
                const float line = kit ? static_cast<float>(std::distance(lines.begin(), lines.find({n.unitId, key}))) : static_cast<float>(key) - from;
                const float x = std::clamp(static_cast<float>(n.startBeat / fact.lengthBeats), 0.0f, 1.0f);
                picture.notes.push_back({x, 1.0f - (line + 1.0f) / span, std::min(static_cast<float>(n.durationBeats / fact.lengthBeats), 1.0f - x), 1.0f / span});
            }
            m_pictures[fact.id] = std::move(picture);
            facts.push_back(std::move(fact));
        });
        std::set<uint64_t> keep = m_madeHere;
        if (m_selectedPatternId.isValid()) keep.insert(m_selectedPatternId.value);
        m_ideas = PatternIdeas::ideas(std::move(facts), beatsPerBar(), keep);

        // An idea wears the colour its clips have on the timeline, the same in every filter.
        for (const auto& idea : m_ideas) {
            std::map<PlaylistLaneID, size_t> clips;
            for (const auto* list : {&idea.versions, &idea.pieces})
                for (const auto& version : *list)
                    for (const auto id : version.ids)
                        for (const auto& [lane, count] : lanesOf[id]) clips[lane] += count;
            PlaylistLaneID most;
            for (const auto& [lane, count] : clips)
                if (!most.isValid() || count > clips[most]) most = lane;
            m_ideaColors[idea.key] = most.isValid() ? laneColor(most) : m_pictures[idea.shown().ids.front()].colorArgb;
        }
    }
    rebuildFilteredItems();
    setDirty(true);
}

void PatternBrowserPanel::rebuildPatternRows() {
    m_shownIdeas = PatternIdeas::filtered(m_ideas, m_patternFilter);
    if (const std::string query = PatternIdeas::lower(m_searchQuery); !query.empty()) {
        const auto named = [&](const PatternIdeas::Idea& idea) {
            if (PatternIdeas::lower(idea.name).find(query) != std::string::npos) return true;
            for (const auto* list : {&idea.versions, &idea.pieces})
                for (const auto& v : *list)
                    for (const auto id : v.ids)
                        if (PatternIdeas::lower(patternName(id)).find(query) != std::string::npos) return true;
            return false;
        };
        m_shownIdeas.erase(std::remove_if(m_shownIdeas.begin(), m_shownIdeas.end(), [&](const auto& idea) { return !named(idea); }), m_shownIdeas.end());
    }
    m_rows.clear();
    m_hoveredRow = -1;
    float top = 4.0f;
    const auto add = [&](Kind kind, size_t idea, size_t version, float height) -> PatternRow& {
        m_rows.push_back({kind, idea, version, top, height, {}});
        top += height;
        return m_rows.back();
    };
    for (size_t i = 0; i < m_shownIdeas.size(); ++i) {
        const auto& idea = m_shownIdeas[i];
        auto& row = add(Kind::Idea, i, 0, kIdeaHeight);
        for (const auto* list : {&idea.versions, &idea.pieces})
            for (const auto& v : *list) row.patterns.insert(row.patterns.end(), v.ids.begin(), v.ids.end());
        if (idea.patterns() < 2 || m_openIdeas.count(idea.key) == 0) continue;
        for (size_t v = 0; v < idea.versions.size(); ++v) add(Kind::Version, i, v, kVersionHeight).patterns = idea.versions[v].ids;
        if (idea.pieces.empty()) continue;
        auto& pieces = add(Kind::Pieces, i, 0, kPiecesHeight);
        for (const auto& piece : idea.pieces) pieces.patterns.insert(pieces.patterns.end(), piece.ids.begin(), piece.ids.end());
        if (m_openPieces.count(idea.key) == 0) continue;
        for (size_t p = 0; p < idea.pieces.size(); ++p) add(Kind::Piece, i, p, kPieceHeight).patterns = idea.pieces[p].ids;
    }
}

float PatternBrowserPanel::listContentHeight() const {
    if (m_mode == BrowserMode::Clips) return static_cast<float>(m_filteredClipIndices.size()) * m_itemHeight;
    return m_rows.empty() ? 0.0f : m_rows.back().top + m_rows.back().height + 4.0f;
}

void PatternBrowserPanel::setPatternFilter(PatternIdeas::Filter filter) {
    if (filter == m_patternFilter) return;
    m_patternFilter = filter;
    m_scrollOffset = m_targetScrollOffset = 0.0f;
    rebuildPatternRows();
    setDirty(true);
}

void PatternBrowserPanel::toggleRow(size_t row) {
    if (row >= m_rows.size() || (m_rows[row].kind != Kind::Idea && m_rows[row].kind != Kind::Pieces)) return;
    auto& open = m_rows[row].kind == Kind::Idea ? m_openIdeas : m_openPieces;
    const uint64_t key = m_shownIdeas[m_rows[row].idea].key;
    if (open.erase(key) == 0) open.insert(key);
    rebuildPatternRows();
    setDirty(true);
}

NUIRect PatternBrowserPanel::patternRowRect(size_t row) const {
    const auto b = getBounds();
    return {b.x + 4.0f, b.y + m_headerHeight + m_rows[row].top - m_scrollOffset + 1.0f, std::max(0.0f, b.width - 8.0f), m_rows[row].height - 2.0f};
}

int PatternBrowserPanel::patternRowAt(float windowY) const {
    const auto b = getBounds();
    if (windowY <= b.y + m_headerHeight || windowY >= b.bottom() - m_footerHeight) return -1;
    const float y = windowY - b.y - m_headerHeight + m_scrollOffset;
    for (size_t i = 0; i < m_rows.size(); ++i)
        if (y >= m_rows[i].top && y < m_rows[i].top + m_rows[i].height) return static_cast<int>(i);
    return -1;
}

bool PatternBrowserPanel::isRowSelected(const PatternRow& row) const {
    if (!m_selectedPatternId.isValid()) return false;
    const uint64_t key = m_shownIdeas[row.idea].key;
    // An opened row leaves it to the rows inside it.
    if (row.kind == Kind::Idea && m_openIdeas.count(key) != 0 && row.patterns.size() > 1) return false;
    if (row.kind == Kind::Pieces && m_openPieces.count(key) != 0) return false;
    return std::find(row.patterns.begin(), row.patterns.end(), m_selectedPatternId.value) != row.patterns.end();
}

void PatternBrowserPanel::drawPicture(AestraUI::NUIRenderer& renderer, const NUIRect& box, uint64_t patternId, double windowBeats, double lengthBeats, bool dim) const {
    auto& theme = AestraUI::NUIThemeManager::getInstance();
    if (Skin::on()) Depth::bed(renderer, box, 4.0f); // a small screen cut into the row
    else renderer.fillRoundedRect(box, 3.0f, theme.getColor("backgroundSecondary"));
    const auto it = m_pictures.find(patternId);
    if (it == m_pictures.end()) return;
    const float room = box.width - 6.0f;
    const float width = windowBeats > 0.0 ? room * static_cast<float>(std::clamp(lengthBeats / windowBeats, 0.02, 1.0)) : room;
    const float height = box.height - 6.0f;
    const NUIColor ink = theme.getColor(dim ? "textSecondary" : "textPrimary").withAlpha(dim ? 0.45f : 0.80f);
    for (const auto& n : it->second.notes) {
        const float h = std::clamp(n.height * height - 0.5f, 1.0f, 3.0f);
        renderer.fillRect({box.x + 3.0f + n.x * width, box.y + 3.0f + n.y * height + (n.height * height - h) * 0.5f, std::max(1.0f, n.width * width - 0.5f), h}, ink);
    }
}

void PatternBrowserPanel::drawPatternRow(AestraUI::NUIRenderer& renderer, const PatternRow& row, const NUIRect& rect, bool hovered) {
    auto& theme = AestraUI::NUIThemeManager::getInstance();
    const auto& idea = m_shownIdeas[row.idea];
    const bool ideaOpen = row.patterns.size() > 1 && m_openIdeas.count(idea.key) != 0;
    const float nameSize = theme.getCurrentTheme().fontSizeXS;
    constexpr float kSmall = 10.0f;
    if (Skin::on()) Depth::listRow(renderer, rect, isRowSelected(row), hovered || (row.kind == Kind::Idea && ideaOpen));
    else if (isRowSelected(row)) renderer.fillRoundedRect(rect, 3.0f, theme.getColor("selectionFill"));
    else if (hovered || (row.kind == Kind::Idea && ideaOpen)) renderer.fillRoundedRect(rect, 3.0f, theme.getColor("surfaceTertiary"));

    const NUIColor bright = theme.getColor("textPrimary").withAlpha(0.92f), soft = theme.getColor("textSecondary").withAlpha(0.80f),
                   faint = theme.getColor("textSecondary").withAlpha(0.55f);
    const NUIRect picture = pictureRect(rect, row.kind);
    const float textX = picture.right() + 9.0f;
    const auto line = [&](const std::string& text, float y, float size, const NUIColor& color, float right) {
        renderer.drawText(AestraUI::ellipsizeEnd(renderer, text, size, std::max(0.0f, right - textX)), {textX, rect.y + y}, size, color);
    };

    if (row.kind != Kind::Idea) renderer.fillRect({rect.x + 8.0f, rect.y - 1.0f, 1.0f, rect.height + 2.0f}, theme.getColor("borderSubtle"));
    if (row.kind == Kind::Idea) {
        const auto& shown = idea.shown();
        const uint32_t argb = ideaColor(row.idea);
        renderer.fillRoundedRect({rect.x + 2.0f, rect.y + 7.0f, 3.0f, rect.height - 14.0f}, 1.5f, argb != 0 ? NUIColor::fromARGB(argb) : theme.getColor("controlGuide"));
        drawPicture(renderer, picture, shown.ids.front(), shown.lengthBeats, shown.lengthBeats, idea.plays() == 0);
        const bool opens = row.patterns.size() > 1;
        const float right = rect.right() - (opens ? kArrowRoom : 6.0f);
        line(idea.name, 6.0f, nameSize, bright, right);
        const std::string plays = idea.plays() == 0 ? "not in the song" : std::to_string(idea.plays()) + "\xC3\x97 in the song";
        line(PatternIdeas::lengthText(shown.lengthBeats, beatsPerBar()) + ", " + plays, 23.0f, kSmall, soft, right);
        if (opens) {
            const std::string count = std::to_string(row.patterns.size());
            renderer.drawText(count, {rect.right() - 23.0f - renderer.measureText(count, kSmall).width, rect.center().y - 6.0f}, kSmall, soft);
            drawArrow(renderer, rect, ideaOpen, soft);
        }
    } else if (row.kind == Kind::Pieces) {
        const size_t boxes = std::min<size_t>(4, idea.pieces.size());
        for (size_t i = 0; i < boxes; ++i)
            drawPicture(renderer, {picture.x + static_cast<float>(i) * 15.5f, picture.y, 13.5f, picture.height}, idea.pieces[i].ids.front(), 0.0, 0.0, true);
        line(PatternIdeas::count(row.patterns.size(), "short piece"), 4.0f, nameSize, bright, rect.right() - 24.0f);
        line("Left from cutting clips", 20.0f, kSmall, soft, rect.right() - 24.0f);
        drawArrow(renderer, rect, m_openPieces.count(idea.key) != 0, soft);
    } else {
        const bool piece = row.kind == Kind::Piece;
        const auto& version = piece ? idea.pieces[row.version] : idea.versions[row.version];
        const bool unused = version.plays.empty();
        double window = 0.0;
        for (const auto& v : idea.versions) window = std::max(window, v.lengthBeats);
        drawPicture(renderer, picture, version.ids.front(), piece ? 0.0 : window, version.lengthBeats, unused);
        const std::string copies = version.ids.size() > 1 ? " \xC3\x97" + std::to_string(version.ids.size()) : "";
        const std::string where = PatternIdeas::whereText(version.plays, beatsPerBar());
        const float right = rect.right() - 6.0f;
        if (piece) {
            line(version.changed + copies, 4.0f, kSmall, unused ? faint : bright, right);
            line(where, 18.0f, kSmall, unused ? faint : soft, right);
        } else {
            line("Version " + std::to_string(version.number) + copies, 5.0f, nameSize, unused ? soft : bright, right);
            line(version.changed, 21.0f, kSmall, unused ? faint : soft, right);
            line(where, 35.0f, kSmall, faint, right);
        }
    }
    if (hovered && row.kind != Kind::Pieces && m_playIcon) {
        const NUIRect play = playRect(rect, row.kind);
        if (Skin::on()) Depth::key(renderer, play, kPlaySize * 0.5f);
        else renderer.fillRoundedRect(play, kPlaySize * 0.5f, theme.getColor("controlBackground"));
        m_playIcon->setBounds({play.x + 4.5f, play.y + 4.0f, 10.0f, 10.0f});
        m_playIcon->setColor(bright);
        m_playIcon->onRender(renderer);
    }
}

void PatternBrowserPanel::renderPatternList(AestraUI::NUIRenderer& renderer) {
    const auto b = getBounds();
    for (size_t i = 0; i < m_rows.size(); ++i) {
        const NUIRect rect = patternRowRect(i);
        if (rect.bottom() < b.y + m_headerHeight) continue;
        if (rect.y > b.bottom()) break;
        drawPatternRow(renderer, m_rows[i], rect, static_cast<int>(i) == m_hoveredRow);
    }
}

void PatternBrowserPanel::drawPatternFilters(AestraUI::NUIRenderer& renderer) {
    auto& theme = AestraUI::NUIThemeManager::getInstance();
    const auto b = getBounds();
    constexpr float kSize = 10.0f;
    const char* names[] = {"All", "In the song", "Not used", "Copies"};
    float widths[4], total = 0.0f;
    for (int i = 0; i < 4; ++i) total += widths[i] = renderer.measureText(names[i], kSize).width;
    const float pad = std::clamp((b.width - 16.0f - total) / 8.0f, 3.0f, 8.0f); // all four fit in a narrow browser
    float x = b.x + 8.0f;
    m_filterRects.clear();
    for (int i = 0; i < 4; ++i) {
        const NUIRect chip{std::round(x), b.y + 42.0f, std::round(widths[i] + pad * 2.0f), 20.0f};
        const bool on = static_cast<int>(m_patternFilter) == i;
        if (on && Skin::on()) Depth::key(renderer, chip, 5.0f);
        else if (on) renderer.fillRoundedRect(chip, 4.0f, theme.getColor("surfaceTertiary"));
        renderer.drawTextCentered(names[i], chip, kSize, theme.getColor(on ? "textPrimary" : "textSecondary").withAlpha(on ? 0.92f : 0.75f));
        m_filterRects.push_back(chip);
        x += widths[i] + pad * 2.0f;
    }
}

bool PatternBrowserPanel::pressPatternArea(const AestraUI::NUIMouseEvent& event) {
    const bool left = event.pressed && event.button == AestraUI::NUIMouseButton::Left;
    const bool right = event.pressed && event.button == AestraUI::NUIMouseButton::Right;
    auto& drag = AestraUI::NUIDragDropManager::getInstance();
    if (m_dragPotential && !left) {
        const float dx = event.position.x - m_dragStartPos.x, dy = event.position.y - m_dragStartPos.y;
        if (std::sqrt(dx * dx + dy * dy) >= drag.getDragThreshold()) {
            AestraUI::DragData data;
            data.type = AestraUI::DragDataType::Pattern;
            data.displayName = patternName(m_dragPatternId.value);
            data.customData = m_dragPatternId;
            data.previewWidth = 120.0f;
            data.previewHeight = m_itemHeight;
            data.accentColor = m_selectedColor;
            drag.beginDrag(data, m_dragStartPos, this);
            m_isDragging = true;
            m_dragPotential = false;
            if (m_onPatternDragStart) m_onPatternDragStart(m_dragPatternId);
            return true;
        }
    }
    if (left)
        for (size_t i = 0; i < m_filterRects.size(); ++i)
            if (m_filterRects[i].contains(event.position)) {
                setPatternFilter(static_cast<PatternIdeas::Filter>(i));
                return true;
            }

    const int hit = getBounds().contains(event.position) ? patternRowAt(event.position.y) : -1;
    if (hit != m_hoveredRow) {
        m_hoveredRow = hit;
        repaint();
    }
    if (hit < 0 || (!left && !right)) return false;
    const PatternRow row = m_rows[static_cast<size_t>(hit)]; // a copy: picking a pattern can rebuild the rows
    const NUIRect rect = patternRowRect(static_cast<size_t>(hit));
    const bool opens = row.kind == Kind::Pieces || (row.kind == Kind::Idea && row.patterns.size() > 1);
    if (left && opens && (row.kind == Kind::Pieces || event.position.x >= rect.right() - kArrowRoom)) {
        toggleRow(static_cast<size_t>(hit));
        return true;
    }
    if (row.kind == Kind::Pieces) return true;
    // The one of its copies that is already picked, else the first.
    const bool holds = row.kind != Kind::Idea && std::find(row.patterns.begin(), row.patterns.end(), m_selectedPatternId.value) != row.patterns.end();
    const PatternID pattern = holds ? m_selectedPatternId : PatternID{row.patterns.front()};
    if (left && playRect(rect, row.kind).contains(event.position)) {
        if (m_onPatternPreviewRequested) m_onPatternPreviewRequested(pattern);
        return true;
    }
    if (right) {
        pickPattern(pattern, Aestra::Reason::Click);
        showPatternContextMenu(row, event.position);
        repaint();
        return true;
    }
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    const bool twice = m_lastClickedPatternId == pattern && now - m_lastClickTime < 0.4;
    m_lastClickTime = now;
    m_lastClickedPatternId = pattern;
    if (m_onPatternSelected) m_onPatternSelected(pattern);
    pickPattern(pattern, Aestra::Reason::Click);
    m_dragPotential = !twice;
    m_dragStartPos = event.position;
    m_dragPatternId = pattern;
    m_dragClipId = ClipSourceID{};
    if (twice && m_onPatternDoubleClick) m_onPatternDoubleClick(pattern);
    repaint();
    return true;
}

void PatternBrowserPanel::showPatternContextMenu(const PatternRow& row, const AestraUI::NUIPoint& position) {
    AestraUI::NUIContextMenu::detach(m_patternContextMenu);
    m_patternContextMenu = std::make_shared<AestraUI::NUIContextMenu>();
    m_patternContextMenu->setOnHide([this]() { AestraUI::NUIContextMenu::detach(m_patternContextMenu); });
    const PatternID pattern = m_selectedPatternId;
    m_patternContextMenu->addItem("Open in piano roll", [this, pattern]() { if (m_onPatternDoubleClick) m_onPatternDoubleClick(pattern); });
    m_patternContextMenu->addItem("Place in timeline", [this, pattern]() { if (m_onPatternPlaceOnTimelineRequested) m_onPatternPlaceOnTimelineRequested(pattern); });
    m_patternContextMenu->addItem("Preview", [this, pattern]() { if (m_onPatternPreviewRequested) m_onPatternPreviewRequested(pattern); });
    if (row.kind == Kind::Idea && row.patterns.size() > 1) {
        const uint64_t key = m_shownIdeas[row.idea].key;
        m_patternContextMenu->addItem(m_openIdeas.count(key) ? "Hide versions" : "Show versions", [this, key]() {
            for (size_t i = 0; i < m_rows.size(); ++i)
                if (m_rows[i].kind == Kind::Idea && m_shownIdeas[m_rows[i].idea].key == key) return toggleRow(i);
        });
    }
    auto hide = std::make_shared<AestraUI::NUIContextMenuItem>("Hide from this list");
    const bool plays = m_trackManager && std::any_of(row.patterns.begin(), row.patterns.end(), [&](uint64_t id) { return m_trackManager->getPlaylistModel().isPatternUsed(PatternID{id}); });
    hide->setEnabled(!plays); // what the song plays always shows
    hide->setOnClick([this, patterns = row.patterns]() {
        m_removedPatternIds.insert(patterns.begin(), patterns.end());
        m_selectedPatternId = PatternID{};
        pushSelection(Aestra::Reason::Command);
        refreshPatterns();
        repaint();
    });
    m_patternContextMenu->addItem(hide);
    AestraUI::NUIContextMenu::attachAndShow(this, m_patternContextMenu, position);
}

} // namespace Audio
} // namespace Aestra

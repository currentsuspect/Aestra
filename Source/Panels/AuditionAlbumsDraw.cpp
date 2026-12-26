// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// How Audition's album pages look, from the drawings the owner approved on 24 Dec 2026.
#include "AuditionAlbumsPage.h"

#include "../AestraUI/Base/NUISegmentedControl.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Graphics/NUIDepth.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "../AestraUI/Widgets/HistorySheet.h"
#include "../Core/AuditionLibrary.h"
#include "../Core/VersionTime.h"
#include "AuditionAlbumsWords.h"
#include "AuditionCover.h"
#include "AuditionFit.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>

using namespace AestraUI;

namespace Aestra {

std::vector<uint8_t> readAlbumPicture(const std::string& file, int& size); // AuditionAlbumsPage.cpp

namespace {
using HistorySheet::ButtonKind;

NUIColor color(const char* name) { return NUIThemeManager::getInstance().getColor(name); }

uint64_t nowMs() {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
}

std::string mmss(double seconds) {
    const int total = static_cast<int>(std::max(0.0, seconds) + 0.5);
    char buf[24];
    if (total >= 3600) std::snprintf(buf, sizeof buf, "%d:%02d:%02d", total / 3600, total / 60 % 60, total % 60);
    else std::snprintf(buf, sizeof buf, "%d:%02d", total / 60, total % 60);
    return buf;
}

/// "Today", "Yesterday", "Nov 4"
std::string day(uint64_t ms) {
    std::string s = VersionTime::ago(ms, nowMs());
    if (s.rfind("today", 0) == 0) return "Today";
    if (!s.empty()) s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
    return s;
}

std::string mixLine(const Albums::Song& s) {
    if (s.project && s.badge.empty()) return "No bounce yet";
    return s.badge.empty() ? mmss(s.seconds) : s.badge + " \xc2\xb7 " + mmss(s.seconds);
}

void left(NUIRenderer& r, const std::string& text, float x, const NUIRect& in, float size, const NUIColor& c, float width) {
    r.drawText(fitText(r, text, size, width), {x, std::round(r.calculateTextY(in, size))}, size, c);
}
void rightText(NUIRenderer& r, const std::string& text, float right, const NUIRect& in, float size, const NUIColor& c) {
    r.drawText(text, {right - r.measureText(text, size).width, std::round(r.calculateTextY(in, size))}, size, c);
}

/// Rounds the corners of a square picture by painting what is behind it back over them.
void roundCorners(NUIRenderer& r, const NUIRect& at, float radius, const NUIColor& bed) {
    for (int row = 0; row < static_cast<int>(std::ceil(radius)); ++row) {
        const float dy = radius - (static_cast<float>(row) + 0.5f), cut = radius - std::sqrt(std::max(0.0f, radius * radius - dy * dy));
        const float whole = std::floor(cut), part = cut - whole;
        for (const float y : {at.y + static_cast<float>(row), at.bottom() - static_cast<float>(row) - 1.0f}) {
            if (whole > 0.0f) {
                r.fillRect({at.x, y, whole, 1.0f}, bed);
                r.fillRect({at.right() - whole, y, whole, 1.0f}, bed);
            }
            r.fillRect({at.x + whole, y, 1.0f, 1.0f}, bed.withAlpha(bed.a * part));
            r.fillRect({at.right() - whole - 1.0f, y, 1.0f, 1.0f}, bed.withAlpha(bed.a * part));
        }
    }
}

/// The small waveform that stands for a song.
void songMark(NUIRenderer& r, float x, float cy, const NUIColor& c) {
    static const float heights[] = {5.0f, 9.0f, 7.0f, 14.0f, 10.0f, 12.0f, 5.0f};
    for (int i = 0; i < 7; ++i) r.fillRoundedRect({x + 4.0f * static_cast<float>(i), cy - heights[i] * 0.5f, 2.0f, heights[i]}, 1.0f, c);
}

void grip(NUIRenderer& r, float x, float cy, const NUIColor& c) {
    for (int col = 0; col < 2; ++col)
        for (int row = -1; row <= 1; ++row) r.fillCircle({x + 7.0f * static_cast<float>(col), cy + 6.0f * static_cast<float>(row)}, 1.2f, c);
}

NUIColor stageColor(const std::string& stage) {
    if (stage == "done") return color("success");
    if (stage == "mixing") return color("warning");
    if (stage == "recording") return color("error");
    if (stage == "writing") return color("textSecondary");
    if (stage == "idea") return color("textDisabled");
    return color("accentText"); // the producer's own
}

void lyricsMark(NUIRenderer& r, float x, float cy, const NUIColor& c) {
    static const float widths[] = {13.0f, 9.0f, 12.0f, 7.0f};
    for (int i = 0; i < 4; ++i) r.fillRoundedRect({x, cy - 7.0f + 4.0f * static_cast<float>(i), widths[i], 1.6f}, 0.8f, c);
}
void notesMark(NUIRenderer& r, float x, float cy, const NUIColor& c, const NUIColor& bed) {
    r.fillRoundedRect({x, cy - 7.0f, 13.0f, 14.0f}, 2.5f, c);
    r.fillRect({x + 3.0f, cy - 1.0f, 7.0f, 1.4f}, bed);
    r.fillRect({x + 3.0f, cy + 2.5f, 5.0f, 1.4f}, bed);
}
void clipMark(NUIRenderer& r, float x, float cy, const NUIColor& c) {
    r.strokeRoundedRect({x, cy - 7.0f, 8.0f, 14.0f}, 4.0f, 1.4f, c);
    r.strokeRoundedRect({x + 2.6f, cy - 3.5f, 3.0f, 8.0f}, 1.5f, 1.1f, c);
}

void crumb(NUIRenderer& r, const NUIRect& at, const std::string& here, bool hot) {
    const NUIColor muted = color("textSecondary");
    left(r, "Albums", at.x, at, 12.5f, hot ? color("textPrimary") : muted, 90.0f);
    if (here.empty()) return;
    const float x = at.x + r.measureText("Albums", 12.5f).width + 9.0f, cy = at.y + at.height * 0.5f;
    r.drawLine({x, cy - 3.5f}, {x + 3.5f, cy}, 1.3f, muted);
    r.drawLine({x + 3.5f, cy}, {x, cy + 3.5f}, 1.3f, muted);
    left(r, here, x + 11.0f, at, 12.5f, muted, 200.0f);
}

/// The last folders of a path as a person reads them: "Music / Aestra Albums / Sunday Garage".
std::string placeText(const std::string& folder) {
    std::vector<std::string> parts;
    for (const auto& part : std::filesystem::u8path(folder)) if (part.has_filename()) parts.push_back(part.u8string());
    std::string s;
    for (size_t i = parts.size() > 3 ? parts.size() - 3 : 0; i < parts.size(); ++i) s += (s.empty() ? "" : " / ") + parts[i];
    return s;
}
} // namespace

void AuditionAlbumsPage::drawPicture(NUIRenderer& r, const Rect& at, const std::string& file, const std::string& name, const NUIColor& bed) {
    Picture* pic = file.empty() ? nullptr : &m_pictures[file];
    if (pic && !pic->asked) { // decoded on the worker; the drawn cover stands in until it is ready
        pic->asked = true;
        run(m_looks, [this, file]() -> std::function<void()> {
            int size = 0;
            auto rgba = std::make_shared<std::vector<uint8_t>>(readAlbumPicture(file, size));
            return [this, file, rgba, size]() { m_pictures[file].rgba = std::move(*rgba); m_pictures[file].size = size; };
        });
    }
    if (pic && !pic->rgba.empty() && pic->texture == 0) {
        pic->texture = r.createTexture(pic->rgba.data(), pic->size, pic->size);
        std::vector<uint8_t>().swap(pic->rgba);
    }
    if (pic && pic->texture) r.drawTexture(pic->texture, at, {0.0f, 0.0f, static_cast<float>(pic->size), static_cast<float>(pic->size)});
    else drawCover(r, at, AuditionLibrary::seedOf(name));
    roundCorners(r, at, 6.0f, bed);
}

void AuditionAlbumsPage::drawShelf(NUIRenderer& r) {
    const NUIColor text = color("textPrimary"), muted = color("textSecondary"), bed = color("backgroundPrimary");
    const auto l = shelfLayout();
    const auto cards = shownCards();
    const auto loose = shownLoose();
    r.drawText("Albums", {l.title.x, l.title.y}, 34.0f, text);
    HistorySheet::drawButton(r, l.newAlbum, "New album", ButtonKind::Primary, m_hot == "new", false);
    NUISegmentedControl::paintPill(r, l.filter, AlbumsWords::filters(), static_cast<float>(m_filter), static_cast<size_t>(m_filter), m_hoverSwitch);

    r.setClipRect(l.view);
    for (size_t i = 0; i < l.covers.size(); ++i) {
        const auto& c = m_shelf.cards[cards[i]];
        const Rect& at = l.covers[i];
        if (at.y > l.view.bottom() || l.tile(i).bottom() < l.view.y) continue;
        drawPicture(r, at, c.cover, c.name, bed);
        const bool target = m_drag == Drag::LooseSong && m_dropCard == static_cast<int>(cards[i]);
        if (target) r.strokeRoundedRect({at.x - 4.0f, at.y - 4.0f, at.width + 8.0f, at.height + 8.0f}, 10.0f, 2.5f, color("selectionEdge"));
        else if (m_hoverItem == static_cast<int>(i) && m_drag == Drag::None) Depth::hoverFill(r, at, 6.0f, NUIColor::white().withAlpha(0.06f));
        r.drawText(fitText(r, c.name, 14.0f, at.width), {at.x, at.bottom() + 12.0f}, 14.0f, text);
        if (c.state == Albums::LoadState::Missing || c.state == Albums::LoadState::Damaged) {
            const bool missing = c.state == Albums::LoadState::Missing;
            r.drawText(fitText(r, missing ? "Not on this disk now" : "The album file is damaged", 12.5f, at.width), {at.x, at.bottom() + 33.0f}, 12.5f, color("warning"));
            continue;
        }
        r.drawText(fitText(r, Albums::kindName(c.kind) + " \xc2\xb7 " + AlbumsWords::songs(c.songs), 12.5f, at.width), {at.x, at.bottom() + 33.0f}, 12.5f, muted);
        if (c.songs == 0) continue;
        const Rect bar{at.x, at.bottom() + 58.0f, at.width, 4.0f};
        r.fillRoundedRect(bar, 2.0f, color("surfaceRaised"));
        const float part = static_cast<float>(c.done) / static_cast<float>(c.songs);
        if (part > 0.0f) r.fillRoundedRect({bar.x, bar.y, std::max(4.0f, bar.width * part), 4.0f}, 2.0f, color("success"));
        const bool all = c.done == c.songs;
        r.drawText(all ? "Done" : std::to_string(c.done) + " of " + std::to_string(c.songs) + " done", {at.x, at.bottom() + 68.0f}, 11.5f, all ? color("success") : color("textDisabled"));
    }
    if (l.covers.empty() && m_shelf.read) {
        Depth::bed(r, l.empty, 8.0f);
        const bool none = m_shelf.cards.empty();
        const Rect one{l.empty.x, l.empty.y + 66.0f, l.empty.width, 24.0f}, two{l.empty.x, l.empty.y + 92.0f, l.empty.width, 20.0f};
        r.drawTextCentered(m_shelf.damaged ? "The list of albums can't be read" : none ? "Your albums go here" : "None of these yet", one, 15.0f, text);
        r.drawTextCentered(m_shelf.damaged ? "Your albums are still in their folders. Making a new one starts a new list and keeps this one."
                           : none ? "Put the songs of an EP, an album or a tape together, in order, with their lyrics and notes."
                                  : "Make one with New album.", two, 12.5f, muted);
    }
    if (!loose.empty()) {
        left(r, "Songs not on an album yet", l.songsHeader.x, l.songsHeader, 17.0f, text, l.songsHeader.width - 160.0f);
        const bool more = m_shelf.loose.size() > loose.size() || m_allLoose;
        const std::string hint = !more ? (m_shelf.cards.empty() ? "" : "Drag one onto an album") : m_allLoose ? "Show fewer" : "Show all " + std::to_string(m_shelf.loose.size());
        rightText(r, hint, l.showAll.right(), l.showAll, 12.0f, more ? (m_hot == "all" ? text : color("accentText")) : color("textDisabled"));
    }
    for (size_t i = 0; i < l.songs.size(); ++i) {
        const auto& s = m_shelf.songs[loose[i]];
        const Rect& at = l.songs[i];
        const bool held = m_drag == Drag::LooseSong && m_pressIndex == loose[i];
        r.fillRoundedRect(at, 8.0f, m_hoverSong == static_cast<int>(i) && m_drag == Drag::None ? color("surfaceTertiary") : color("backgroundSecondary"));
        songMark(r, at.x + 16.0f, at.y + at.height * 0.5f, color("accentText").withAlpha(held ? 0.3f : 1.0f));
        const float tx = at.x + 58.0f, tw = at.width - 72.0f;
        r.drawText(fitText(r, s.name, 14.0f, tw), {tx, at.y + 10.0f}, 14.0f, held ? color("textDisabled") : text);
        r.drawText(fitText(r, mixLine(s) + " \xc2\xb7 " + day(s.modifiedMs), 12.0f, tw), {tx, at.y + 30.0f}, 12.0f, held ? color("textDisabled") : muted);
    }
    r.clearClipRect();
}

void AuditionAlbumsPage::drawMaker(NUIRenderer& r) {
    const NUIColor text = color("textPrimary"), muted = color("textSecondary"), faint = color("textDisabled"), bed = color("backgroundPrimary");
    const auto l = makerLayout();
    const std::string name = AlbumsWords::trimmed(m_name->getText());
    crumb(r, l.crumb, "New album", m_hot == "back");
    if (!m_coverPick.empty()) drawPicture(r, l.cover, m_coverPick, name, bed);
    else {
        r.fillRoundedRect(l.cover, 6.0f, m_hot == "cover" ? color("surfaceTertiary") : color("backgroundSecondary"));
        const NUIPoint c{l.cover.x + l.cover.width * 0.5f, l.cover.y + 73.0f};
        r.drawLine({c.x - 16.0f, c.y}, {c.x + 16.0f, c.y}, 1.6f, muted);
        r.drawLine({c.x, c.y - 16.0f}, {c.x, c.y + 16.0f}, 1.6f, muted);
        r.drawTextCentered("Add a cover", {l.cover.x, l.cover.y + 105.0f, l.cover.width, 20.0f}, 13.0f, text);
        r.drawTextCentered("or we draw one", {l.cover.x, l.cover.y + 124.0f, l.cover.width, 18.0f}, 12.0f, faint);
    }
    r.fillRect(l.underline, m_name->isFocused() ? color("selectionEdge") : color("surfaceRaised"));
    std::vector<std::string> kinds;
    for (const char* k : AlbumsWords::kKinds) kinds.push_back(Albums::kindName(k));
    NUISegmentedControl::paintPill(r, l.kinds, kinds, static_cast<float>(m_kind), static_cast<size_t>(m_kind), m_hoverSwitch);
    left(r, "Saved in", l.place.x, l.place, 12.5f, faint, 60.0f);
    const float px = l.place.x + r.measureText("Saved in", 12.5f).width + 6.0f;
    left(r, placeText(makerFolder()), px, l.place, 12.5f, muted, l.place.right() - px - 8.0f);
    left(r, "Change", l.change.x, l.change, 12.5f, m_hot == "change" ? text : color("accentText"), l.change.width);

    left(r, "Start with songs", l.songsTitle.x, l.songsTitle, 17.0f, text, 200.0f);
    left(r, "or add them later", l.songsTitle.x + r.measureText("Start with songs", 17.0f).width + 14.0f, l.songsTitle, 12.5f, faint, 140.0f);
    Depth::bed(r, l.search, buttonRadius(l.search.height));

    r.setClipRect(l.list);
    const auto rows = offered();
    for (size_t i = 0; i < l.rows.size(); ++i) {
        const Rect& at = l.rows[i];
        if (at.y > l.list.bottom() || at.bottom() < l.list.y) continue;
        const bool hot = m_hoverItem == static_cast<int>(i);
        if (i == rows.size()) { // the last row
            if (hot) Depth::hoverFill(r, at, 8.0f, color("backgroundSecondary"));
            left(r, "Choose a sound from anywhere...", at.x + 50.0f, at, 13.0f, hot ? text : muted, at.width - 60.0f);
            continue;
        }
        const auto& s = rows[i] < m_added.size() ? m_added[rows[i]] : m_shelf.songs[rows[i] - m_added.size()];
        const int pick = pickOf(s.file);
        if (pick >= 0) r.fillRoundedRect(at, 8.0f, color("selectionTint"));
        else if (hot) Depth::hoverFill(r, at, 8.0f, color("backgroundSecondary"));
        const Rect box{at.x + 14.0f, at.y + 11.0f, 20.0f, 20.0f};
        if (pick >= 0) {
            r.fillRoundedRect(box, 5.0f, color("primary"));
            r.drawTextCentered(std::to_string(pick + 1), box, pick < 99 ? 12.0f : 9.0f, NUIThemeManager::getInstance().getCurrentTheme().textOnPrimary);
        } else Depth::bed(r, box, 5.0f);
        left(r, s.name, at.x + 50.0f, at, 14.0f, text, at.width * 0.365f - 58.0f);
        left(r, s.project ? "Project" : "Sound", at.x + at.width * 0.365f, at, 12.5f, muted, 60.0f);
        const bool none = s.project && s.badge.empty();
        left(r, mixLine(s), at.x + at.width * 0.518f, at, 12.5f, none ? faint : muted, at.width * 0.25f);
        if (s.modifiedMs) rightText(r, day(s.modifiedMs), at.right() - 16.0f, at, 12.5f, faint);
    }
    r.clearClipRect();

    if (l.rail.width > 0.0f) {
        r.fillRect(l.rail, color("backgroundSecondary"));
        const float x = l.rail.x + AuditionAlbumsLayout::kRailPad;
        r.drawText("Track order", {x, l.rail.y + 34.0f}, 16.0f, text);
        r.drawText(m_picks.empty() ? "Pick songs and they line up here" : m_picks.size() > 1 ? "Drag to change it" : AlbumsWords::songs(m_picks.size()), {x, l.rail.y + 58.0f}, 12.5f, faint);
        for (size_t i = 0; i < l.order.size(); ++i) {
            const Rect& at = l.order[i];
            const bool held = m_drag == Drag::PickOrder && m_pressIndex == i;
            r.fillRoundedRect(at, std::min(8.0f, at.height * 0.5f), m_hoverSong == static_cast<int>(i) || held ? color("surfaceRaised") : color("surfaceTertiary"));
            if (at.height < 14.0f) continue; // more songs than lines of text: the numbers in the list still say the order
            const float size = std::min(13.5f, at.height * 0.62f);
            left(r, std::to_string(i + 1), at.x + 14.0f, at, std::min(12.5f, size), faint, 24.0f);
            left(r, m_picks[i].name, at.x + 38.0f, at, size, held ? faint : text, at.width - 72.0f);
            if (at.height > 20.0f) grip(r, at.right() - 22.0f, at.y + at.height * 0.5f, faint);
        }
        if (m_drag == Drag::PickOrder && !l.order.empty()) {
            const float y = m_gap < l.order.size() ? l.order[m_gap].y - 4.0f : l.order.back().bottom() + 2.0f;
            r.fillRoundedRect({l.order[0].x, y, l.order[0].width, 2.0f}, 1.0f, color("selectionEdge"));
        }
    }
    const std::string kind = Albums::kindName(AlbumsWords::kKinds[m_kind]);
    std::string word = kind;
    if (word != "EP") word[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(word[0])));
    HistorySheet::drawButton(r, l.cancel, "Cancel", ButtonKind::Secondary, m_hot == "cancel", false);
    HistorySheet::drawButton(r, l.create, m_making ? "Making it..." : "Create " + word, ButtonKind::Primary, m_hot == "create" && !m_making, false);
}

void AuditionAlbumsPage::drawAlbum(NUIRenderer& r) {
    const NUIColor text = color("textPrimary"), muted = color("textSecondary"), faint = color("textDisabled"), bed = color("backgroundPrimary");
    const auto l = albumLayout();
    crumb(r, l.crumb, "", m_hot == "back");
    if (!m_viewRead) return;
    drawPicture(r, l.cover, m_view.cover, m_view.name, bed);
    if (m_hot == "cover" && !m_view.readOnly) {
        r.fillRoundedRect(l.cover, 6.0f, NUIColor::black().withAlpha(0.45f));
        r.drawTextCentered("Change cover", l.cover, 12.5f, NUIColor::white());
    }
    left(r, Albums::kindName(m_view.kind), l.kind.x, l.kind, 12.5f, muted, l.kind.width);
    static const float sizes[] = {34.0f, 28.0f, 22.0f};
    const float size = fitFontSize(r, m_view.name, sizes, l.name.width);
    left(r, m_view.name, l.name.x, l.name, size, text, l.name.width);
    if (m_view.state == Albums::LoadState::Damaged || m_view.state == Albums::LoadState::Missing) {
        left(r, m_view.error.empty() ? "This album isn't on this disk now." : m_view.error, l.line.x, l.line, 13.0f, color("warning"), l.line.width);
        return;
    }
    std::string line = AlbumsWords::songs(m_view.rows.size());
    if (m_view.seconds > 0.0) line += " \xc2\xb7 " + mmss(m_view.seconds);
    if (!m_view.rows.empty()) line += " \xc2\xb7 " + std::to_string(m_view.done) + " done";
    if (m_view.readOnly) line += " \xc2\xb7 made in a newer Aestra, so it can only be read";
    left(r, line, l.line.x, l.line, 13.0f, muted, l.line.width);
    HistorySheet::drawButton(r, l.play, "", ButtonKind::Primary, m_hot == "play", false);
    const NUIColor onPrimary = NUIThemeManager::getInstance().getCurrentTheme().textOnPrimary;
    for (int i = 0; i < 11; ++i) {
        const float half = 6.5f * (1.0f - static_cast<float>(i) / 11.0f);
        r.fillRect({l.play.x + 17.0f + static_cast<float>(i), l.play.y + 18.0f - half, 1.0f, half * 2.0f}, onPrimary);
    }
    left(r, "Play album", l.play.x + 36.0f, l.play, 12.0f, onPrimary, l.play.width - 40.0f);
    if (!m_view.readOnly) HistorySheet::drawButton(r, l.add, "Add song", ButtonKind::Secondary, m_hot == "add", false);

    if (!m_view.rows.empty()) {
        left(r, "Song", l.titleX, l.header, 12.0f, faint, 80.0f);
        left(r, "Stage", l.stageX, l.header, 12.0f, faint, 80.0f);
        left(r, "Mix", l.mixX, l.header, 12.0f, faint, 80.0f);
        left(r, "Attached", l.attachedX, l.header, 12.0f, faint, 80.0f);
    }
    r.setClipRect(l.list);
    for (size_t i = 0; i < l.rows.size(); ++i) {
        const Rect& at = l.rows[i];
        if (at.y > l.list.bottom() || at.bottom() < l.list.y) continue;
        const auto& row = m_view.rows[i];
        const bool hot = m_hoverItem == static_cast<int>(i) && m_drag == Drag::None, held = m_drag == Drag::AlbumRow && m_pressIndex == i;
        const bool playing = !m_playing.empty() && row.song.audio == m_playing;
        const bool lit = playing || row.id == m_selected;
        if (lit) r.fillRoundedRect(at, 8.0f, color("selectionTint"));
        else if (hot) Depth::hoverFill(r, at, 8.0f, color("backgroundSecondary"));
        const float cy = at.y + at.height * 0.5f;
        if (playing) {
            for (int k = 0; k < 3; ++k) {
                const float h = 5.0f + 8.0f * (0.5f + 0.5f * std::sin(static_cast<float>(std::fmod(m_clock * 7.0, 6.2831853)) + static_cast<float>(k) * 1.7f));
                r.fillRoundedRect({at.x + 10.0f + 5.0f * static_cast<float>(k), cy + 6.0f - h, 3.0f, h}, 1.0f, color("accentText"));
            }
        } else left(r, std::to_string(i + 1), at.x + 14.0f, at, 13.0f, faint, 26.0f);
        const bool typing = row.id == m_editId && m_editing != Edit::None;
        if (typing) Depth::bed(r, m_edit->getBounds(), 8.0f);
        if (!typing || m_editing != Edit::Title) left(r, row.title, l.titleX, at, 14.0f, held ? faint : text, l.stageX - l.titleX - 14.0f);
        if (!typing || m_editing != Edit::Stage) {
            const Rect stage = l.stage(i);
            if (hot && m_hot == "stage" && !m_view.readOnly) Depth::hoverFill(r, stage, 8.0f, color("surfaceTertiary"));
            r.fillCircle({l.stageX + 4.0f, cy}, 4.0f, stageColor(row.stage));
            left(r, Albums::stageName(row.stage), l.stageX + 16.0f, at, 13.0f, text, stage.right() - l.stageX - 22.0f);
        }
        const float mixW = l.attachedX - l.mixX - 8.0f;
        if (row.linked && !row.found) left(r, m_finding == row.id ? "Looking for it..." : m_hooks.pickProject ? "Project moved" : "Missing", l.mixX, at, 13.0f, color("warning"), mixW);
        else if (!row.linked) left(r, "Nothing yet", l.mixX, at, 13.0f, faint, mixW);
        else if (row.song.audio.empty()) left(r, "No bounce yet", l.mixX, at, 13.0f, faint, mixW);
        else {
            left(r, row.song.badge.empty() ? "Sound" : row.song.badge, l.mixX, at, 13.0f, text, 48.0f);
            const float lx = row.song.badge.empty() ? l.mixX + 48.0f : l.lengthX;
            left(r, mmss(row.song.seconds), lx, at, 13.0f, muted, l.attachedX - lx - 6.0f);
        }
        if (row.lyrics) lyricsMark(r, l.attachedX, cy, muted);
        if (row.notes) notesMark(r, l.attachedX + 30.0f, cy, muted, lit ? color("selectionTint") : bed);
        if (row.files) {
            clipMark(r, l.attachedX + 61.0f, cy, muted);
            left(r, std::to_string(row.files), l.attachedX + 76.0f, at, 12.0f, muted, 24.0f);
        }
        if (row.linked && !row.found && m_finding != row.id) HistorySheet::drawButton(r, l.find(i), "Find", ButtonKind::Secondary, hot && m_hot == "find", false);
    }
    if (m_drag == Drag::AlbumRow && !l.rows.empty()) {
        const float y = m_gap < l.rows.size() ? l.rows[m_gap].y - 1.0f : l.rows.back().bottom() - 1.0f;
        r.fillRoundedRect({l.rows[0].x, y, l.rows[0].width, 2.0f}, 1.0f, color("selectionEdge"));
    }
    const float after = l.list.y + static_cast<float>(l.rows.size()) * AuditionAlbumsLayout::kTrackH - m_scroll + 18.0f;
    r.drawText(l.rows.empty() ? "No songs yet. Add song puts the first one here." : "Drag a song to move it. Double-click to play from there.", {l.list.x + 14.0f, after}, 12.5f, faint);
    r.clearClipRect();

    if (l.rail.width > 0.0f) {
        r.fillRect(l.rail, color("backgroundSecondary"));
        r.drawText("Album notes", {l.rail.x + AuditionAlbumsLayout::kRailPad, l.rail.y + 34.0f}, 16.0f, text);
    }
}

void AuditionAlbumsPage::drawDragged(NUIRenderer& r) {
    if (m_drag == Drag::None) return;
    std::string name, line;
    if (m_drag == Drag::LooseSong && m_pressIndex < m_shelf.songs.size()) {
        name = m_shelf.songs[m_pressIndex].name;
        line = m_dropCard >= 0 ? "Add to " + m_shelf.cards[static_cast<size_t>(m_dropCard)].name : "Drop it on an album";
    } else if (m_drag == Drag::PickOrder && m_pressIndex < m_picks.size()) name = m_picks[m_pressIndex].name;
    else if (m_drag == Drag::AlbumRow && m_pressIndex < m_view.rows.size()) name = m_view.rows[m_pressIndex].title;
    const Rect b = getBounds();
    const float w = 206.0f, h = line.empty() ? 36.0f : 46.0f;
    const Rect at{std::clamp(m_pointer.x + 10.0f, b.x, std::max(b.x, b.right() - w)), std::clamp(m_pointer.y + 8.0f, b.y, std::max(b.y, b.bottom() - h)), w, h};
    Depth::floatingCard(r, at, 8.0f, color("surfaceRaised"));
    songMark(r, at.x + 14.0f, at.y + h * 0.5f, color("accentText"));
    if (line.empty()) { left(r, name, at.x + 54.0f, at, 13.5f, color("textPrimary"), w - 64.0f); return; }
    r.drawText(fitText(r, name, 13.5f, w - 64.0f), {at.x + 54.0f, at.y + 7.0f}, 13.5f, color("textPrimary"));
    r.drawText(fitText(r, line, 12.0f, w - 64.0f), {at.x + 54.0f, at.y + 25.0f}, 12.0f, m_dropCard >= 0 ? color("accentText") : color("textSecondary"));
}

void AuditionAlbumsPage::drawMessage(NUIRenderer& r) {
    if (m_messageLeft <= 0.0 || m_message.empty()) return;
    const Rect b = getBounds();
    const float w = std::min(b.width - 40.0f, r.measureText(m_message, 13.0f).width + 36.0f);
    const Rect at{b.x + (b.width - w) * 0.5f, b.bottom() - 56.0f, w, 38.0f};
    Depth::floatingCard(r, at, 8.0f, color("surfaceRaised"));
    r.drawTextCentered(fitText(r, m_message, 13.0f, w - 28.0f), at, 13.0f, m_problem ? color("warning") : color("textPrimary"));
}

void AuditionAlbumsPage::onRender(NUIRenderer& r) {
    if (!isVisible()) return;
    r.fillRect(getBounds(), color("backgroundPrimary"));
    if (m_mode == Mode::Shelf) drawShelf(r);
    else if (m_mode == Mode::Maker) drawMaker(r);
    else drawAlbum(r);
    renderChildren(r); // the text boxes
    drawDragged(r);
    drawMessage(r);
}

} // namespace Aestra

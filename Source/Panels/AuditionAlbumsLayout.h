// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUITypes.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace Aestra {

/**
 * @brief Where everything on Audition's album pages sits, from the drawings the owner approved on 24 Dec 2026: the
 * shelf of albums, the New album page, and one album's own page. Pure geometry, so clicks are tested without a window.
 */
struct AuditionAlbumsLayout {
    using Rect = AestraUI::NUIRect;
    static constexpr float kPad = 40.0f;
    static constexpr float kRailW = 282.0f;
    static constexpr float kRailPad = 24.0f;
    static constexpr float kButtonH = 36.0f;
    static constexpr float kSwitchH = 32.0f;
    static constexpr float kCoverGap = 28.0f;
    static constexpr float kCoverTarget = 188.0f;
    static constexpr float kCaptionH = 84.0f;
    static constexpr float kRowGap = 20.0f;
    static constexpr float kSongH = 54.0f;
    static constexpr float kSongGap = 14.0f;
    static constexpr float kPickH = 42.0f;
    static constexpr float kPickGap = 4.0f;
    static constexpr float kTrackH = 48.0f;

    /// The rail needs room beside it; a narrow window gives the whole page to the songs.
    static float railWidth(const Rect& page) { return page.width >= 820.0f ? kRailW : 0.0f; }

    // --- the shelf -------------------------------------------------------------------------------------------------
    struct Shelf {
        Rect title, newAlbum, filter, view; ///< view is the part that scrolls
        std::vector<Rect> covers;           ///< the pictures; each caption is kCaptionH below its picture
        Rect empty;                         ///< the well shown when there are no covers to show
        Rect songsHeader, showAll;
        std::vector<Rect> songs;
        float height = 0.0f;                ///< everything in view, unscrolled
        Rect tile(size_t i) const { const Rect& c = covers[i]; return {c.x, c.y, c.width, c.height + kCaptionH}; }
    };
    static int coverColumns(float width) {
        return std::max(2, static_cast<int>(std::lround((width + kCoverGap) / (kCoverTarget + kCoverGap))));
    }
    static int songColumns(float width) { return width >= 900.0f ? 3 : width >= 560.0f ? 2 : 1; }

    static Shelf shelf(const Rect& page, float scroll, size_t albums, size_t songs) {
        Shelf s;
        const float x = page.x + kPad, w = std::max(0.0f, page.width - kPad * 2.0f);
        s.newAlbum = {x + w - 122.0f, page.y + 32.0f, 122.0f, kButtonH};
        s.title = {x, page.y + 28.0f, std::max(0.0f, w - 142.0f), 42.0f};
        s.filter = {x, page.y + 84.0f, std::min(396.0f, w), kSwitchH};
        const float top = page.y + 128.0f;
        s.view = {page.x, top, page.width, std::max(0.0f, page.bottom() - top)};
        float y = top + 10.0f - scroll;
        const int cols = coverColumns(w);
        const float size = std::min(kCoverTarget * 1.2f, (w - kCoverGap * static_cast<float>(cols - 1)) / static_cast<float>(cols));
        for (size_t i = 0; i < albums; ++i) {
            const float col = static_cast<float>(i % static_cast<size_t>(cols)), row = static_cast<float>(i / static_cast<size_t>(cols));
            s.covers.push_back({x + col * (size + kCoverGap), y + row * (size + kCaptionH + kRowGap), size, size});
        }
        if (albums == 0) s.empty = {x, y, w, 188.0f};
        y = (albums ? s.covers.back().bottom() + kCaptionH : s.empty.bottom()) + 32.0f;
        if (songs > 0) {
            s.songsHeader = {x, y, w, 26.0f};
            s.showAll = {x + w - 150.0f, y, 150.0f, 26.0f};
            y += 40.0f;
            const int sc = songColumns(w);
            const float sw = (w - kSongGap * static_cast<float>(sc - 1)) / static_cast<float>(sc);
            for (size_t i = 0; i < songs; ++i) {
                const float col = static_cast<float>(i % static_cast<size_t>(sc)), row = static_cast<float>(i / static_cast<size_t>(sc));
                s.songs.push_back({x + col * (sw + kSongGap), y + row * (kSongH + 12.0f), sw, kSongH});
            }
            y = s.songs.back().bottom();
        }
        s.height = y + 28.0f + scroll - top;
        return s;
    }

    // --- making one ------------------------------------------------------------------------------------------------
    struct Maker {
        Rect crumb, cover, name, underline, kinds, place, change;
        Rect songsTitle, search, list;
        std::vector<Rect> rows; ///< one per song offered, scrolled
        Rect rail;
        std::vector<Rect> order; ///< the picked songs in the rail, in track order
        Rect cancel, create;
        float height = 0.0f;    ///< all the rows, unscrolled
    };
    static Maker maker(const Rect& page, float scroll, size_t offered, size_t picked) {
        Maker m;
        const float rail = railWidth(page), x = page.x + kPad;
        const float right = page.right() - rail - (rail > 0.0f ? 24.0f : kPad), w = std::max(0.0f, right - x);
        m.crumb = {x, page.y + 24.0f, 60.0f, 24.0f};
        m.cover = {x, page.y + 60.0f, 176.0f, 176.0f};
        const float nx = m.cover.right() + 28.0f, nw = std::max(120.0f, right - 24.0f - nx);
        m.name = {nx, page.y + 68.0f, nw, 48.0f};
        m.underline = {nx, m.name.bottom() + 2.0f, nw, 1.0f};
        m.kinds = {nx, page.y + 140.0f, std::min(446.0f, nw), kSwitchH};
        m.place = {nx, page.y + 192.0f, std::max(0.0f, nw - 70.0f), 24.0f};
        m.change = {m.place.right(), m.place.y, 70.0f, 24.0f};
        m.songsTitle = {x, page.y + 262.0f, w, 28.0f};
        m.search = {right - std::min(254.0f, w * 0.45f), page.y + 260.0f, std::min(254.0f, w * 0.45f), kSwitchH};
        const float actions = rail > 0.0f ? 0.0f : 72.0f; // with no rail the buttons sit under the list
        m.list = {x, page.y + 303.0f, w, std::max(0.0f, page.height - 303.0f - 12.0f - actions)};
        for (size_t i = 0; i < offered; ++i)
            m.rows.push_back({x, m.list.y + static_cast<float>(i) * (kPickH + kPickGap) - scroll, w, kPickH});
        m.height = static_cast<float>(offered) * (kPickH + kPickGap);
        m.rail = {page.right() - rail, page.y, rail, page.height};
        const float bw = 224.0f, bx = rail > 0.0f ? m.rail.x + kRailPad : right - bw - 10.0f, by = page.bottom() - 22.0f - kButtonH;
        m.cancel = {bx, by, 96.0f, kButtonH};
        m.create = {bx + 106.0f, by, 128.0f, kButtonH};
        if (rail > 0.0f) {
            // The order fits above the buttons whatever is picked: rows close up before any would hide under them.
            const float ox = m.rail.x + kRailPad, oy = page.y + 86.0f, room = by - 16.0f - oy;
            const float step = picked ? std::min(50.0f, room / static_cast<float>(picked)) : 50.0f;
            for (size_t i = 0; i < picked; ++i)
                m.order.push_back({ox, oy + static_cast<float>(i) * step, rail - kRailPad * 2.0f, std::max(4.0f, std::min(42.0f, step - 2.0f))});
        }
        return m;
    }

    // --- one album -------------------------------------------------------------------------------------------------
    struct Album {
        Rect crumb, cover, kind, name, line, play, add;
        Rect header, list;
        std::vector<Rect> rows;
        float titleX = 0.0f, stageX = 0.0f, mixX = 0.0f, lengthX = 0.0f, attachedX = 0.0f;
        Rect rail, notes;
        float height = 0.0f; ///< the rows and the hint under them, unscrolled
        Rect stage(size_t i) const { return {stageX - 8.0f, rows[i].y + 8.0f, mixX - stageX - 8.0f, rows[i].height - 16.0f}; }
        Rect find(size_t i) const { return {rows[i].right() - 74.0f, rows[i].y + 10.0f, 60.0f, 28.0f}; }
    };
    static Album album(const Rect& page, float scroll, size_t songs) {
        Album a;
        const float rail = railWidth(page), x = page.x + kPad;
        const float right = page.right() - rail - (rail > 0.0f ? 24.0f : kPad), w = std::max(0.0f, right - x);
        a.crumb = {x, page.y + 14.0f, 60.0f, 22.0f};
        a.cover = {x, page.y + 44.0f, 148.0f, 148.0f};
        const float tx = a.cover.right() + 24.0f, tw = std::max(80.0f, right - tx);
        a.kind = {tx, page.y + 50.0f, tw, 18.0f};
        a.name = {tx, page.y + 68.0f, tw, 44.0f};
        a.line = {tx, page.y + 116.0f, tw, 20.0f};
        a.play = {tx, a.cover.bottom() - kButtonH, 118.0f, kButtonH};
        a.add = {a.play.right() + 10.0f, a.play.y, 100.0f, kButtonH};
        a.header = {x, page.y + 214.0f, w, 24.0f};
        a.list = {x, page.y + 242.0f, w, std::max(0.0f, page.height - 242.0f)};
        for (size_t i = 0; i < songs; ++i)
            a.rows.push_back({x, a.list.y + static_cast<float>(i) * kTrackH - scroll, w, kTrackH});
        a.height = static_cast<float>(songs) * kTrackH + 56.0f;
        a.titleX = x + 44.0f;
        a.stageX = x + w * 0.365f;
        a.mixX = x + w * 0.563f;
        a.lengthX = a.mixX + 36.0f;
        a.attachedX = x + w * 0.756f;
        a.rail = {page.right() - rail, page.y, rail, page.height};
        if (rail > 0.0f) a.notes = {a.rail.x + kRailPad - 8.0f, page.y + 62.0f, rail - kRailPad * 2.0f + 16.0f, std::max(0.0f, page.height - 62.0f - 20.0f)};
        return a;
    }

    /// Where a dragged row would land among @p count rows: the gap nearest @p y, as an index before the move.
    static size_t gapAt(const std::vector<Rect>& rows, float y) {
        size_t gap = 0;
        while (gap < rows.size() && y > rows[gap].y + rows[gap].height * 0.5f) ++gap;
        return gap;
    }
    static float maxScroll(float height, float view) { return std::max(0.0f, height - view); }
};

} // namespace Aestra

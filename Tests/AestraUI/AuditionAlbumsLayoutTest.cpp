// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The album pages in Audition: nothing overlaps or leaves the page, at a wide window and at a narrow one.
#include "../../Source/Panels/AuditionAlbumsLayout.h"

#include <iostream>
#include <string>

using L = Aestra::AuditionAlbumsLayout;
using AestraUI::NUIRect;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "PASS: " : "FAIL: ") << what << '\n';
    if (!ok) ++g_failures;
}
bool overlap(const NUIRect& a, const NUIRect& b) { return a.x < b.right() - 0.01f && b.x < a.right() - 0.01f && a.y < b.bottom() - 0.01f && b.y < a.bottom() - 0.01f; }
bool inside(const NUIRect& in, const NUIRect& out) { return in.x >= out.x - 0.01f && in.right() <= out.right() + 0.01f; }
bool apart(const std::vector<NUIRect>& r) {
    for (size_t i = 0; i < r.size(); ++i)
        for (size_t j = i + 1; j < r.size(); ++j)
            if (overlap(r[i], r[j])) return false;
    return true;
}
} // namespace

int main() {
    for (const float width : {1134.0f, 1688.0f, 760.0f, 560.0f}) {
        const NUIRect page{232.0f, 32.0f, width, 648.0f};
        const std::string at = " at " + std::to_string(static_cast<int>(width));

        const auto s = L::shelf(page, 0.0f, 7, 6);
        std::vector<NUIRect> tiles;
        for (size_t i = 0; i < s.covers.size(); ++i) tiles.push_back(s.tile(i));
        check(apart(tiles) && apart(s.songs), "covers and songs keep apart" + at);
        check(inside(tiles[0], page) && inside(tiles.back(), page) && inside(s.songs[5], page) && inside(s.filter, page), "and stay on the page" + at);
        check(s.songsHeader.y > tiles.back().bottom() && s.songs[0].y > s.songsHeader.bottom() - 0.01f, "the loose songs come after the covers" + at);
        check(!overlap(s.title, s.newAlbum) && s.view.y >= s.filter.bottom(), "the heading, the button and the switch are clear of each other" + at);
        const auto moved = L::shelf(page, 60.0f, 7, 6);
        check(moved.covers[0].y == s.covers[0].y - 60.0f && moved.height == s.height && moved.newAlbum.y == s.newAlbum.y, "scrolling moves the covers, not the button" + at);

        const auto m = L::maker(page, 0.0f, 9, 3);
        check(!overlap(m.cover, m.name) && !overlap(m.kinds, m.cover) && !overlap(m.kinds, m.place) && !overlap(m.place, m.change), "the new album's name, kind and place sit beside its cover" + at);
        check(apart(m.rows) && m.rows[0].y >= m.search.bottom() && !overlap(m.cancel, m.create), "its songs start under the search" + at);
        check(m.rail.width > 0.0f ? !overlap(m.list, m.rail) && inside(m.create, m.rail) : m.create.y >= m.list.bottom(), "its buttons never cover the songs" + at);
        check(m.create.right() <= page.right() && m.create.bottom() <= page.bottom(), "and are always on the page" + at);

        const auto a = L::album(page, 0.0f, 6);
        check(apart(a.rows) && a.titleX < a.stageX && a.stageX < a.mixX && a.lengthX < a.attachedX && a.attachedX < a.rows[0].right(), "an album's columns run left to right" + at);
        check(!overlap(a.play, a.add) && !overlap(a.cover, a.play) && !overlap(a.line, a.play) && a.header.y > a.cover.bottom(), "its buttons sit under its name, above the songs" + at);
        check(a.rail.width == 0.0f || (!overlap(a.rail, a.list) && inside(a.notes, a.rail)), "its notes keep to the side" + at);
        check(!overlap(a.crumb, a.cover) && a.stage(0).right() <= a.mixX && inside(a.find(0), a.rows[0]), "the way back, the stage and Find have places of their own" + at);
    }
    const NUIRect page{0.0f, 0.0f, 1134.0f, 648.0f};
    check(L::shelf(page, 0.0f, 5, 0).covers[4].y == L::shelf(page, 0.0f, 5, 0).covers[0].y, "five covers fit across a laptop window, as drawn");
    check(L::shelf(page, 0.0f, 0, 0).empty.height > 0.0f, "with no albums there is a place that says so");
    const auto many = L::maker(page, 0.0f, 40, 40);
    check(many.order.size() == 40 && many.order.back().bottom() <= many.create.y && apart(many.order), "forty picked songs still fit above the buttons");
    const auto rows = L::album(page, 0.0f, 3).rows;
    check(L::gapAt(rows, rows[0].y) == 0 && L::gapAt(rows, rows[1].y + 2.0f) == 1 && L::gapAt(rows, rows[2].bottom() + 90.0f) == 3, "a dragged song lands in the nearest gap");
    std::cout << (g_failures ? "AuditionAlbumsLayoutTest FAILED\n" : "AuditionAlbumsLayoutTest passed\n");
    return g_failures ? 1 : 0;
}

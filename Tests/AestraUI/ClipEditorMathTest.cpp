// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// ClipEditorMathTest: the clip editor's pure arithmetic (zoom window, hero clicks to source frames, the playhead while
// the song plays, trim limits). No UI: these are the numbers the panel and its view stand on.

#include "ClipEditorMath.h"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>

using namespace Aestra::Audio;
namespace M = Aestra::Audio::ClipEditorMath;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << "  " << (ok ? "PASS " : "FAIL ") << what << "\n";
    if (!ok)
        ++g_failures;
}
bool near(double a, double b, double eps = 1e-6) {
    return std::fabs(a - b) <= eps;
}

// Four pieces of 1000 source frames, played in the order 2, 0 (reversed), 3, 1 at speed 1.
struct Fixture {
    AudioPieceList list;
    std::vector<AudioPieces::PlaySpan> spans;
    Fixture() {
        list.pieces.resize(4);
        for (uint64_t i = 0; i < 4; ++i) {
            list.pieces[i].start = i * 1000;
            list.pieces[i].length = 1000;
        }
        list.cuts = {1000, 2000, 3000};
        // Play order 2, 0r, 3, 1: spans are in play order, each 1000 output frames.
        const size_t order[4] = {2, 0, 3, 1};
        for (size_t k = 0; k < 4; ++k)
            spans.push_back({order[k], k * 1000, 1000});
        list.pieces[0].reversed = true;
    }
};
} // namespace

int main() {
    // --- zoom steps and the window --------------------------------------------------------------------------------
    std::cout << "zoom window\n";
    check(M::stepZoom(1, +1) == 2 && M::stepZoom(2, +1) == 4 && M::stepZoom(8, +1) == 16, "zoom steps up 1-2-4-8-16");
    check(M::stepZoom(16, +1) == 16 && M::stepZoom(1, -1) == 1, "zoom stops at both ends");
    check(M::stepZoom(4, -1) == 2, "zoom steps down");
    const uint64_t axis = 48000;
    {
        const auto w1 = M::windowFor(axis, 1, 12345.0);
        check(near(w1.start, 0.0) && near(w1.length, axis), "zoom 1 shows everything, whatever the view start");
        const auto w2 = M::windowFor(axis, 2, 30000.0);
        check(near(w2.length, 24000.0) && near(w2.start, 24000.0), "zoom 2 clamps the start so the window stays inside");
        const auto w8 = M::windowFor(axis, 8, -50.0);
        check(near(w8.start, 0.0) && near(w8.length, 6000.0), "zoom 8 clamps a negative start to 0");
    }
    for (int zoom : {1, 2, 8}) {
        const auto w = M::windowFor(axis, zoom, 5000.0);
        const float width = 800.0f;
        bool ok = true;
        for (double f : {w.start, w.start + w.length * 0.25, w.start + w.length * 0.9}) {
            const double x = M::frameToX(f, w, width);
            ok = ok && std::fabs(M::xToFrame(static_cast<float>(x), w, width, axis) - f) < 1.0;
        }
        check(ok, "frame -> x -> frame round trips at zoom " + std::to_string(zoom));
        check(near(M::frameToX(w.start, w, width), 0.0) && near(M::frameToX(w.start + w.length, w, width), width),
              "the window spans the full width at zoom " + std::to_string(zoom));
    }
    check(M::xToFrame(-30.0f, M::windowFor(axis, 2, 0.0), 800.0f, axis) == 0.0, "x left of the hero clamps to frame 0");
    check(M::xToFrame(5000.0f, M::windowFor(axis, 1, 0.0), 800.0f, axis) == static_cast<double>(axis),
          "x right of the hero clamps to the axis end");

    std::cout << "zoom around the mouse, scroll, follow\n";
    {
        // The frame under the mouse stays under it.
        const auto before = M::windowFor(axis, 2, 10000.0);
        const double frac = 0.25;
        const double anchor = before.start + frac * before.length;
        const double start4 = M::zoomedViewStart(10000.0, axis, 2, 4, frac);
        const auto after = M::windowFor(axis, 4, start4);
        check(near(after.start + frac * after.length, anchor, 1.0), "zoom keeps the frame under the mouse in place");
        check(near(M::zoomedViewStart(10000.0, axis, 2, 1, 0.5), 0.0), "zooming out to 1 resets the view start");
        check(near(M::scrolledViewStart(0.0, axis, 4, +1.0), 0.1 * (axis / 4.0)), "a wheel notch scrolls a tenth of the window");
        check(near(M::scrolledViewStart(0.0, axis, 4, -5.0), 0.0), "scrolling left stops at 0");
        check(near(M::scrolledViewStart(40000.0, axis, 4, +9.0), axis - axis / 4.0), "scrolling right stops at the end");
        // Following the playhead: kept inside, paged when it leaves, untouched at zoom 1 or with no playhead.
        check(near(M::followedViewStart(0.0, 3000, axis, 4), 0.0), "a playhead inside the window leaves the view alone");
        const double paged = M::followedViewStart(0.0, 20000, axis, 4);
        const auto wp = M::windowFor(axis, 4, paged);
        check(20000 >= wp.start && 20000 < wp.start + wp.length, "a playhead that left the window is paged back inside");
        check(near(M::followedViewStart(5000.0, -1, axis, 4), 5000.0), "no playhead leaves the view alone");
        check(near(M::followedViewStart(5000.0, 40000, axis, 1), 0.0), "at zoom 1 the view never moves");
    }

    std::cout << "overview box\n";
    {
        const auto w = M::windowFor(axis, 4, 12000.0);
        const auto box = M::overviewBox(w, axis, 400.0f);
        check(near(box.x, 100.0) && near(box.width, 100.0), "the box is where the window is, in the overview's width");
        check(near(M::viewStartFromOverviewDrag(100.0f + 50.0f, 50.0f, 400.0f, axis, 4), 12000.0, 1.0),
              "dragging the box by its grab point lands the window where the box is");
        check(near(M::viewStartFromOverviewDrag(-100.0f, 0.0f, 400.0f, axis, 4), 0.0), "dragging the box far left clamps to 0");
        check(near(M::viewStartFromOverviewDrag(900.0f, 0.0f, 400.0f, axis, 4), axis - axis / 4.0),
              "dragging the box far right clamps to the end");
    }

    // --- hero click -> source frame -----------------------------------------------------------------------------------
    std::cout << "output -> source across reordered / reversed pieces\n";
    {
        Fixture fx;
        uint64_t src = 0;
        check(M::outputToSource(fx.spans, fx.list, 500, 4000, src) && src == 2500, "first span plays piece 2: 500 in -> source 2500");
        check(M::outputToSource(fx.spans, fx.list, 1250, 4000, src) && src == 750,
              "second span is piece 0 reversed: 250 in -> source 750");
        check(M::outputToSource(fx.spans, fx.list, 1000, 4000, src) && src == 1000, "start of a reversed piece is its end");
        check(M::outputToSource(fx.spans, fx.list, 3999, 4000, src) && src >= 1000 && src <= 2000, "last span plays piece 1");
        check(!M::outputToSource(fx.spans, fx.list, 4000, 4000, src), "past every piece is not a hit");
        check(!M::outputToSource({}, fx.list, 10, 4000, src), "no spans is not a hit");
        // A piece played at half speed (span twice as long as the piece) still maps proportionally.
        AudioPieceList slow;
        slow.pieces.resize(1);
        slow.pieces[0].start = 0;
        slow.pieces[0].length = 1000;
        std::vector<AudioPieces::PlaySpan> slowSpans{{0, 0, 2000}};
        check(M::outputToSource(slowSpans, slow, 1000, 1000, src) && src == 500, "a stretched span maps proportionally");
    }
    std::cout << "boundaries and the cut under them\n";
    {
        Fixture fx;
        const auto w = M::windowFor(4000, 1, 0.0);
        check(M::boundaryNear(fx.spans, w, 800.0f, 200.0f + 2.0f, 5.0f) == 1, "a click within 5 px of a boundary finds it");
        check(M::boundaryNear(fx.spans, w, 800.0f, 100.0f, 5.0f) == -1, "a click mid-piece finds none");
        check(M::boundaryNear(fx.spans, w, 800.0f, 1.0f, 5.0f) == -1, "the clip's start edge is not a boundary");
        uint64_t cut = 0;
        // Boundary 1: piece 2 (forward) into piece 0 (reversed). Trailing edge of 2 is 3000, a cut.
        check(M::cutForBoundary(fx.list, fx.spans, 1, cut) && cut == 3000, "the cut under a forward piece's trailing edge");
        // Boundary 2: piece 0 reversed (trailing edge is its start, 0: not a cut) into piece 3 (leading edge 3000: a cut).
        check(M::cutForBoundary(fx.list, fx.spans, 2, cut) && cut == 3000,
              "falls back to the next piece's leading edge when the trailing one is no cut");
        AudioPieceList none;
        none.pieces = fx.list.pieces;
        check(!M::cutForBoundary(none, fx.spans, 1, cut), "a boundary with no cut under it reports none");
        // Windowed at zoom 4: boundaries outside the window are not hit.
        const auto zw = M::windowFor(4000, 4, 0.0); // 0..1000
        check(M::boundaryNear(fx.spans, zw, 800.0f, 799.0f, 5.0f) == 1, "the boundary at the window's edge is hit");
        check(M::boundaryNear(fx.spans, zw, 800.0f, 400.0f, 5.0f) == -1, "no boundary inside the window's middle");
    }

    // --- the song's position as a clip playhead -------------------------------------------------------------------------
    std::cout << "song seconds -> clip playhead\n";
    {
        const double rate = 48000.0;
        // The clip starts 2 s into the song, plays 4 s, and its source start is 0.5 s in (24000 frames).
        check(M::songToClipFrame(1.0, 2.0, 4.0, 0, rate) == -1, "before the clip: no playhead");
        check(M::songToClipFrame(6.0, 2.0, 4.0, 0, rate) == -1, "at the clip's end: no playhead");
        check(M::songToClipFrame(7.5, 2.0, 4.0, 0, rate) == -1, "after the clip: no playhead");
        check(M::songToClipFrame(2.0, 2.0, 4.0, 0, rate) == 0, "at the clip's start: frame 0");
        check(M::songToClipFrame(3.0, 2.0, 4.0, 0, rate) == 48000, "one second in: one second of frames");
        check(M::songToClipFrame(3.0, 2.0, 4.0, 24000, rate) == 72000, "the source start offsets the playhead on the axis");
        check(M::songToClipFrame(3.0, 2.0, 0.0, 0, rate) == -1, "a clip with no length has no playhead");
        check(M::songToClipFrame(3.0, 2.0, 4.0, 0, 0.0) == -1, "no sample rate, no playhead");
    }

    // --- trim ---------------------------------------------------------------------------------------------------------
    std::cout << "trim clamping\n";
    {
        const double minLen = 480.0;
        check(near(M::clampTrimStart(-50.0, 40000.0, minLen), 0.0), "the start never goes below 0");
        check(near(M::clampTrimStart(39900.0, 40000.0, minLen), 40000.0 - minLen), "the start stops short of the end");
        check(near(M::clampTrimStart(1000.0, 40000.0, minLen), 1000.0), "a start in range is kept");
        check(near(M::clampTrimEnd(100.0, 1000.0, 48000, minLen), 1000.0 + minLen), "the end stops short of the start");
        check(near(M::clampTrimEnd(60000.0, 1000.0, 48000, minLen), 48000.0), "the end stops at the source's length");
        check(near(M::clampTrimEnd(30000.0, 1000.0, 48000, minLen), 30000.0), "an end in range is kept");
        // Start and end handles together never cross, whichever is dragged.
        double s = M::clampTrimStart(47990.0, 48000.0, minLen);
        double e = M::clampTrimEnd(0.0, s, 48000, minLen);
        check(s < e && e <= 48000.0, "start < end <= source length after two extreme drags");
        check(near(M::framesToBeats(48000.0, 48000.0, 120.0), 2.0), "one second at 120 bpm is two beats");
        check(near(M::beatsToFrames(2.0, 48000.0, 120.0), 48000.0), "and two beats are one second of frames");
    }

    std::cout << (g_failures == 0 ? "ALL PASS\n" : "FAILURES\n");
    return g_failures == 0 ? 0 : 1;
}

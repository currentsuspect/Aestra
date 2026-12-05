// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The ruler's chord names follow the zoom like the grid (owner, 5 Dec 2026): every chord up close, the backbone far out.
// Also pins the canvas bed both editors share: lifted off a dark outer bed, untouched on a light one.

#include "Core/NUICanvasBed.h"
#include "Widgets/NUIPianoRollWidgets.h"
#include "Widgets/PianoRollChordLabels.h"

#include <iostream>
#include <string>
#include <vector>

using namespace AestraUI;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "  ok   " : "  FAIL ") << what << "\n";
    if (!ok) ++failures;
}
PianoRollChord chord(double s, double e, const std::string& name, int root) {
    PianoRollChord c;
    c.startBeat = s;
    c.endBeat = e;
    c.name = name;
    c.roman = "I";
    c.root = root;
    return c;
}
std::string names(const std::vector<PianoRollChord>& chords, const std::vector<ChordLabels::Label>& ls) {
    std::string s;
    for (const auto& l : ls) s += (s.empty() ? "" : " ") + chords[l.chord].name;
    return s;
}
} // namespace

int main() {
    // Four bars of 4/4: C for a bar and a half, a passing G for two beats, Am for two bars.
    const std::vector<PianoRollChord> prog = {chord(0, 6, "C", 0), chord(6, 8, "G", 7), chord(8, 16, "Am", 9)};

    // Up close (60 px a beat = 240 px a bar): every chord, the passing one too, with numerals.
    const auto close = ChordLabels::labels(prog, 60.0f, 4);
    check(names(prog, close) == "C G Am", "zoomed in names every chord, the passing G too: " + names(prog, close));
    check(!close.empty() && close.front().numeral, "zoomed in shows the numerals");

    // Middle (20 px a beat = 80 px a bar): names lose their numerals and the two-beat passing G (40 px) folds away.
    const auto mid = ChordLabels::labels(prog, 20.0f, 4);
    check(names(prog, mid) == "C Am", "a passing chord without room for a name folds away: " + names(prog, mid));
    check(!mid.empty() && !mid.front().numeral, "below the detail zoom the numerals go");
    check(mid.size() == 2 && mid[0].endBeat == 8.0, "a name lights up to the next name, over the hidden passing chord");

    // Far out (10 px a beat): the backbone in order, the first chord kept, the passing chords gone, a chord that comes
    // straight back after a passing one named once.
    const std::vector<PianoRollChord> song = {chord(0, 6, "Dm", 2),   chord(6, 8, "E", 4),    chord(8, 16, "Bb", 10),
                                              chord(16, 22, "F", 5),  chord(22, 24, "A", 9),  chord(24, 32, "C", 0),
                                              chord(32, 38, "C", 0),  chord(38, 40, "G", 7),  chord(40, 48, "C", 0)};
    const auto far = ChordLabels::labels(song, 10.0f, 4);
    check(names(song, far) == "Dm Bb F C", "zoomed out shows the backbone in order: " + names(song, far));
    check(!far.empty() && far.back().endBeat == 48.0, "C, a passing G, then C again is one run");
    for (size_t i = 1; i < far.size(); ++i)
        check(far[i].startBeat >= far[i - 1].endBeat, "far-out names never overlap their neighbours");

    // No chords detected: nothing named.
    check(ChordLabels::labels({chord(0, 4, "?", -1)}, 10.0f, 4).empty(), "an unknown chord is never named");

    // The canvas bed: a dark theme's canvas sits between the outer bed and the panel; a light one keeps its bed.
    const auto outer = NUIColor::fromHex(0x050504), panel = NUIColor::fromHex(0x1a1816);
    const auto dark = canvasBed(outer, panel);
    check(dark.r > outer.r && dark.r < panel.r, "dark canvas is lifted off the outer bed, a step below the panel");
    const auto lightBed = NUIColor::fromHex(0xf2f0eb);
    const auto light = canvasBed(lightBed, NUIColor::fromHex(0xede9e1));
    check(light.r == lightBed.r && light.g == lightBed.g && light.b == lightBed.b, "light canvas keeps its own bed");

    std::cout << (failures ? "FAILED " : "PASSED ") << failures << " failure(s)\n";
    return failures ? 1 : 0;
}

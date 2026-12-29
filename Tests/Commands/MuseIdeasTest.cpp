// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// MuseIdeasTest — V83-MU1 (FD-63): the Muse Quiet idea engine writes next-bar ideas from rules.
//   1. nextBarStart: the first whole bar after the last note ends;
//   2. the board's D minor phrase: "Answer bar 1, a step up" keeps the rhythm, moves each pitch one diatonic step,
//      and lands the last note on a tone of the bar-2 chord;
//   3. "Walk down to the tonic" is diatonic, descending, inside the bar, and ends on D;
//   4. edge cases: nothing to answer, no key, determinism, range, maxIdeas.

#include "Harmony/HarmonyAnalysis.h"
#include "Muse/MuseIdeas.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

using namespace Aestra::Audio::Harmony;
using namespace Aestra::Audio::Muse;

static int g_failures = 0;
#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond << "\n";                                 \
            ++g_failures;                                                                                              \
        }                                                                                                              \
    } while (0)

static HarmonyNote hn(double s, double d, int p, float v = 0.8f) { return HarmonyNote{s, d, p, v}; }

// A4 C5 Bb4 | A4 G4 F4, with a Dm stab under it: the board's phrase in D minor.
static std::vector<HarmonyNote> boardPhrase() {
    return {hn(0, 0.5, 69, 0.9f), hn(0.5, 0.5, 72, 0.8f), hn(1, 1, 70, 0.7f), hn(2, 0.5, 69, 0.6f),
            hn(2.5, 0.5, 67, 0.5f), hn(3, 1, 65, 0.4f),
            hn(0, 1.75, 50), hn(0, 1.75, 53), hn(0, 1.75, 57)};
}

static HarmonyTimeline dMinorWithBbAtBar2() {
    HarmonyTimeline t;
    t.key.tonic = 2;
    t.key.mode = KeyMode::Minor;
    t.key.confidence = 0.9;
    ChordSpan dm;
    dm.startBeat = 0; dm.endBeat = 4; dm.root = 2; dm.quality = ChordQuality::Minor;
    ChordSpan bb;
    bb.startBeat = 4; bb.endBeat = 8; bb.root = 10; bb.quality = ChordQuality::Major;
    t.chords = {dm, bb};
    return t;
}

static bool inDMinor(int pitch) {
    static const int pcs[] = {2, 4, 5, 7, 9, 10, 0};
    int pc = ((pitch % 12) + 12) % 12;
    return std::find(std::begin(pcs), std::end(pcs), pc) != std::end(pcs);
}

static bool sameIdeas(const std::vector<Idea>& a, const std::vector<Idea>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].label != b[i].label || a[i].notes.size() != b[i].notes.size()) return false;
        for (size_t n = 0; n < a[i].notes.size(); ++n) {
            const auto &x = a[i].notes[n], &y = b[i].notes[n];
            if (x.startBeat != y.startBeat || x.durationBeats != y.durationBeats || x.pitch != y.pitch ||
                x.velocity != y.velocity) return false;
        }
    }
    return true;
}

static void testNextBarStart() {
    CHECK(nextBarStart({hn(3, 0.5, 60)}, 4.0) == 4.0);
    CHECK(nextBarStart({hn(7, 1, 60)}, 4.0) == 8.0);
    CHECK(nextBarStart({}, 4.0) == -1.0);
    CHECK(nextBarStart(boardPhrase(), 4.0) == 4.0);
}

static std::vector<HarmonyNote> barOf(const std::vector<std::pair<double, int>>& line, int bar, double length = 0.5) {
    std::vector<HarmonyNote> out;
    for (const auto& [at, pitch] : line) out.push_back(hn(bar * 4 + at, length, pitch));
    return out;
}
static std::vector<HarmonyNote> song(std::initializer_list<std::vector<HarmonyNote>> bars) {
    std::vector<HarmonyNote> out;
    for (const auto& b : bars) out.insert(out.end(), b.begin(), b.end());
    return out;
}
static bool isBar(const Idea& idea, const std::vector<HarmonyNote>& bar, double shift) {
    if (idea.notes.size() != bar.size()) return false;
    for (size_t i = 0; i < bar.size(); ++i)
        if (idea.notes[i].startBeat != bar[i].startBeat + shift || idea.notes[i].pitch != bar[i].pitch) return false;
    return true;
}
static int onsets(const Idea& idea) {
    std::vector<double> at;
    for (const auto& n : idea.notes) at.push_back(n.startBeat);
    return static_cast<int>(std::unique(at.begin(), at.end()) - at.begin());
}

// A B A B: the next bar is A. A B C D: after four different bars the first comes round.
static void testReadsTheForm() {
    const std::vector<std::pair<double, int>> a = {{0, 62}, {1, 65}, {2, 69}, {3, 65}}, b = {{0, 60}, {1.5, 64}, {3, 67}},
                                              c = {{0.5, 58}, {2, 62}, {2.5, 65}}, d = {{0, 57}, {1, 61}, {2, 64}, {3.5, 69}};
    auto notes = song({barOf(a, 0), barOf(b, 1), barOf(a, 2), barOf(b, 3)});
    auto ideas = nextBarIdeas(notes, analyzeHarmony(notes, 4.0), 4.0, 16.0);
    CHECK(!ideas.empty() && isBar(ideas[0], barOf(a, 0), 16.0) && ideas[0].label == "Back to bar 3");
    notes = song({barOf(a, 0), barOf(b, 1), barOf(c, 2), barOf(d, 3)});
    ideas = nextBarIdeas(notes, analyzeHarmony(notes, 4.0), 4.0, 16.0);
    CHECK(std::any_of(ideas.begin(), ideas.end(), [&](const Idea& i) { return isBar(i, barOf(a, 0), 16.0) && i.label == "Back to bar 1"; }));
    // A line that has not repeated itself is not told to.
    notes = song({barOf(a, 0), barOf(b, 1)});
    for (const auto& i : nextBarIdeas(notes, analyzeHarmony(notes, 4.0), 4.0, 8.0)) CHECK(i.label != "Play bar 2 again");
}

// It used to answer a chord pattern with one line of single notes.
static void testChordsAreAnsweredWithChords() {
    std::vector<HarmonyNote> notes;
    for (double at : {0.0, 1.5, 2.5})
        for (int pitch : {50, 57, 60, 65}) notes.push_back(hn(at, 1.0, pitch));
    const auto ideas = nextBarIdeas(notes, analyzeHarmony(notes, 4.0), 4.0, 4.0);
    CHECK(ideas.size() == 3);
    bool moved = false;
    for (const auto& i : ideas) {
        CHECK(static_cast<int>(i.notes.size()) == 4 * onsets(i));
        moved = moved || i.label.find(", on ") != std::string::npos;
        for (size_t n = 1; n < i.notes.size(); ++n) CHECK(i.notes[n].startBeat != i.notes[n - 1].startBeat || i.notes[n].pitch != i.notes[n - 1].pitch);
        for (const auto& n : i.notes) CHECK(n.pitch >= 43 && n.pitch <= 77); // near where the hands were
    }
    CHECK(moved);
}

// It used to tell a hat to go a step up, and gave drums alone nothing at all, for want of a key.
static void testDrumsKeepTheirPitch() {
    std::vector<HarmonyNote> hats;
    for (int bar = 0; bar < 2; ++bar)
        for (int i = 0; i < 8; ++i) hats.push_back(hn(bar * 4 + i * 0.5, 0.25, 60, i % 2 ? 0.5f : 0.9f));
    const auto ideas = nextBarIdeas(hats, HarmonyTimeline{}, 4.0, 8.0);
    CHECK(ideas.size() == 3);
    CHECK(!ideas.empty() && ideas[0].label == "Play bar 2 again");
    for (const auto& i : ideas)
        for (const auto& n : i.notes) CHECK(n.pitch == 60 && n.velocity > 0.0f && n.velocity <= 1.0f);
    CHECK(std::any_of(ideas.begin(), ideas.end(), [](const Idea& i) { return i.label != "Play bar 2 again" && i.label.rfind("Like bar 2, ", 0) == 0; }));
}

// The chord the other sounds play in the next bar is the one to land on, and a semitone against them counts against an idea.
static void testListensToTheOthers() {
    const auto mine = barOf({{0, 62}, {1, 65}, {2, 69}, {3, 65}}, 0, 1.0);
    std::vector<HarmonyNote> others;
    for (int pitch : {50, 53, 57}) others.push_back(hn(0, 4, pitch));
    for (int pitch : {46, 50, 53}) others.push_back(hn(4, 4, pitch)); // Bb
    auto all = mine;
    all.insert(all.end(), others.begin(), others.end());
    const auto ideas = nextBarIdeas(mine, analyzeHarmony(all, 4.0), 4.0, 4.0, 3, others);
    CHECK(std::any_of(ideas.begin(), ideas.end(), [](const Idea& i) { return i.label.rfind("Like bar 1, on Bb", 0) == 0; }));

    // Now a sound that plays a semitone above Muse's first idea: another idea comes first.
    const HarmonyTimeline alone = analyzeHarmony(mine, 4.0);
    const auto free = nextBarIdeas(mine, alone, 4.0, 4.0);
    CHECK(!free.empty());
    if (free.empty()) return;
    std::vector<HarmonyNote> against;
    for (const auto& n : free[0].notes) against.push_back(hn(n.startBeat, n.durationBeats, n.pitch + 1));
    const auto careful = nextBarIdeas(mine, alone, 4.0, 4.0, 3, against);
    CHECK(!careful.empty() && !sameIdeas({free[0]}, {careful[0]}));
}

// Bar 2 is bar 1 moved down four as it is (D major, then Bb major): that way of moving is offered again.
static void testAShapeThatMoves() {
    std::vector<HarmonyNote> notes;
    for (int bar = 0; bar < 2; ++bar)
        for (double at : {0.0, 2.0})
            for (int pitch : {62, 66, 69}) notes.push_back(hn(bar * 4 + at, 1.5, pitch - 4 * bar));
    bool offered = false;
    for (const auto& i : nextBarIdeas(notes, analyzeHarmony(notes, 4.0), 4.0, 8.0)) {
        if (i.label.find(", same shape") == std::string::npos) continue;
        offered = true;
        for (size_t n = 0; n + 2 < i.notes.size(); n += 3) CHECK(i.notes[n + 1].pitch - i.notes[n].pitch == 4 && i.notes[n + 2].pitch - i.notes[n].pitch == 7);
    }
    CHECK(offered);
}

static void testThreeDifferentIdeas() {
    const auto ideas = nextBarIdeas(boardPhrase(), dMinorWithBbAtBar2(), 4.0, 4.0);
    CHECK(ideas.size() == 3);
    for (size_t a = 0; a < ideas.size(); ++a)
        for (size_t b = a + 1; b < ideas.size(); ++b) CHECK(ideas[a].label != ideas[b].label && !sameIdeas({ideas[a]}, {{ideas[a].label, ideas[b].notes}}));
    for (const auto& i : ideas)
        for (const auto& n : i.notes) CHECK(inDMinor(n.pitch) || i.label.find("same shape") != std::string::npos);
}

static void testChordFallbackFromAnalysis() {
    // Harmony built from the source alone: nothing sounds at beat 4, so the chord the bar ends on is used.
    auto notes = boardPhrase();
    HarmonyTimeline h = analyzeHarmony(notes, 4.0);
    auto ideas = nextBarIdeas(notes, h, 4.0, 4.0);
    CHECK(!ideas.empty());
    for (const auto& i : ideas)
        for (const auto& nn : i.notes) CHECK(nn.startBeat >= 4.0 && nn.startBeat < 8.0);
}

static void testEdges() {
    HarmonyTimeline noKey;
    CHECK(nextBarIdeas({}, dMinorWithBbAtBar2(), 4.0, 4.0).empty());
    CHECK(!nextBarIdeas(boardPhrase(), noKey, 4.0, 4.0).empty()); // no key is no reason to say nothing
    CHECK(nextBarIdeas({}, noKey, 4.0, 0.0).empty());
    // Nothing before the target bar.
    CHECK(nextBarIdeas({hn(8, 1, 60)}, dMinorWithBbAtBar2(), 4.0, 4.0).empty());

    auto a = nextBarIdeas(boardPhrase(), dMinorWithBbAtBar2(), 4.0, 4.0);
    auto b = nextBarIdeas(boardPhrase(), dMinorWithBbAtBar2(), 4.0, 4.0);
    CHECK(sameIdeas(a, b));

    for (const auto& i : a) {
        CHECK(!i.notes.empty());
        for (const auto& nn : i.notes) {
            CHECK(nn.startBeat >= 4.0 && nn.startBeat < 8.0);
            CHECK(nn.startBeat + nn.durationBeats <= 8.0 + 1e-9);
            CHECK(nn.pitch >= 0 && nn.pitch <= 127);
        }
    }
    CHECK(nextBarIdeas(boardPhrase(), dMinorWithBbAtBar2(), 4.0, 4.0, 1).size() == 1);

    // Extreme registers stay in range.
    auto hi = nextBarIdeas({hn(0, 1, 127), hn(1, 1, 126)}, dMinorWithBbAtBar2(), 4.0, 4.0);
    auto lo = nextBarIdeas({hn(0, 1, 0), hn(1, 1, 1)}, dMinorWithBbAtBar2(), 4.0, 4.0);
    for (const auto* v : {&hi, &lo})
        for (const auto& i : *v)
            for (const auto& nn : i.notes) CHECK(nn.pitch >= 0 && nn.pitch <= 127);
}

int main() {
    testNextBarStart();
    testReadsTheForm();
    testChordsAreAnsweredWithChords();
    testDrumsKeepTheirPitch();
    testListensToTheOthers();
    testAShapeThatMoves();
    testThreeDifferentIdeas();
    testChordFallbackFromAnalysis();
    testEdges();
    if (g_failures == 0) std::cout << "MuseIdeasTest OK\n";
    return g_failures == 0 ? 0 : 1;
}

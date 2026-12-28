// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// HarmonyChordNamesTest: the chord namer knows power chords, ninths, elevenths, thirteenths and minor-major sevenths,
// and still calls a plain chord plain when only a melody passes over it.

#include "Harmony/HarmonyAnalysis.h"

#include <iostream>
#include <string>
#include <vector>

using namespace Aestra::Audio::Harmony;

namespace {
int g_failures = 0;
void check(bool cond, const std::string& what) {
    if (!cond) {
        std::cout << "FAIL: " << what << "\n";
        ++g_failures;
    }
}

using Notes = std::vector<HarmonyNote>;
void add(Notes& n, double start, double dur, const std::vector<int>& pitches, float vel = 0.8f) {
    for (int p : pitches)
        n.push_back({start, dur, p, vel});
}
std::string names(const Notes& n) {
    std::string out;
    for (const auto& c : analyzeHarmony(n, 4.0).chords)
        out += (out.empty() ? "" : " ") + c.name;
    return out;
}

struct Voicing {
    const char* suffix;
    std::vector<int> above; // semitones above the root, which is also the bass
};
const std::vector<Voicing> kVoicings = {
    {"", {12, 16, 19}},          {"m", {12, 15, 19}},           {"7", {12, 16, 19, 22}},
    {"maj7", {12, 16, 19, 23}},  {"m7", {12, 15, 19, 22}},      {"add9", {12, 14, 16, 19}},
    {"5", {7, 12}},              {"madd9", {12, 14, 15, 19}},   {"m(maj7)", {12, 15, 19, 23}},
    {"9", {16, 19, 22, 26}},     {"9", {16, 22, 26}},           {"maj9", {16, 19, 23, 26}},
    {"m9", {15, 19, 22, 26}},    {"7b9", {16, 19, 22, 25}},     {"7#9", {16, 19, 22, 27}},
    {"7sus4", {17, 19, 22}},     {"11", {19, 22, 26, 29}},      {"11", {22, 26, 29}},
    {"m11", {15, 19, 22, 26, 29}}, {"m11", {15, 19, 22, 29}},   {"13", {16, 19, 22, 26, 33}},
    {"13", {16, 22, 33}},        {"maj13", {16, 19, 23, 26, 33}}, {"m13", {15, 19, 22, 26, 33}},
};
} // namespace

int main() {
    // Every shape, on every root: held for a bar, and as a stab that stops before the bar does.
    for (const Voicing& v : kVoicings) {
        for (int root = 0; root < 12; ++root) {
            for (const double length : {4.0, 1.75}) {
                Notes n;
                add(n, 0, length, {36 + root});
                for (int i : v.above)
                    add(n, 0, length, {36 + root + i});
                const HarmonyTimeline t = analyzeHarmony(n, 4.0);
                const std::string want = chordName(root, ChordQuality::Major, -1, keyUsesFlats(t.key)) + v.suffix;
                check(names(n) == want, want + " over " + std::to_string(length) + " beats reads " + names(n));
            }
        }
    }

    // Held longer than a bar, the name does not fall back once the strike is past.
    {
        Notes n;
        add(n, 0, 12, {45, 60, 64, 67, 71});
        check(names(n) == "Am9", "Am9 held for three bars stays Am9 (" + names(n) + ")");
    }
    {
        Notes n;
        add(n, 0, 4, {38, 53, 57, 60, 64});
        add(n, 4, 4, {43, 53, 59, 64, 69});
        add(n, 8, 4, {36, 52, 55, 59, 62});
        check(names(n) == "Dm9 G13 Cmaj9", "a ii-V-I in ninths and thirteenths (" + names(n) + ")");
    }
    // Power chords change as freely as full chords do.
    {
        Notes n;
        const int roots[4] = {40, 43, 45, 38};
        for (int bar = 0; bar < 4; ++bar)
            for (int eighth = 0; eighth < 8; ++eighth)
                add(n, bar * 4 + eighth * 0.5, 0.4, {roots[bar], roots[bar] + 7, roots[bar] + 12});
        check(names(n) == "E5 G5 A5 D5", "a chugged riff reads E5 G5 A5 D5 (" + names(n) + ")");
    }

    // A melody does not dress up the chord under it: sevenths, ninths and sixths in passing.
    {
        Notes n;
        add(n, 0, 4, {48, 52, 55});
        const int line[8] = {74, 71, 69, 71, 74, 76, 74, 71};
        for (int i = 0; i < 8; ++i)
            add(n, i * 0.5, 0.5, {line[i]}, 0.7f);
        check(names(n) == "C", "C under a D-B-A line is C (" + names(n) + ")");
    }
    {
        Notes n;
        add(n, 0, 4, {48, 60, 64, 67});
        add(n, 4, 2, {48, 55}); // the third drops out for half a bar
        add(n, 6, 2, {48, 60, 64, 67});
        check(names(n) == "C", "a C that loses its third for two beats is still C (" + names(n) + ")");
    }
    {
        Notes n;
        add(n, 0, 1, {48}); // a bass note and a tune, never a fifth held together
        add(n, 1, 0.5, {67});
        add(n, 1.5, 0.5, {69});
        add(n, 2, 1, {48});
        add(n, 3, 1, {76});
        const std::string got = names(n);
        check(got.find('5') == std::string::npos, "a bass line with a tune is not a power chord (" + got + ")");
    }

    // Two chords inside one window do not lend each other their colours.
    {
        Notes n;
        add(n, 0, 0.7, {48, 64, 67, 70});
        add(n, 1, 0.7, {48, 62, 64, 67});
        const std::string got = names(n);
        check(got.find('9') == std::string::npos || got.find("add9") != std::string::npos,
              "C7 then Cadd9 is not a C9 nobody played (" + got + ")");
    }
    // An octave does not make a note last twice as long.
    {
        Notes n;
        add(n, 0, 0.75, {48, 60});
        add(n, 1, 0.75, {55, 67});
        const std::string got = names(n);
        check(got.find('5') == std::string::npos, "C octaves then G octaves are not a power chord (" + got + ")");
    }

    // The names a producer types are the names we print.
    for (const Voicing& v : kVoicings) {
        int root = -1, bass = -1;
        ChordQuality q = ChordQuality::Major;
        const bool ok = parseChordName(std::string("Eb") + v.suffix, root, q, bass);
        check(ok && root == 3 && chordName(root, q, bass, true) == std::string("Eb") + v.suffix,
              std::string("Eb") + v.suffix + " is read and printed the same");
    }
    {
        int root = -1, bass = -1;
        ChordQuality q = ChordQuality::Major;
        check(parseChordName("C9sus4", root, q, bass) && chordName(root, q, bass, false) == "C11", "C9sus4 is C11");
        check(parseChordName("AmM7", root, q, bass) && chordName(root, q, bass, false) == "Am(maj7)", "AmM7 is read");
        check(parseChordName("G13/B", root, q, bass) && bass == 11, "G13/B is read");
        const Key dMinor{2, KeyMode::Minor, 1.0};
        check(parseChordName("Dm9", root, q, bass) && romanNumeral(dMinor, root, q) == "i9", "Dm9 in D minor is i9");
        check(parseChordName("C13", root, q, bass) && romanNumeral(dMinor, root, q) == "VII13", "C13 is VII13");
    }

    std::cout << (g_failures == 0 ? "ALL PASS\n" : std::to_string(g_failures) + " FAILURES\n");
    return g_failures == 0 ? 0 : 1;
}

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// What the Patterns list makes of a project's patterns (PatternIdeas.h): ideas, versions, copies and pieces.
#include "PatternIdeas.h"

#include <iostream>

using namespace Aestra::Audio;
using namespace Aestra::Audio::PatternIdeas;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (ok) return;
    std::cerr << "  FAIL: " << what << "\n";
    ++failures;
}
MidiNote note(double start, int pitch) {
    MidiNote n;
    n.startBeat = start;
    n.pitch = pitch;
    n.durationBeats = 0.5;
    n.velocity = 0.8f;
    n.unitId = 1;
    return n;
}
Fact fact(uint64_t id, const std::string& name, double length, std::vector<MidiNote> notes, std::vector<double> plays = {}, uint64_t parent = 0) {
    Fact f;
    f.id = id, f.name = name, f.lengthBeats = length, f.notes = std::move(notes), f.plays = std::move(plays), f.parent = parent;
    return f;
}
const std::vector<MidiNote> kRiff{note(0, 60), note(4, 62), note(8, 64), note(12, 65)};

void grouping() {
    auto found = ideas({fact(1, "Chords", 16, kRiff, {0, 16}), fact(2, "Chords", 16, {note(0, 50)}, {32}), fact(3, "Bass", 16, {note(0, 40)}, {0}),
                        fact(4, "Kick Pattern", 8, {})}, 4);
    check(found.size() == 2, "one row for each idea, the empty one left out");
    check(found.size() == 2 && found[0].name == "Chords" && found[0].patterns() == 2 && found[0].plays() == 3, "the most used idea comes first, with its counts");

    check(ideas({fact(4, "Kick Pattern", 8, {})}, 4, {4}).size() == 1, "an empty pattern shows while the person is on it");
    check(ideas({fact(4, "Kick Pattern", 8, {}, {0})}, 4).size() == 1, "and when the song plays it");

    found = ideas({fact(1, "Drums", 16, kRiff), fact(2, "Drums + fill", 16, {note(0, 50)}), fact(3, "Drums, sparse", 16, {note(1, 50)}),
                   fact(5, "Drums 2", 16, {note(2, 50)}), fact(6, "Lead 1", 4, {note(0, 1)}), fact(7, "Lead 2", 4, {note(0, 2)})}, 4);
    check(found.size() == 3 && found[0].versions.size() == 4, "a fill, a sparse one and a second belong to the name they add to, when it exists");

    found = ideas({fact(1, "Drums", 16, kRiff), fact(2, "Night groove", 16, {note(0, 50)}, {}, 1)}, 4);
    check(found.size() == 1 && found[0].name == "Drums", "a copy that got a new name stays with what it was copied from");
    check(ideas({fact(1, "New Pattern", 8, kRiff), fact(2, "New Pattern", 8, {note(0, 50)})}, 4).size() == 2, "a name the app gave does not make two patterns one idea");
    check(ideas({fact(2, "A", 8, kRiff, {}, 2), fact(3, "B", 8, kRiff, {}, 99)}, 4).size() == 2, "a parent that is itself or gone does no harm");
}

void versions() {
    auto more = kRiff;
    more.push_back(note(14, 67));
    auto louder = kRiff;
    louder[0].velocity = 0.3f;
    auto found = ideas({fact(1, "Chords", 16, kRiff, {16, 0}), fact(2, "Chords", 16, kRiff, {48}), fact(3, "Chords", 16, more), fact(4, "Chords", 16, louder),
                        fact(9, "Chords", 1, {note(0, 62)}, {60})}, 4);
    if (found.size() != 1) return check(false, "all one idea");
    const auto& v = found[0].versions;
    check(v.size() == 3 && v[0].ids == std::vector<uint64_t>({1, 2}), "patterns that sound the same are one version with a copy");
    check(v.size() == 3 && v[0].plays == std::vector<double>({0, 16, 48}), "and it plays wherever either of them does");
    check(v.size() == 3 && v[0].changed == "First, 4 notes" && v[1].changed == "1 note added since 1" && v[2].changed == "Same notes, played differently", "each says what changed");
    check(found[0].pieces.size() == 1 && found[0].pieces[0].ids.front() == 9 && found[0].pieces[0].number == 0, "a stretch of a longer one is a piece, not a version");
    check(found[0].patterns() == 5, "nothing goes missing from the count");

    found = ideas({fact(1, "Lead", 4, {note(0, 60)}), fact(2, "Lead", 16, kRiff)}, 4);
    check(found[0].versions.size() == 2 && found[0].pieces.empty(), "a short first idea that grew longer is no left-over piece");

    auto straight = fact(1, "Hats", 16, kRiff), swung = fact(2, "Hats", 16, kRiff), same = fact(3, "Hats", 16, kRiff);
    swung.soundSwing[1] = 1.0f;   // the sound of the notes
    same.soundSwing[9] = 1.0f;    // one that plays nothing here
    found = ideas({straight, swung, same}, 4);
    check(found[0].versions.size() == 2 && found[0].versions[0].ids == std::vector<uint64_t>({1, 3}), "a sound with a swing of its own makes another version");

    auto held = kRiff;
    held[1].durationBeats = 3.0; // 4 to 7
    found = ideas({fact(1, "Pad", 16, held), fact(2, "Pad", 10, {note(0, 62), note(2, 64), note(6, 65)}), fact(3, "Pad", 0.5, {}, {60}),
                   fact(4, "Pad", 10, {note(0, 62), note(2, 64), note(5, 65)})}, 4);
    check(found[0].pieces.size() == 2, "a cut through a held note, and one that left nothing, are pieces too");
    check(found[0].versions.size() == 2 && found[0].versions[1].ids.front() == 4, "but notes that moved make it a version");

    auto third = more;
    third.push_back(note(15, 69));
    found = ideas({fact(1, "Lead", 16, kRiff), fact(2, "Lead", 16, more, {}, 1), fact(3, "Lead", 16, third, {}, 2)}, 4);
    check(found[0].versions[2].changed == "1 note added since 2", "it is compared with the one it was copied from");
}

void filters() {
    const auto all = ideas({fact(1, "Chords", 16, kRiff, {0}), fact(2, "Chords", 16, {note(0, 50)}), fact(3, "Bass", 16, {note(0, 40)}, {0}),
                            fact(4, "Bass", 16, {note(0, 40)})}, 4);
    const auto unused = filtered(all, Filter::NotUsed);
    check(unused.size() == 1 && unused[0].versions.size() == 1 && unused[0].versions[0].number == 2, "Not used shows only the unused version, with its own number");
    check(filtered(all, Filter::InTheSong).size() == 2, "In the song shows what plays");
    const auto copies = filtered(all, Filter::Copies);
    check(copies.size() == 1 && copies[0].name == "Bass", "Copies shows what is there twice");
}

void words() {
    check(lengthText(16, 4) == "4 bars" && lengthText(4, 4) == "1 bar" && lengthText(1.75, 4) == "1.75 beats" && lengthText(1, 4) == "1 beat", "lengths read as bars, or beats");
    check(lengthText(6, 3) == "2 bars" && lengthText(40, 4) == "10 bars", "in the song's own bars");
    check(whereText({}, 4) == "Not in the song" && whereText({0}, 4) == "Bar 1", "where it plays");
    check(whereText({0, 16, 32, 48, 48}, 4) == "Bars 1, 5, 9 and 1 more", "each bar once, and how many more");
}

void otherVersionsOfAnIdea() {
    const auto pattern = [](uint64_t id, const char* name, uint64_t from = 0) {
        auto p = std::make_shared<PatternSource>();
        p->id = PatternID(id);
        p->name = name;
        p->type = PatternSource::Type::Midi;
        p->payload = MidiPayload{};
        p->copiedFrom = PatternID(from);
        return p;
    };
    const std::vector<std::shared_ptr<PatternSource>> all{pattern(1, "Drums"), pattern(2, "Break", 1), pattern(3, "Drums + fill"), pattern(4, "Pattern"), pattern(5, "Pattern"), pattern(6, "Loud", 2)};
    const auto of = [&](uint64_t id) {
        auto out = otherVersions(all, PatternID(id));
        std::sort(out.begin(), out.end());
        return out;
    };
    check(of(1) == std::vector<uint64_t>({2, 3, 6}), "copies, copies of copies, and the same name");
    check(of(6) == std::vector<uint64_t>({1, 2, 3}), "a copy finds what it came from, and the versions that go by its name");
    check(of(4).empty(), "two patterns nobody named are two ideas");
}
} // namespace

int main() {
    grouping();
    versions();
    filters();
    words();
    otherVersionsOfAnIdea();
    std::cout << (failures ? "[FAIL]" : "[PASS]") << " PatternIdeasTest\n";
    return failures ? 1 : 0;
}

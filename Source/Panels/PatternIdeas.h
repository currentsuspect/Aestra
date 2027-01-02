// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// What the Patterns list shows (owner, 29 Dec 2026: "who will understand what is happening here?"): one row for each
// idea, and inside it the versions, how many copies each has, and the short pieces cutting clips left behind. Pure
// rules, free of the renderer and of the project, so PatternIdeasTest runs headless.
#pragma once

#include "PatternSource.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <map>
#include <memory>
#include <numeric>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace Aestra {
namespace Audio {
namespace PatternIdeas {

/// One pattern of the project, as the list needs it.
struct Fact {
    uint64_t id = 0;
    uint64_t parent = 0; ///< the pattern it was copied from, 0 when not known (songs from before this was kept)
    std::string name;
    double lengthBeats = 0.0;
    float swing = 0.0f;
    std::map<uint64_t, float> soundSwing; ///< the sounds with a swing of their own
    std::vector<MidiNote> notes;
    std::vector<double> plays; ///< where the song plays it: the start beat of each of its clips
};

/// The swing a sound plays with (PatternSource::swingForUnit).
inline float swingOf(const Fact& f, uint64_t unit) {
    const auto own = f.soundSwing.find(unit);
    return own != f.soundSwing.end() ? own->second : f.swing;
}

/// Patterns that sound exactly the same: the first one made, then its copies.
struct Version {
    std::vector<uint64_t> ids;
    int number = 0; ///< 1 is the first one made; 0 for a short piece
    double lengthBeats = 0.0;
    size_t notes = 0;
    std::string changed; ///< "First, 72 notes", "3 notes added since 1"
    std::vector<double> plays;
};

struct Idea {
    uint64_t key = 0; ///< the first pattern made: names the idea while the list changes around it
    std::string name;
    std::vector<Version> versions;
    std::vector<Version> pieces; ///< stretches of a longer version, made after it: what cutting a clip leaves

    size_t patterns() const { return count([](const Version& v) { return v.ids.size(); }); }
    size_t plays() const { return count([](const Version& v) { return v.plays.size(); }); }
    const Version& shown() const { return versions.empty() ? pieces.front() : versions.front(); }

private:
    template <typename Fn> size_t count(Fn&& of) const {
        size_t sum = 0;
        for (const auto* list : {&versions, &pieces})
            for (const auto& v : *list) sum += of(v);
        return sum;
    }
};

enum class Filter { All, InTheSong, NotUsed, Copies };

inline std::string lower(std::string text) {
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

/// The name an idea goes by when nothing says what a pattern was copied from: "Garage drums + fill", "Bell hook, sparse"
/// and "Chords 2" belong to "Garage drums", "Bell hook" and "Chords", if patterns with those names exist.
inline std::string baseName(const std::string& name, const std::set<std::string>& names) {
    const std::string low = lower(name);
    for (const char* mark : {" + ", ", "})
        if (const auto at = low.find(mark); at != std::string::npos && at > 0 && names.count(low.substr(0, at))) return low.substr(0, at);
    size_t digits = low.size();
    while (digits > 0 && std::isdigit(static_cast<unsigned char>(low[digits - 1]))) --digits;
    if (digits < low.size() && digits > 1 && low[digits - 1] == ' ' && names.count(low.substr(0, digits - 1))) return low.substr(0, digits - 1);
    return low;
}

/// A name the app gave, which says nothing about what is in the pattern.
inline bool isPlainName(const std::string& low) { return low.empty() || low == "pattern" || low == "new pattern"; }

/// The other patterns of the idea @p id belongs to: copied from it or from what it came from, or going by the same name.
inline std::vector<uint64_t> otherVersions(const std::vector<std::shared_ptr<PatternSource>>& patterns, PatternID id) {
    std::unordered_map<uint64_t, const PatternSource*> byId;
    std::set<std::string> names;
    for (const auto& p : patterns)
        if (p) {
            byId[p->id.value] = p.get();
            names.insert(lower(p->name));
        }
    const auto first = [&](uint64_t at) {
        for (size_t steps = 0; steps < byId.size(); ++steps) {
            const auto it = byId.find(at);
            if (it == byId.end() || !it->second->copiedFrom.isValid() || byId.count(it->second->copiedFrom.value) == 0) break;
            at = it->second->copiedFrom.value;
        }
        return at;
    };
    std::vector<uint64_t> out;
    const auto self = byId.find(id.value);
    if (self == byId.end()) return out;
    const uint64_t root = first(id.value);
    // By the name of what each came from: a renamed copy belongs with the original's versions, as in ideas().
    const auto idea = [&](uint64_t at) { return baseName(byId.at(at)->name, names); };
    const std::string name = idea(root);
    for (const auto& [other, pattern] : byId)
        if (other != id.value && pattern->isMidi() && (first(other) == root || (!isPlainName(name) && idea(first(other)) == name)))
            out.push_back(other);
    return out;
}

inline bool soundsTheSame(const Fact& a, const Fact& b) {
    const auto near = [](double x, double y) { return std::abs(x - y) < 1.0e-6; };
    if (!near(a.lengthBeats, b.lengthBeats) || a.notes.size() != b.notes.size()) return false;
    if (std::any_of(a.notes.begin(), a.notes.end(), [&](const MidiNote& n) { return !near(swingOf(a, n.unitId), swingOf(b, n.unitId)); })) return false;
    const auto key = [](const MidiNote& n) { return std::tie(n.startBeat, n.unitId, n.pitch, n.pitchOffset, n.durationBeats, n.velocity); };
    auto left = a.notes, right = b.notes;
    for (auto* list : {&left, &right})
        std::sort(list->begin(), list->end(), [&](const MidiNote& x, const MidiNote& y) { return key(x) < key(y); });
    return std::equal(left.begin(), left.end(), right.begin(), [&](const MidiNote& x, const MidiNote& y) {
        return x.pitch == y.pitch && x.unitId == y.unitId && x.pitchOffset == y.pitchOffset && x.slide == y.slide && x.ratchet == y.ratchet &&
               near(x.startBeat, y.startBeat) && near(x.durationBeats, y.durationBeats) && near(x.velocity, y.velocity) && near(x.pan, y.pan) &&
               near(x.gate, y.gate) && near(x.chance, y.chance);
    });
}

using Spot = std::tuple<long long, uint64_t, int>; ///< hundredths of a beat, sound, pitch
inline Spot spotOf(const MidiNote& n, double shift = 0.0) { return {std::llround((n.startBeat + shift) * 100.0), n.unitId, n.pitch + n.pitchOffset}; }
inline std::multiset<Spot> spotsOf(const Fact& f) {
    std::multiset<Spot> out;
    for (const auto& n : f.notes) out.insert(spotOf(n));
    return out;
}

/// @p part is a stretch of @p whole: shorter, made later, and all its notes lie in it with the same spacing. A cut
/// through a held note leaves its tail at the start of the piece, so a note there may begin earlier in the whole.
inline bool isPieceOf(const Fact& part, const Fact& whole) {
    if (part.id < whole.id || part.lengthBeats >= whole.lengthBeats - 1.0e-6 || part.notes.size() > whole.notes.size()) return false;
    if (part.notes.empty()) return true;
    constexpr double kNear = 0.005;
    const auto sameSound = [](const MidiNote& a, const MidiNote& b) { return a.unitId == b.unitId && a.pitch + a.pitchOffset == b.pitch + b.pitchOffset; };
    // Lined up by a note that was not cut, when there is one.
    const auto rank = [&](const MidiNote& n) { return std::pair(n.startBeat < kNear, n.startBeat); };
    const auto anchor = std::min_element(part.notes.begin(), part.notes.end(), [&](const auto& a, const auto& b) { return rank(a) < rank(b); });
    const auto spots = spotsOf(whole);
    for (const auto& start : whole.notes) {
        if (!sameSound(start, *anchor)) continue;
        const double shift = start.startBeat - anchor->startBeat;
        const auto lies = [&](const MidiNote& n) {
            if (spots.count(spotOf(n, shift)) != 0) return true;
            return n.startBeat < kNear && std::any_of(whole.notes.begin(), whole.notes.end(), [&](const MidiNote& held) {
                return sameSound(held, n) && held.startBeat < shift && held.startBeat + held.durationBeats > shift;
            });
        };
        if (shift > -kNear && std::all_of(part.notes.begin(), part.notes.end(), lies)) return true;
    }
    return false;
}

inline std::string count(size_t n, const char* what) { return std::to_string(n) + " " + what + (n == 1 ? "" : "s"); }

/// "4 bars", or "14 beats" when it is not whole bars.
inline std::string lengthText(double beats, double beatsPerBar) {
    const double bars = beatsPerBar > 0.0 ? beats / beatsPerBar : 0.0;
    const bool whole = bars >= 1.0 && std::abs(bars - std::round(bars)) < 1.0e-6;
    const double value = whole ? std::round(bars) : beats;
    char number[32];
    std::snprintf(number, sizeof(number), "%.2f", value);
    std::string text = number;
    text.erase(text.find_last_not_of('0') + 1);
    if (!text.empty() && (text.back() == '.' || text.back() == ',')) text.pop_back();
    return text + (whole ? " bar" : " beat") + (text == "1" ? "" : "s");
}

/// "Bars 1, 5, 9 and 16 more", each bar once.
inline std::string whereText(const std::vector<double>& plays, double beatsPerBar) {
    std::set<long long> bars;
    for (const double beat : plays) bars.insert(static_cast<long long>(std::floor(beat / std::max(beatsPerBar, 1.0) + 1.0e-6)) + 1);
    if (bars.empty()) return "Not in the song";
    std::string text = bars.size() == 1 ? "Bar " : "Bars ";
    size_t shown = 0;
    for (const auto bar : bars) {
        if (shown == 3) break;
        text += (shown++ ? ", " : "") + std::to_string(bar);
    }
    return bars.size() > shown ? text + " and " + std::to_string(bars.size() - shown) + " more" : text;
}

/// What is different in @p now compared with version @p number, @p then.
inline std::string changedText(const Fact& now, const Fact& then, int number, double beatsPerBar) {
    const std::string since = " since " + std::to_string(number);
    if (std::abs(now.lengthBeats - then.lengthBeats) > 1.0e-6) return lengthText(now.lengthBeats, beatsPerBar) + ", " + count(now.notes.size(), "note");
    const auto a = spotsOf(now), b = spotsOf(then);
    std::vector<Spot> added, gone;
    std::set_difference(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(added));
    std::set_difference(b.begin(), b.end(), a.begin(), a.end(), std::back_inserter(gone));
    if (added.empty() && gone.empty()) return "Same notes, played differently";
    if (added.size() == a.size()) return count(a.size(), "note") + ", all new";
    if (gone.empty()) return count(added.size(), "note") + " added" + since;
    if (added.empty()) return count(gone.size(), "note") + " taken out" + since;
    if (added.size() == gone.size()) return count(added.size(), "note") + " moved" + since;
    return count(added.size(), "note") + " added, " + std::to_string(gone.size()) + " taken out" + since;
}

/// Every idea of the song, the most used first. A pattern with no notes is left out unless the song plays it or it is
/// one of @p keep: the one the person is on, and those they just made.
inline std::vector<Idea> ideas(std::vector<Fact> facts, double beatsPerBar, const std::set<uint64_t>& keep = {}) {
    facts.erase(std::remove_if(facts.begin(), facts.end(), [&](const Fact& f) { return f.notes.empty() && f.plays.empty() && keep.count(f.id) == 0; }), facts.end());
    std::sort(facts.begin(), facts.end(), [](const Fact& a, const Fact& b) { return a.id < b.id; });

    // Which patterns belong together: copied from one another, or with one name.
    std::vector<size_t> group(facts.size());
    std::iota(group.begin(), group.end(), size_t{0});
    const auto root = [&](size_t i) {
        while (group[i] != i) i = group[i] = group[group[i]];
        return i;
    };
    const auto join = [&](size_t a, size_t b) {
        a = root(a), b = root(b);
        group[std::max(a, b)] = std::min(a, b); // the first one made leads
    };
    std::unordered_map<uint64_t, size_t> byId;
    std::set<std::string> names;
    for (size_t i = 0; i < facts.size(); ++i) byId[facts[i].id] = i, names.insert(lower(facts[i].name));
    std::map<std::string, size_t> byName;
    for (size_t i = 0; i < facts.size(); ++i) {
        if (const auto it = byId.find(facts[i].parent); it != byId.end() && it->second != i) {
            join(i, it->second);
            continue;
        }
        const std::string base = baseName(facts[i].name, names);
        if (isPlainName(base)) continue;
        if (const auto [it, fresh] = byName.emplace(base, i); !fresh) join(i, it->second);
    }
    std::map<size_t, std::vector<size_t>> members;
    for (size_t i = 0; i < facts.size(); ++i) members[root(i)].push_back(i);

    std::vector<Idea> out;
    for (const auto& [lead, list] : members) {
        struct Group {
            size_t first;
            Version version;
            bool piece = false;
        };
        std::vector<Group> groups;
        for (const size_t i : list) {
            const Fact& f = facts[i];
            auto same = std::find_if(groups.begin(), groups.end(), [&](const Group& g) { return soundsTheSame(facts[g.first], f); });
            if (same == groups.end()) {
                groups.push_back({i, {}, false});
                same = groups.end() - 1;
                same->version.lengthBeats = f.lengthBeats;
                same->version.notes = f.notes.size();
            }
            same->version.ids.push_back(f.id);
            same->version.plays.insert(same->version.plays.end(), f.plays.begin(), f.plays.end());
        }
        for (auto& g : groups)
            g.piece = std::any_of(groups.begin(), groups.end(), [&](const Group& other) { return isPieceOf(facts[g.first], facts[other.first]); });

        Idea idea;
        idea.key = facts[lead].id;
        idea.name = facts[lead].name.empty() ? "Pattern" : facts[lead].name;
        std::vector<const Group*> numbered;
        for (auto& g : groups) {
            std::sort(g.version.plays.begin(), g.version.plays.end());
            const Fact& f = facts[g.first];
            if (g.piece) {
                g.version.changed = lengthText(f.lengthBeats, beatsPerBar) + ", " + count(f.notes.size(), "note");
                idea.pieces.push_back(g.version);
                continue;
            }
            g.version.number = static_cast<int>(numbered.size()) + 1;
            const Group* from = numbered.empty() ? nullptr : numbered.front();
            for (const auto* earlier : numbered)
                if (std::find(earlier->version.ids.begin(), earlier->version.ids.end(), f.parent) != earlier->version.ids.end()) from = earlier;
            g.version.changed = from ? changedText(f, facts[from->first], from->version.number, beatsPerBar) : "First, " + count(f.notes.size(), "note");
            numbered.push_back(&g);
            idea.versions.push_back(g.version);
        }
        out.push_back(std::move(idea));
    }
    std::stable_sort(out.begin(), out.end(), [](const Idea& a, const Idea& b) {
        if (a.plays() != b.plays()) return a.plays() > b.plays();
        return lower(a.name) < lower(b.name);
    });
    return out;
}

/// The ideas a filter leaves, and in each only the versions it is about; they keep their numbers.
inline std::vector<Idea> filtered(const std::vector<Idea>& all, Filter filter) {
    if (filter == Filter::All) return all;
    const auto keeps = [&](const Version& v) {
        if (filter == Filter::InTheSong) return !v.plays.empty();
        if (filter == Filter::NotUsed) return v.plays.empty();
        return v.ids.size() > 1;
    };
    std::vector<Idea> out;
    for (Idea idea : all) {
        for (auto* list : {&idea.versions, &idea.pieces})
            list->erase(std::remove_if(list->begin(), list->end(), [&](const Version& v) { return !keeps(v); }), list->end());
        if (!idea.versions.empty() || !idea.pieces.empty()) out.push_back(std::move(idea));
    }
    return out;
}

} // namespace PatternIdeas
} // namespace Audio
} // namespace Aestra

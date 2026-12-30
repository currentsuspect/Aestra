// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// V83-MU1 (FD-63): the Muse Quiet idea engine. Rules only; see MuseIdeas.h.
#include "Muse/MuseIdeas.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <set>
#include <sstream>
#include <utility>

namespace Aestra {
namespace Audio {
namespace Muse {

namespace {

using Harmony::HarmonyNote;

constexpr double kEps = 1e-6;
constexpr int kLongestLoop = 8; // bars

int pcOf(int p) { return ((p % 12) + 12) % 12; }
long tickOf(double beat) { return std::lround(beat * 24.0); } // fine enough for triplets, coarse enough for a played note

/// One bar's notes, with beats counted from the start of that bar.
using Bar = std::vector<IdeaNote>;

void sortBar(Bar& bar) {
    std::stable_sort(bar.begin(), bar.end(), [](const IdeaNote& a, const IdeaNote& b) {
        return a.startBeat != b.startBeat ? a.startBeat < b.startBeat : a.pitch < b.pitch;
    });
}

/// 0..1: how much two bars share. Half of it is where the notes start, half is also which notes they are.
double likeness(const Bar& a, const Bar& b) {
    if (a.empty() || b.empty()) return a.empty() && b.empty() ? 1.0 : 0.0;
    std::set<std::pair<long, int>> notesA, notesB;
    std::set<long> startsA, startsB;
    for (const IdeaNote& n : a) { notesA.insert({tickOf(n.startBeat), n.pitch}); startsA.insert(tickOf(n.startBeat)); }
    for (const IdeaNote& n : b) { notesB.insert({tickOf(n.startBeat), n.pitch}); startsB.insert(tickOf(n.startBeat)); }
    const auto share = [](const auto& x, const auto& y) {
        size_t both = 0;
        for (const auto& v : x) both += y.count(v);
        return 2.0 * static_cast<double>(both) / static_cast<double>(x.size() + y.size());
    };
    return 0.5 * share(notesA, notesB) + 0.5 * share(startsA, startsB);
}

/// The notes a part moves along: the key's scale, or the pitch classes it already uses when there is no key.
struct Scale {
    bool in[12] = {};
    Scale(const Harmony::Key& key, const std::vector<HarmonyNote>& notes) {
        static const int major[] = {0, 2, 4, 5, 7, 9, 11}, minor[] = {0, 2, 3, 5, 7, 8, 10};
        if (key.valid())
            for (int i = 0; i < 7; ++i) in[(key.tonic + (key.mode == Harmony::KeyMode::Minor ? minor : major)[i]) % 12] = true;
        else
            for (const HarmonyNote& n : notes) in[pcOf(n.pitch)] = true;
    }
    int step(int p, int steps) const { // stays where it is when there is no room left
        const int way = steps < 0 ? -1 : 1;
        for (int q = p, left = std::abs(steps); left > 0;) {
            q += way;
            if (q < 0 || q > 127) return std::clamp(p, 0, 127);
            if (in[pcOf(q)] && --left == 0) return q;
        }
        return p;
    }
    /// Scale steps from one pitch class to another, the short way round: -3..3.
    int between(int fromPc, int toPc) const {
        int up = 0, size = 0;
        for (int pc = 0; pc < 12; ++pc) size += in[pc];
        for (int pc = fromPc; pc != toPc; pc = (pc + 1) % 12) up += in[(pc + 1) % 12];
        return size > 0 && up > size / 2 ? up - size : up;
    }
};

std::string barName(int bar) { return "bar " + std::to_string(bar + 1); }

using Kind = IdeaKind;

struct Candidate {
    Bar bar;
    std::string label;
    Kind kind = Kind::Again;
    double bonus = 0.0;
};

class Writer {
public:
    Writer(const std::vector<HarmonyNote>& notes, const Harmony::HarmonyTimeline& harmony, double beatsPerBar, double barStart,
           const std::vector<HarmonyNote>& others, const IdeaTaste& taste, bool drum)
        : m_harmony(harmony), m_others(others), m_taste(taste), m_beats(beatsPerBar), m_start(barStart), m_scale(harmony.key, notes) {
        m_next = static_cast<int>(std::floor(barStart / beatsPerBar + 0.5));
        m_bars.resize(static_cast<size_t>(std::max(0, m_next)));
        std::set<int> pitches;
        for (const HarmonyNote& n : notes) {
            const int bar = static_cast<int>(std::floor(n.startBeat / beatsPerBar + kEps));
            if (n.durationBeats <= 0.0 || bar < 0 || bar >= m_next) continue;
            const double at = std::max(0.0, n.startBeat - bar * beatsPerBar);
            m_bars[static_cast<size_t>(bar)].push_back({at, std::min(n.durationBeats, beatsPerBar - at), std::clamp(n.pitch, 0, 127), n.velocity});
            pitches.insert(n.pitch);
        }
        for (Bar& bar : m_bars) sortBar(bar);
        while (m_first < m_next && m_bars[static_cast<size_t>(m_first)].empty()) ++m_first;
        // Drum hits in the Arsenal all sit on C4. One other pitch, or one bar, can still be a bass that has not moved yet.
        m_onePitch = pitches.size() == 1 && (drum || *pitches.begin() == 60 || m_next - m_first > 2);
    }

    std::vector<Idea> best(int count) {
        std::vector<Idea> out;
        if (m_first >= m_next) return out;
        readForm();
        collect();
        std::vector<double> worth;
        for (const Candidate& c : m_candidates) worth.push_back(judge(c));
        std::vector<const Candidate*> kept;
        while (static_cast<int>(out.size()) < count) {
            int pick = -1;
            double pickWorth = 0.0;
            for (size_t i = 0; i < m_candidates.size(); ++i) {
                double alike = 0.0;
                bool sameKind = false;
                for (const Candidate* k : kept) {
                    alike = std::max(alike, likeness(m_candidates[i].bar, k->bar));
                    sameKind = sameKind || k->kind == m_candidates[i].kind;
                }
                if (alike > 0.97) continue; // the same bar in other words
                const double w = worth[i] - 0.2 * alike - (sameKind ? 0.3 : 0.0);
                if (pick < 0 || w > pickWorth + kEps) { pick = static_cast<int>(i); pickWorth = w; }
            }
            if (pick < 0) break;
            const Candidate& c = m_candidates[static_cast<size_t>(pick)];
            kept.push_back(&c);
            Idea idea{c.label, c.bar, c.kind};
            for (IdeaNote& n : idea.notes) n.startBeat += m_start;
            out.push_back(std::move(idea));
        }
        return out;
    }

private:
    const Bar& bar(int i) const { return m_bars[static_cast<size_t>(i)]; }

    /// How well "a bar comes back after N bars" explains what is written so far, for each N. Before there is proof,
    /// two and four bars are the likely lengths.
    void readForm() {
        const int written = m_next - m_first;
        m_loop[1] = 0.3;
        for (int n = 1; n <= std::min(kLongestLoop, written); ++n) {
            const double guess = n == 1 ? 0.3 : n == 2 ? 0.4 : n == 4 ? 0.5 : n == 8 ? 0.45 : 0.1;
            double sum = 0.0, seen = 0.0;
            for (int i = m_first + n; i < m_next; ++i) { sum += likeness(bar(i), bar(i - n)); seen += 1.0; }
            m_loop[n] = (guess + sum) / (1.0 + seen);
        }
        m_loopBar = m_next - 1;
        double top = -1.0;
        for (int n = 1; n <= std::min(kLongestLoop, written); ++n)
            if (!bar(m_next - n).empty() && m_loop[n] > top + kEps) { top = m_loop[n]; m_loopBar = m_next - n; }
        m_lastBar = m_next - 1;
        while (m_lastBar > m_first && bar(m_lastBar).empty()) --m_lastBar;
        m_movesShapes = movedShapeBefore();
    }

    /// True when a bar so far is an earlier one moved up or down as it is.
    bool movedShapeBefore() const {
        for (int i = m_first + 1; i < m_next; ++i)
            for (int k = std::max(m_first, i - 2); k < i; ++k) {
                if (bar(i).size() != bar(k).size() || bar(i).size() < 2) continue;
                const int by = bar(i)[0].pitch - bar(k)[0].pitch;
                bool same = by != 0;
                for (size_t n = 0; same && n < bar(i).size(); ++n)
                    same = bar(i)[n].pitch - bar(k)[n].pitch == by && tickOf(bar(i)[n].startBeat) == tickOf(bar(k)[n].startBeat);
                if (same) return true;
            }
        return false;
    }

    double expected(const Bar& candidate) const { // the bars that would come back here, each as sure as its loop
        double sum = 0.0, weight = 0.0;
        for (int n = 1; n <= std::min(kLongestLoop, m_next - m_first); ++n) {
            const double w = std::pow(m_loop[n], 4.0);
            sum += w * likeness(candidate, bar(m_next - n));
            weight += w;
        }
        return weight > 0.0 ? sum / weight : 0.0;
    }

    double judge(const Candidate& c) const {
        double clash = 0.0, length = 0.0, outside = 0.0;
        for (const IdeaNote& n : c.bar) {
            const double from = m_start + n.startBeat, to = from + n.durationBeats;
            length += n.durationBeats;
            for (const HarmonyNote& o : m_others) {
                const double both = std::min(to, o.startBeat + o.durationBeats) - std::max(from, o.startBeat);
                const int apart = pcOf(n.pitch - o.pitch);
                if (both > 0.2 && (apart == 1 || apart == 11)) clash += both;
            }
            if (!m_onePitch && !m_scale.in[pcOf(n.pitch)]) outside += 1.0;
        }
        double worth = expected(c.bar) + c.bonus + m_taste.lean(c.kind);
        if (length > 0.0) worth -= 0.4 * std::min(1.0, clash / length);
        worth -= 0.1 * outside / static_cast<double>(std::max<size_t>(1, c.bar.size()));
        return worth;
    }

    void add(Kind kind, Bar notes, std::string label, double bonus = 0.0) {
        for (IdeaNote& n : notes) n.durationBeats = std::min(n.durationBeats, m_beats - n.startBeat);
        notes.erase(std::remove_if(notes.begin(), notes.end(), [](const IdeaNote& n) { return n.durationBeats < kEps; }), notes.end());
        if (notes.empty()) return;
        sortBar(notes);
        m_candidates.push_back({std::move(notes), std::move(label), kind, bonus});
    }

    void collect() {
        // A line or a chord part hardly ever plays the same bar twice running, unless it has been doing just that.
        const bool holds = m_onePitch || (m_next - m_first > 1 && m_loop[1] > 0.8);
        for (int i : {m_loopBar, m_lastBar, m_first})
            if (i != m_next - 1) add(Kind::Again, bar(i), "Back to " + barName(i), 0.05);
            else if (holds) add(Kind::Again, bar(i), "Play " + barName(i) + " again", 0.05);
        // The start of one bar and the end of another: both halves are the producer's own.
        for (int from = std::max(m_first, m_next - 4); from < m_next; ++from) {
            if (from == m_loopBar) continue;
            Bar mixed;
            for (const IdeaNote& n : bar(m_loopBar)) if (n.startBeat < m_beats * 0.5 - kEps) mixed.push_back(n);
            const size_t head = mixed.size();
            for (const IdeaNote& n : bar(from)) if (n.startBeat >= m_beats * 0.5 - kEps) mixed.push_back(n);
            if (head == 0 || head == mixed.size()) continue;
            for (size_t i = 0; i < head; ++i) mixed[i].durationBeats = std::min(mixed[i].durationBeats, std::max(0.1, mixed[head].startBeat - mixed[i].startBeat));
            add(Kind::Mix, std::move(mixed), "Start like " + barName(m_loopBar) + ", end like " + barName(from));
        }
        for (int source : m_loopBar == m_lastBar ? std::vector<int>{m_loopBar} : std::vector<int>{m_loopBar, m_lastBar})
            m_onePitch ? rhythmIdeas(source) : pitchedIdeas(source);
        if (m_candidates.empty()) add(Kind::Again, bar(m_lastBar), "Play " + barName(m_lastBar) + " again");
    }

    void rhythmIdeas(int source) {
        const Bar& from = bar(source);
        const double lastBeat = m_beats - 1.0;
        Bar open;
        for (const IdeaNote& n : from) if (n.startBeat < lastBeat - kEps) open.push_back(n);
        const size_t inLastBeat = from.size() - open.size();
        if (inLastBeat > 0) add(Kind::Space, open, "Like " + barName(source) + ", last beat left open");
        // A fill: the last beat twice as busy as the bar usually is, rising into the next one.
        const double grid = from.size() >= static_cast<size_t>(m_beats * 3) ? 0.125 : 0.25;
        Bar fill = open;
        const int hits = static_cast<int>(std::lround(1.0 / grid));
        for (int i = 0; i < hits; ++i)
            fill.push_back({lastBeat + i * grid, grid, from.front().pitch, 0.45f + 0.5f * static_cast<float>(i + 1) / static_cast<float>(hits)});
        add(Kind::Fill, std::move(fill), "Like " + barName(source) + ", with a fill at the end");
        // One quiet hit just before the strongest one that has room in front of it.
        const IdeaNote* strong = nullptr;
        for (size_t i = 0; i < from.size(); ++i) {
            const double before = i == 0 ? 0.0 : from[i - 1].startBeat;
            if (from[i].startBeat - before >= 0.5 - kEps && from[i].startBeat >= 0.25 && (!strong || from[i].velocity > strong->velocity + 0.01f)) strong = &from[i];
        }
        if (strong) {
            Bar ghost = from;
            ghost.push_back({strong->startBeat - 0.25, 0.25, strong->pitch, strong->velocity * 0.5f});
            add(Kind::Ghost, std::move(ghost), "Like " + barName(source) + ", plus a quiet hit");
        }
    }

    struct Target { int root; Harmony::ChordQuality quality; double bonus; };

    /// The chords the next bar could stand on, the surest first: what the other sounds play there, what followed this
    /// chord before, then where this degree usually goes.
    std::vector<Target> targets(int fromRoot) const {
        std::vector<Target> out;
        const auto put = [&](int root, Harmony::ChordQuality quality, double bonus) {
            if (root < 0 || root == fromRoot || std::any_of(out.begin(), out.end(), [&](const Target& t) { return t.root == root; })) return;
            out.push_back({root, quality, bonus});
        };
        const bool backed = std::any_of(m_others.begin(), m_others.end(), [&](const HarmonyNote& n) {
            return n.startBeat < m_start + m_beats - kEps && n.startBeat + n.durationBeats > m_start + kEps;
        });
        if (backed) put(m_harmony.chordAt(m_start).root, m_harmony.chordAt(m_start).quality, 0.12);
        for (int i = m_next - 2; i >= m_first; --i)
            if (chordOf(i).root == fromRoot) put(chordOf(i + 1).root, chordOf(i + 1).quality, 0.06);
        const auto usual = [&] { // nothing to go by: up a fourth, up a fifth
            put((fromRoot + 5) % 12, Harmony::ChordQuality::Power, 0.02);
            put((fromRoot + 7) % 12, Harmony::ChordQuality::Power, 0.0);
            return out;
        };
        if (!m_harmony.key.valid()) return usual();
        static const std::vector<int> major[7] = {{4, 5, 3}, {4}, {5, 3}, {4, 0}, {0, 5}, {3, 1}, {0}};
        static const std::vector<int> minor[7] = {{5, 3, 6}, {4}, {5, 6}, {0, 6, 4}, {0, 5}, {6, 2}, {0, 2}};
        const bool isMinor = m_harmony.key.mode == Harmony::KeyMode::Minor;
        int root = m_harmony.key.tonic, degree = -1;
        std::vector<int> roots;
        for (int i = 0; i < 7; ++i, root = m_scale.step(root + 12, 1) % 12) {
            roots.push_back(root);
            if (root == fromRoot) degree = i;
        }
        if (degree < 0) return usual();
        double bonus = 0.03;
        for (int to : (isMinor ? minor : major)[degree]) {
            const int r = roots[static_cast<size_t>(to)], third = pcOf(m_scale.step(r + 12, 2) - r);
            put(r, third == 3 ? Harmony::ChordQuality::Minor : Harmony::ChordQuality::Major, bonus);
            bonus -= 0.02;
        }
        return out;
    }

    const Harmony::ChordSpan& chordOf(int i) const { return m_harmony.chordAt(i * m_beats + 0.01); }

    void pitchedIdeas(int source) {
        const Bar& from = bar(source);
        const bool flats = Harmony::keyUsesFlats(m_harmony.key);
        // The same shape on another chord. Moving along the scale keeps chords as chords and a line's contour.
        const Harmony::ChordSpan& was = chordOf(source);
        const int root = was.isNoChord() ? pcOf(from.front().pitch) : was.root;
        for (const Target& to : targets(root)) {
            const std::string on = "Like " + barName(source) + ", on " + Harmony::chordName(to.root, to.quality, -1, flats);
            if (const int steps = m_scale.between(root, to.root); steps != 0) {
                Bar moved = from;
                for (IdeaNote& n : moved) n.pitch = m_scale.step(n.pitch, steps);
                keepClose(moved, from);
                add(Kind::Move, std::move(moved), on, 0.1 + to.bonus);
            }
            // The shape as it is, outside the key if need be: how a sampled chord or a parallel move sounds.
            const int up = pcOf(to.root - root), semitones = up > 6 ? up - 12 : up;
            Bar same = from;
            bool fits = true;
            for (IdeaNote& n : same) { n.pitch += semitones; fits = fits && n.pitch >= 0 && n.pitch <= 127; }
            if (fits) add(Kind::Move, std::move(same), on + ", same shape", 0.08 + to.bonus + (m_movesShapes ? 0.15 : 0.0));
        }
        // The same bar with an ending that walks into what comes next, which is the bar after the source.
        const Bar& after = bar(source + 1 < m_next ? source + 1 : m_loopBar);
        if (after.empty()) return;
        std::vector<double> starts;
        for (const IdeaNote& n : from) if (starts.empty() || n.startBeat - starts.back() > kEps) starts.push_back(n.startBeat);
        if (starts.size() < 2) return;
        const size_t turned = starts.size() >= 4 ? 2 : 1;
        const auto topOf = [](const Bar& b, double at) {
            int top = -1;
            for (const IdeaNote& n : b) if (std::abs(n.startBeat - at) < kEps) top = std::max(top, n.pitch);
            return top;
        };
        const int goal = topOf(after, after.front().startBeat);
        for (int side : {1, -1}) {
            Bar ending = from;
            bool changed = false;
            for (size_t k = 0; k < turned; ++k) {
                const double at = starts[starts.size() - 1 - k];
                const int shift = m_scale.step(goal, side * static_cast<int>(k + 1)) - topOf(from, at);
                if (std::abs(shift) > 7) continue; // a leap is not a walk
                for (IdeaNote& n : ending) {
                    if (std::abs(n.startBeat - at) >= kEps || shift == 0) continue;
                    n.pitch = nearestInScale(n.pitch + shift);
                    changed = true;
                }
            }
            if (changed) add(Kind::Ending, std::move(ending), "Like " + barName(source) + (side > 0 ? ", ending falls into the next" : ", ending rises into the next"));
        }
    }

    int nearestInScale(int p) const {
        p = std::clamp(p, 0, 127);
        for (int d = 0; d < 12; ++d) {
            if (p - d >= 0 && m_scale.in[pcOf(p - d)]) return p - d;
            if (p + d <= 127 && m_scale.in[pcOf(p + d)]) return p + d;
        }
        return p;
    }

    /// Turns each moved chord over (bottom note up an octave, or top note down) while that brings it nearer to where
    /// the hands were. The lowest note of a line on its own is left alone.
    static void keepClose(Bar& moved, const Bar& from) {
        for (size_t i = 0; i < moved.size();) {
            size_t end = i + 1;
            while (end < moved.size() && moved[end].startBeat - moved[i].startBeat < kEps) ++end;
            if (end - i >= 3) {
                const auto distance = [&](const std::vector<int>& p) {
                    int d = 0;
                    for (size_t k = 0; k < p.size(); ++k) d += std::abs(p[k] - from[i + k].pitch);
                    return d;
                };
                std::vector<int> now;
                for (size_t k = i; k < end; ++k) now.push_back(moved[k].pitch);
                std::sort(now.begin(), now.end());
                for (int turn = 0; turn < 2; ++turn) {
                    std::vector<int> up = now, down = now;
                    up.front() += 12;
                    down.back() -= 12;
                    std::sort(up.begin(), up.end());
                    std::sort(down.begin(), down.end());
                    std::vector<int>& better = distance(up) < distance(down) ? up : down;
                    if (distance(better) >= distance(now) || better.front() < 0 || better.back() > 127) break;
                    if (std::adjacent_find(better.begin(), better.end()) != better.end()) break; // two notes on one key
                    now = better;
                }
                for (size_t k = i; k < end; ++k) moved[k].pitch = now[k - i];
            }
            i = end;
        }
    }

    const Harmony::HarmonyTimeline& m_harmony;
    const std::vector<HarmonyNote>& m_others;
    const IdeaTaste& m_taste;
    double m_beats, m_start;
    Scale m_scale;
    std::vector<Bar> m_bars;
    std::vector<Candidate> m_candidates;
    double m_loop[kLongestLoop + 1] = {};
    int m_next = 0, m_first = 0, m_loopBar = 0, m_lastBar = 0;
    bool m_onePitch = false, m_movesShapes = false;
};

} // namespace

std::vector<Idea> nextPhraseIdeas(const std::vector<HarmonyNote>& notes, const Harmony::HarmonyTimeline& harmony, double beatsPerBar,
                                  double barStartBeat, const std::vector<HarmonyNote>& others, const IdeaTaste& taste, bool drum) {
    std::vector<Idea> out;
    if (!(beatsPerBar > 0.0)) return out;
    std::vector<HarmonyNote> soFar = notes;
    Idea phrase{"", {}, IdeaKind::Phrase};
    for (int bar = 0; bar < 4; ++bar) {
        if (barStartBeat + 1e-6 < (bar < 2 ? 2 : 4) * beatsPerBar) break; // not enough written to go on from
        const auto next = nextBarIdeas(soFar, harmony, beatsPerBar, barStartBeat + bar * beatsPerBar, 1, others, taste, drum);
        if (next.empty()) break;
        for (const IdeaNote& n : next.front().notes) {
            phrase.notes.push_back(n);
            soFar.push_back({n.startBeat, n.durationBeats, n.pitch, n.velocity});
        }
        if (bar != 1 && bar != 3) continue;
        phrase.label = bar == 1 ? "The next 2 bars" : "The next 4 bars";
        out.push_back(phrase);
    }
    return out;
}

void IdeaTaste::count(std::array<int, kIdeaKinds>& in, IdeaKind kind) {
    if (++in[static_cast<size_t>(kind)] < 200) return;
    for (int& n : kept) n /= 2; // old choices fade, so a change of taste is heard
    for (int& n : passed) n /= 2;
}

double IdeaTaste::lean(IdeaKind kind) const {
    const double yes = kept[static_cast<size_t>(kind)], no = passed[static_cast<size_t>(kind)];
    return 0.3 * ((yes + 2.0) / (yes + no + 4.0) - 0.5);
}

std::string IdeaTaste::toText() const {
    std::string out = "1";
    for (size_t i = 0; i < kIdeaKinds; ++i) out += " " + std::to_string(kept[i]) + " " + std::to_string(passed[i]);
    return out;
}

IdeaTaste IdeaTaste::fromText(const std::string& text) {
    std::istringstream in(text);
    IdeaTaste out;
    int version = 0;
    if (!(in >> version) || version != 1) return {};
    for (size_t i = 0; i < kIdeaKinds; ++i)
        if (!(in >> out.kept[i] >> out.passed[i]) || out.kept[i] < 0 || out.passed[i] < 0 || out.kept[i] > 200 || out.passed[i] > 200) return {};
    return out;
}

double nextBarStart(const std::vector<HarmonyNote>& notes, double beatsPerBar) {
    if (notes.empty() || beatsPerBar <= 0.0) return -1.0;
    double end = 0.0;
    for (const auto& n : notes) end = std::max(end, n.startBeat + std::max(0.0, n.durationBeats));
    return std::ceil(end / beatsPerBar - 1e-9) * beatsPerBar;
}

std::vector<Idea> nextBarIdeas(const std::vector<HarmonyNote>& notes, const Harmony::HarmonyTimeline& harmony, double beatsPerBar,
                               double barStartBeat, int maxIdeas, const std::vector<HarmonyNote>& others, const IdeaTaste& taste, bool drum) {
    if (maxIdeas <= 0 || beatsPerBar <= 0.0 || barStartBeat < beatsPerBar - kEps) return {};
    return Writer(notes, harmony, beatsPerBar, barStartBeat, others, taste, drum).best(maxIdeas);
}

} // namespace Muse
} // namespace Audio
} // namespace Aestra

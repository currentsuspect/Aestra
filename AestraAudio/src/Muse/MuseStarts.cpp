// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Muse's first ideas for a sound that has no notes yet: a whole part over what the other sounds play. Rules only; see
// MuseIdeas.h.
#include "Muse/MuseIdeas.h"

#include <algorithm>
#include <cmath>

namespace Aestra {
namespace Audio {
namespace Muse {

namespace {

struct Chord {
    int root = 9;
    Harmony::ChordQuality quality = Harmony::ChordQuality::Minor;
    std::vector<int> tones() const { return Harmony::chordTones(root, quality); } // pitch classes, root first
};

int nearestTo(int center, int pc) {
    int p = center - 6 + ((pc - (center - 6)) % 12 + 12) % 12;
    while (p < 0) p += 12;
    while (p > 127) p -= 12;
    return p;
}

class Starter {
public:
    Starter(const StartRequest& request, const Harmony::HarmonyTimeline& harmony)
        : m_request(request), m_beats(request.beatsPerBar), m_bars(std::clamp(request.bars, 1, 16)) {
        const bool pitched = request.part == Part::Any || request.part == Part::Bass || request.part == Part::Chords || request.part == Part::Lead;
        m_request.center = pitched ? std::clamp(request.center, 24, 103) : std::clamp(request.center, 0, 127);
        chooseChords(harmony);
    }

    std::vector<Idea> write() {
        switch (m_request.part) {
        case Part::Kick:
            hits("Four on the floor", every(1.0, 0.0), {}, 0.95f);
            hits("Two-step", {0.0, 2.5}, {3.75}, 0.95f);
            hits("Laid back, with a push", {0.0, 1.75, 2.5}, {3.5}, 0.9f);
            break;
        case Part::Snare:
            hits("On two and four", {1.0, 3.0}, {3.75}, 0.9f);
            hits("Half time, on three", {2.0}, {3.5, 3.75}, 0.9f);
            hits("Two and four, with ghosts", {1.0, 1.75, 2.25, 3.0}, {}, 0.9f, {1.75, 2.25});
            if (m_out.empty()) hits("Between the beats", every(1.0, 0.5), {}, 0.9f); // a bar too short for a two
            break;
        case Part::Hat:
            hits("Between the beats", every(1.0, 0.5), {}, 0.8f);
            hits("Eighths, leaning on the beat", every(0.5, 0.0), {3.75}, 0.8f, every(1.0, 0.5));
            hits("Sixteenths that breathe", every(0.25, 0.0), {}, 0.75f, both(every(1.0, 0.25), every(1.0, 0.75)));
            break;
        case Part::Percussion:
            hits("Three against the beat", {0.0, 0.75, 1.5, 2.5, 3.25}, {}, 0.75f, {0.75, 3.25});
            hits("Answers between the beats", {1.75, 3.25}, {3.75}, 0.75f);
            hits("A steady shaker", every(0.25, 0.0), {}, 0.7f, both(every(0.5, 0.25), every(1.0, 0.0)));
            break;
        case Part::Bass: bass(0); bass(1); bass(2); break;
        case Part::Chords: chords(0); chords(1); chords(2); break;
        case Part::Lead: lead(0); lead(1); lead(2); break;
        case Part::Any: chords(0); bass(0); lead(0); break;
        }
        return std::move(m_out);
    }

private:
    void chooseChords(const Harmony::HarmonyTimeline& harmony) {
        bool heard = false;
        for (int bar = 0; bar < m_bars; ++bar) {
            const Harmony::ChordSpan& span = harmony.chordAt(bar * m_beats + 0.01);
            const bool here = !span.isNoChord();
            m_chords.push_back(here ? Chord{span.root, span.quality} : bar > 0 ? m_chords.back() : Chord{});
            if (here && !heard) std::fill(m_chords.begin(), m_chords.end(), m_chords.back()); // bars before the first chord
            heard = heard || here;
        }
        if (heard) return;
        // i VI III VII, or I V vi IV: as plain a start as there is, to be changed.
        const bool minor = !harmony.key.valid() || harmony.key.mode == Harmony::KeyMode::Minor;
        const int tonic = harmony.key.valid() ? harmony.key.tonic : 9;
        static const int minorUp[] = {0, 8, 3, 10}, majorUp[] = {0, 7, 9, 5};
        for (int bar = 0; bar < m_bars; ++bar) {
            const int i = bar % 4;
            m_chords[static_cast<size_t>(bar)] = {(tonic + (minor ? minorUp : majorUp)[i]) % 12,
                                                  (minor ? i == 0 : i == 2) ? Harmony::ChordQuality::Minor : Harmony::ChordQuality::Major};
        }
    }

    std::vector<double> every(double step, double from) const {
        std::vector<double> at;
        for (double b = from; b < m_beats - 1e-6; b += step) at.push_back(b);
        return at;
    }
    static std::vector<double> both(std::vector<double> a, const std::vector<double>& b) {
        a.insert(a.end(), b.begin(), b.end());
        return a;
    }

    void finish(std::string label, std::vector<IdeaNote> notes) {
        const double end = m_bars * m_beats;
        notes.erase(std::remove_if(notes.begin(), notes.end(), [&](const IdeaNote& n) { return n.startBeat >= end - 1e-6; }), notes.end());
        for (IdeaNote& n : notes) n.durationBeats = std::min(n.durationBeats, end - n.startBeat);
        std::stable_sort(notes.begin(), notes.end(), [](const IdeaNote& a, const IdeaNote& b) {
            return a.startBeat != b.startBeat ? a.startBeat < b.startBeat : a.pitch < b.pitch;
        });
        if (!notes.empty()) m_out.push_back({std::move(label), std::move(notes), IdeaKind::Start});
    }

    /// One bar of hits, over and over; @p extra comes on top in every last bar of four (or the last there is).
    void hits(std::string label, const std::vector<double>& bar, const std::vector<double>& extra, float loud, const std::vector<double>& soft = {}) {
        std::vector<IdeaNote> notes;
        const auto put = [&](int i, double at, float velocity) {
            if (at < m_beats - 1e-6) notes.push_back({i * m_beats + at, 0.25, m_request.center, velocity});
        };
        for (int i = 0; i < m_bars; ++i) {
            for (double at : bar) {
                const bool quiet = std::any_of(soft.begin(), soft.end(), [&](double s) { return std::abs(s - at) < 1e-6; });
                put(i, at, quiet ? loud * 0.55f : loud);
            }
            if (m_bars > 1 && (i % 4 == 3 || i == m_bars - 1))
                for (double at : extra) put(i, at, loud * 0.7f);
        }
        finish(std::move(label), std::move(notes));
    }

    void bass(int way) {
        std::vector<IdeaNote> notes;
        const bool locked = way == 0 && m_request.kicks.size() >= 2;
        for (int i = 0; i < m_bars; ++i) {
            const double from = i * m_beats;
            const Chord& chord = m_chords[static_cast<size_t>(i)];
            const int root = nearestTo(m_request.center, chord.root);
            const int next = nearestTo(root, m_chords[static_cast<size_t>((i + 1) % m_bars)].root);
            const auto put = [&](double at, double length, int pitch, float velocity) { // a bar's notes stay in it: the next has its own chord
                if (at < m_beats - 1e-6) notes.push_back({from + at, std::min(length, m_beats - at), pitch, velocity});
            };
            if (way == 0) {
                std::vector<double> at;
                if (locked)
                    for (double k : m_request.kicks) if (k >= from - 1e-6 && k < from + m_beats - 1e-6) at.push_back(k - from);
                std::sort(at.begin(), at.end());
                if (at.empty()) at = {0.0, 1.5, 2.5};
                for (size_t k = 0; k < at.size(); ++k) {
                    const double room = (k + 1 < at.size() ? at[k + 1] : m_beats) - at[k];
                    if (room > 0.05) put(at[k], std::min(1.0, room * 0.9), root, k == 0 ? 0.9f : 0.8f);
                }
            } else if (way == 1) {
                for (double at : every(1.0, 0.5)) put(at, 0.4, root, 0.85f);
            } else {
                const std::vector<int> tones = chord.tones();
                const int fifth = nearestTo(root + 6, tones.size() > 2 ? tones[2] : chord.root);
                put(0.0, 1.25, root, 0.9f);
                put(1.5, 0.45, root, 0.75f);
                put(2.0, 0.9, fifth, 0.8f);
                if (m_beats >= 4.0) {
                    put(3.0, 0.45, std::min(127, root + 12), 0.8f);
                    const int into = next == root ? fifth : next + (next > root ? -2 : 2); // a step away from where it goes
                    put(3.5, 0.45, std::clamp(into, 0, 127), 0.7f);
                }
            }
        }
        finish(way == 0 ? (locked ? "Bass: roots, with the kick" : "Bass: roots, pushing ahead") : way == 1 ? "Bass: between the beats" : "Bass: root, fifth, walks to the next", std::move(notes));
    }

    /// Each chord close to the one before it, so the hand hardly moves.
    std::vector<std::vector<int>> voicings() const {
        std::vector<std::vector<int>> out;
        double middle = m_request.center;
        for (const Chord& chord : m_chords) {
            std::vector<int> tones = chord.tones();
            if (tones.size() > 4) tones.resize(4);
            std::vector<int> best;
            double bestOff = 1e9;
            for (size_t lowest = 0; lowest < tones.size(); ++lowest) {
                std::vector<int> v;
                for (size_t k = 0; k < tones.size(); ++k) {
                    int p = nearestTo(static_cast<int>(middle) - 4, tones[(lowest + k) % tones.size()]);
                    while (!v.empty() && p <= v.back()) p += 12;
                    v.push_back(p);
                }
                double off = 0.0;
                if (out.empty()) for (int p : v) off += std::abs(p - middle);
                else for (size_t k = 0; k < v.size(); ++k) off += std::abs(v[k] - out.back()[std::min(k, out.back().size() - 1)]);
                off += 0.2 * std::abs(v.front() + v.back() - 2.0 * m_request.center); // but it does not wander off
                if (off < bestOff && v.back() <= 127) { bestOff = off; best = v; }
            }
            middle = best.empty() ? middle : 0.5 * (best.front() + best.back());
            out.push_back(best);
        }
        return out;
    }

    void chords(int way) {
        static const std::vector<std::pair<double, double>> pushed = {{0.0, 1.25}, {1.5, 1.0}, {3.0, 0.75}};
        std::vector<IdeaNote> notes;
        const auto all = voicings();
        for (int i = 0; i < m_bars; ++i) {
            std::vector<std::pair<double, double>> at;
            if (way == 0) at = {{0.0, m_beats}};
            else if (way == 1) for (double b : every(1.0, 0.5)) at.push_back({b, 0.3});
            else at = pushed;
            for (const auto& [beat, length] : at)
                for (int p : all[static_cast<size_t>(i)])
                    if (beat < m_beats - 1e-6) notes.push_back({i * m_beats + beat, std::min(length, m_beats - beat), p, way == 0 ? 0.65f : 0.75f});
        }
        finish(way == 0 ? "Chords: held" : way == 1 ? "Chords: short, between the beats" : "Chords: three pushes a bar", std::move(notes));
    }

    void lead(int way) {
        std::vector<IdeaNote> notes;
        const auto all = voicings();
        for (int i = 0; i < m_bars; ++i) {
            const std::vector<int>& v = all[static_cast<size_t>(i)];
            const double from = i * m_beats;
            if (v.empty()) continue;
            const bool last = i == m_bars - 1;
            const auto tone = [&](int k) { // up the chord and into the next octave
                const int n = static_cast<int>(v.size());
                return std::min(127, v[static_cast<size_t>(k % n)] + 12 * (k / n));
            };
            if (way == 0) { // two bars ask, two bars answer: the same rhythm, turned round
                static const double rhythm[] = {0.0, 0.75, 1.5, 2.5};
                static const int ask[] = {1, 2, 3, 2}, answer[] = {3, 2, 1, 0};
                const int* shape = i % 2 == 0 ? ask : answer;
                const int count = i % 4 == 3 || last ? 3 : 4; // room at the end of the phrase
                for (int k = 0; k < count; ++k)
                    if (rhythm[k] < m_beats) notes.push_back({from + rhythm[k], k == count - 1 ? std::max(0.25, m_beats - rhythm[k] - 0.5) : 0.6, tone(shape[k]), k == 0 ? 0.85f : 0.75f});
            } else if (way == 1) {
                static const int climb[] = {0, 1, 2, 3, 4, 3, 2, 1};
                int k = 0;
                for (double b : every(0.5, 0.0)) { notes.push_back({from + b, 0.45, tone(climb[k % 8]), k % 2 == 0 ? 0.8f : 0.65f}); ++k; }
            } else {
                const std::vector<int> tones = m_chords[static_cast<size_t>(i)].tones();
                notes.push_back({from, m_beats, nearestTo(m_request.center + 7, tones.size() > 1 ? tones[1] : tones[0]), 0.7f}); // its third: the note that tells the chord
            }
        }
        finish(way == 0 ? "Melody: a question and its answer" : way == 1 ? "Melody: up the chord and down again" : "Melody: long notes over the top", std::move(notes));
    }

    StartRequest m_request;
    double m_beats;
    int m_bars;
    std::vector<Chord> m_chords;
    std::vector<Idea> m_out;
};

} // namespace

std::vector<Idea> startIdeas(const StartRequest& request, const Harmony::HarmonyTimeline& harmony) {
    if (!(request.beatsPerBar >= 1.0)) return {};
    return Starter(request, harmony).write();
}

} // namespace Muse
} // namespace Audio
} // namespace Aestra

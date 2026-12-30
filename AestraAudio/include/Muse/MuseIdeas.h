// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// V83-MU1 (FD-63): the Muse Quiet idea engine. It reads every bar so far (which bars come back, and after how many),
// the harmony, and what the other sounds play, writes many candidates for the next bar out of the producer's own bars,
// scores them, and returns the best few that differ. Rules only: no learning, no randomness, no network. Pure data in,
// pure data out; it runs on demand on a non-real-time thread and never touches the project.
#pragma once

#include "Harmony/HarmonyAnalysis.h"

#include <array>
#include <string>
#include <vector>

namespace Aestra {
namespace Audio {
namespace Muse {

struct IdeaNote {
    double startBeat = 0.0;
    double durationBeats = 0.0;
    int pitch = 60;
    float velocity = 0.8f;
};

/// What was done to make an idea. Ideas shown together should be different things to try, not one thing three times.
enum class IdeaKind { Again, Mix, Move, Ending, Space, Fill, Ghost, Start, Phrase };
constexpr size_t kIdeaKinds = 9;

/// What the producer kept and what they passed over, by kind. It leans the order of the next ideas, and only a little:
/// every kind can still come up.
struct IdeaTaste {
    std::array<int, kIdeaKinds> kept{}, passed{};
    void keep(IdeaKind kind) { count(kept, kind); }
    void pass(IdeaKind kind) { count(passed, kind); }
    double lean(IdeaKind kind) const; ///< -0.15..0.15, 0 while nothing is known
    std::string toText() const;       ///< for the settings file
    static IdeaTaste fromText(const std::string& text); ///< anything that is not a taste gives an empty one

private:
    void count(std::array<int, kIdeaKinds>& in, IdeaKind kind);
};

struct Idea {
    std::string label;           // one short line a producer reads, e.g. "Answer bar 2, a step up"
    std::vector<IdeaNote> notes; // absolute beats, all inside [barStartBeat, barStartBeat + beatsPerBar)
    IdeaKind kind = IdeaKind::Again;
};

/// The bar Muse writes into: the first whole bar after the last note ends. -1 when there are no notes.
double nextBarStart(const std::vector<Harmony::HarmonyNote>& notes, double beatsPerBar);

/// Up to maxIdeas ideas for the bar starting at barStartBeat, best first. Deterministic: same input, same output.
/// Chords are answered with chords, a line with a line, and a part on one pitch (a drum) keeps its pitch and gets
/// rhythm ideas. @p others: what the other pitched sounds play, so an idea does not clash with them.
/// @p drum: the sound is one, so a single pitch is its hit and never a line that has yet to move.
/// Empty when there is nothing to answer (no notes before barStartBeat).
std::vector<Idea> nextBarIdeas(const std::vector<Harmony::HarmonyNote>& notes, const Harmony::HarmonyTimeline& harmony,
                               double beatsPerBar, double barStartBeat, int maxIdeas = 3,
                               const std::vector<Harmony::HarmonyNote>& others = {}, const IdeaTaste& taste = {}, bool drum = false);

/// The next two bars, and the next four, once at least as many are written: each bar is the best answer to the ones before
/// it, the new ones included. Empty for a shorter pattern.
std::vector<Idea> nextPhraseIdeas(const std::vector<Harmony::HarmonyNote>& notes, const Harmony::HarmonyTimeline& harmony,
                                  double beatsPerBar, double barStartBeat,
                                  const std::vector<Harmony::HarmonyNote>& others = {}, const IdeaTaste& taste = {}, bool drum = false);

/// What an empty sound could be asked to play.
enum class Part { Any, Kick, Snare, Hat, Percussion, Bass, Chords, Lead };

struct StartRequest {
    Part part = Part::Any;
    int bars = 1;
    double beatsPerBar = 4.0;
    int center = 60;           ///< pitched parts stay around here; a drum plays exactly this note
    std::vector<double> kicks; ///< beats the kick hits, so a bass can lock to it
};

/// Whole parts for a sound with no notes yet, over the chords the other sounds play. With no chords to go by they use
/// a common progression in the key, or in A minor when there is no key either. Deterministic.
std::vector<Idea> startIdeas(const StartRequest& request, const Harmony::HarmonyTimeline& harmony);

} // namespace Muse
} // namespace Audio
} // namespace Aestra

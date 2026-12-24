// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// RecordNotesTakeTest — a MIDI take becomes a clip where it was played, in one undo step (FD-114, record MIDI).
#include "Commands/RecordNotesTake.h"

#include <cmath>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace Aestra::Audio;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "  PASS " : "  FAIL ") << what << "\n";
    if (!ok) ++g_failures;
}
bool isClose(double a, double b) { return std::fabs(a - b) < 1e-6; }
MidiNote note(int pitch, double start, double length, uint64_t unit = 1) {
    MidiNote n;
    n.pitch = pitch;
    n.startBeat = start;
    n.durationBeats = length;
    n.velocity = 0.8f;
    n.unitId = unit;
    return n;
}
struct Song {
    std::shared_ptr<TrackManager> tm = std::make_shared<TrackManager>();
    std::vector<ClipInstance> clips() const {
        std::vector<ClipInstance> out;
        for (const auto* t : tm->getTracks())
            for (const auto& id : t->laneIds)
                if (const auto* lane = tm->getPlaylistModel().getLane(id)) out.insert(out.end(), lane->clips.begin(), lane->clips.end());
        return out;
    }
    const std::vector<MidiNote>& notes(const ClipInstance& c) const { return tm->getPatternManager().getPattern(c.patternId)->getMidiNotes(); }
};
} // namespace

int main() {
    std::cout << "[1] a take in the middle of the song\n";
    {
        Song s;
        const auto lane = recordNotesTake(*s.tm, {note(60, 9.5, 1), note(64, 12, 2.5)}, "Piano", 4);
        const auto clips = s.clips();
        check(lane.isValid() && clips.size() == 1, "makes one clip");
        if (clips.size() == 1) {
            check(isClose(clips[0].startBeat, 8) && isClose(clips[0].durationBeats, 8), "on whole bars around what was played");
            const auto& n = s.notes(clips[0]);
            check(n.size() == 2 && isClose(clips[0].startBeat + n[0].startBeat, 9.5) && isClose(clips[0].startBeat + n[1].startBeat, 12),
                  "and every note sounds where it was played");
        }
        const PatternID made = clips.empty() ? PatternID{} : clips[0].patternId;
        s.tm->getCommandHistory().undo();
        check(s.clips().empty() && s.tm->getTracks().empty() && !s.tm->getPatternManager().getPattern(made),
              "one undo takes back the clip, its track and its pattern");
        s.tm->getCommandHistory().redo();
        const auto again = s.clips();
        check(again.size() == 1 && s.tm->getPatternManager().getPattern(again[0].patternId) && s.notes(again[0]).size() == 2,
              "redo brings all of it back");
    }
    std::cout << "[2] where the next take goes\n";
    {
        Song s;
        const auto first = recordNotesTake(*s.tm, {note(60, 0, 1)}, "Piano", 4);
        const auto after = recordNotesTake(*s.tm, {note(60, 4, 1)}, "Piano", 4);
        check(after == first, "the same sound, further along: the same track");
        const auto over = recordNotesTake(*s.tm, {note(62, 1, 1)}, "Piano", 4);
        check(over.isValid() && over != first, "over what is there: a new track, nothing covered");
        const auto other = recordNotesTake(*s.tm, {note(36, 8, 1, 2)}, "Bass", 4);
        check(other.isValid() && other != first && other != over, "another sound: its own track");
        check(s.clips().size() == 4, "and every take is still there");
    }
    std::cout << "[3] with Punch\n";
    {
        Song s;
        recordNotesTake(*s.tm, {note(60, 3, 2), note(62, 4, 1), note(64, 7, 3), note(65, 8, 1)}, "Piano", 4, PunchWindow{4, 8});
        const auto clips = s.clips();
        check(clips.size() == 1 && isClose(clips[0].startBeat, 4) && isClose(clips[0].durationBeats, 4), "the clip is the punch");
        check(clips.size() == 1 && s.notes(clips[0]).size() == 2 && s.notes(clips[0])[0].pitch == 62, "only notes struck inside it are kept");
        check(clips.size() == 1 && s.notes(clips[0]).size() == 2 && isClose(s.notes(clips[0])[1].durationBeats, 1), "and they end with it");
    }
    std::cout << "[4] nothing played\n";
    {
        Song s;
        check(!recordNotesTake(*s.tm, {}, "Piano", 4).isValid() && s.clips().empty() && !s.tm->getCommandHistory().canUndo(),
              "no clip, no track and no undo step");
    }
    std::cout << (g_failures ? "[FAIL] RecordNotesTakeTest\n" : "[PASS] RecordNotesTakeTest\n");
    return g_failures ? 1 : 0;
}

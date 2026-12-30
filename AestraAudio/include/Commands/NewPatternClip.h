// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// Starting an idea on the timeline (owner, 29 Dec 2026): a double-click on empty grid makes a pattern there. Where it
// fits, which sound it starts with, and the one undoable step.

#include "Commands/ICommand.h"
#include "Models/PatternManager.h"
#include "Models/PlaylistModel.h"
#include "Models/UnitManager.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace Aestra {
namespace Audio {

/// The part of [from, to) around @p beat that no clip covers: Aestra never lays one clip on another by itself.
/// {beat, beat} when a clip is there.
inline std::pair<double, double> freeAround(const std::vector<ClipInstance>& clips, double beat, double from, double to) {
    for (const auto& clip : clips) {
        if (clip.startBeat <= beat && clip.endBeat() > beat) return {beat, beat};
        if (clip.endBeat() <= beat) from = std::max(from, clip.endBeat());
        else to = std::min(to, clip.startBeat);
    }
    return {from, std::max(from, to)};
}

/// The sound the lane plays nearest to @p beat, 0 when it plays none: a new pattern on the bass track starts as bass.
inline UnitID soundNear(const std::vector<ClipInstance>& clips, const PatternManager& patterns, const UnitManager& units,
                        double beat) {
    UnitID best = 0;
    double nearest = 0.0;
    for (const auto& clip : clips) {
        const auto* pattern = patterns.getPattern(clip.patternId);
        if (!pattern || !pattern->isMidi()) continue;
        const double away = clip.startBeat > beat ? clip.startBeat - beat : std::max(0.0, beat - clip.endBeat());
        if (best != 0 && away >= nearest) continue;
        for (const auto& note : std::get<MidiPayload>(pattern->payload).notes) {
            if (!units.getUnit(note.unitId)) continue;
            best = note.unitId;
            nearest = away;
            break;
        }
    }
    return best;
}

/// An empty pattern and the clip that plays it. Undo takes both away and keeps the pattern, so redo brings back the
/// same one (same id) with whatever was written in it.
class NewPatternClipCommand final : public ICommand {
public:
    NewPatternClipCommand(PatternManager& patterns, PlaylistModel& playlist, PlaylistLaneID lane, double startBeat,
                          double lengthBeats)
        : m_patterns(patterns), m_playlist(playlist), m_lane(lane) {
        m_clip.id = ClipInstanceID::generate();
        m_clip.startBeat = startBeat;
        m_clip.durationBeats = lengthBeats;
    }

    /// "Pattern 1", "Pattern 2", ...: the first one no pattern has.
    static std::string freeName(const PatternManager& patterns) {
        for (int n = 1;; ++n) {
            const std::string name = "Pattern " + std::to_string(n);
            bool taken = false;
            patterns.forEachPattern([&](const PatternSource& p) { taken = taken || p.name == name; });
            if (!taken) return name;
        }
    }

    void execute() override {
        if (m_executed || !m_playlist.getLane(m_lane) || !(m_clip.durationBeats > 0.0)) return;
        if (m_detached) {
            if (!m_patterns.reinsertPattern(m_detached)) return;
        } else {
            m_clip.name = freeName(m_patterns);
            m_clip.patternId = m_patterns.createMidiPattern(m_clip.name, m_clip.durationBeats, MidiPayload{});
            m_clip.sourceId = m_clip.patternId.value;
            // A size that was chosen: the first note must not turn it into the piano roll's usual two bars.
            m_patterns.getPattern(m_clip.patternId)->explicitLengthBeats = m_clip.durationBeats;
        }
        m_executed = m_playlist.addClip(m_lane, m_clip).isValid();
        if (!m_executed) m_detached = m_patterns.detachPattern(m_clip.patternId);
    }
    void undo() override {
        if (!m_executed) return;
        m_playlist.removeClip(m_clip.id);
        m_detached = m_patterns.detachPattern(m_clip.patternId);
        m_executed = false;
    }
    void redo() override { execute(); }

    std::string getName() const override { return "New Pattern"; }
    size_t getSizeInBytes() const override { return sizeof(*this); }
    bool changesProjectState() const override { return true; }
    bool wasApplied() const { return m_executed; }
    PatternID patternId() const { return m_executed ? m_clip.patternId : PatternID{}; }
    ClipInstanceID clipId() const { return m_executed ? m_clip.id : ClipInstanceID{}; }

private:
    PatternManager& m_patterns;
    PlaylistModel& m_playlist;
    PlaylistLaneID m_lane;
    ClipInstance m_clip;
    std::unique_ptr<PatternSource> m_detached;
    bool m_executed = false;
};

} // namespace Audio
} // namespace Aestra

// © 2027 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Split by sound (owner, 29 Dec 2026): every sound of a pattern gets a lane of its own inside the same track, named for
// the sound, wherever the song plays the pattern. One undo step. The sounds keep their mixer channels: a note plays its
// unit, and a unit its channel, whatever lane the clip lies on.
#pragma once

#include "Commands/AddClipCommand.h"
#include "Commands/AttachLaneToTrackCommand.h"
#include "Commands/ClonePatternCommand.h"
#include "Commands/CommandTransaction.h"
#include "Commands/CompStateCommand.h"
#include "Commands/CompSync.h"
#include "Commands/CreateLaneCommand.h"
#include "Commands/CreateTrackWithLaneCommand.h"
#include "Commands/EditPatternNotesCommand.h"
#include "Commands/RemoveClipCommand.h"
#include "Commands/SetLaneMuteSoloCommand.h"
#include "Models/TrackManager.h"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

namespace Aestra {
namespace Audio {

/// One sound a pattern plays.
struct PatternSound {
    UnitID unit = 0;
    std::string name;
};

/// The sounds of a pattern in the Arsenal's order. A note whose sound was deleted plays nothing and is not counted.
inline std::vector<PatternSound> soundsOf(TrackManager& manager, PatternID id) {
    std::vector<PatternSound> out;
    const PatternSource* pattern = manager.getPatternManager().getPattern(id);
    if (!pattern || !pattern->isMidi()) return out;
    const auto& notes = pattern->getMidiNotes();
    for (const UnitID unit : manager.getUnitManager().getAllUnitIDs()) {
        if (std::none_of(notes.begin(), notes.end(), [&](const MidiNote& n) { return n.unitId == unit; })) continue;
        const auto* info = manager.getUnitManager().getUnit(unit);
        if (info) out.push_back({unit, info->name});
    }
    return out;
}

/// Says which sound a lane is for, and takes that back on undo.
class SetLaneSoundCommand final : public ICommand {
public:
    SetLaneSoundCommand(PlaylistModel& playlist, PlaylistLaneID lane, UnitID unit, bool solo)
        : m_playlist(playlist), m_lane(lane), m_unit(unit), m_solo(solo) {}
    void execute() override { set(m_unit, m_solo); }
    void undo() override { set(0, false); }
    void redo() override { execute(); }
    std::string getName() const override { return "Name a sound's lane"; }
    size_t getSizeInBytes() const override { return sizeof(*this); }
    bool changesProjectState() const override { return true; }

private:
    void set(UnitID unit, bool solo) {
        if (auto* lane = m_playlist.getLane(m_lane)) {
            lane->soundUnit = unit;
            lane->solo = solo;
        }
    }
    PlaylistModel& m_playlist;
    PlaylistLaneID m_lane;
    UnitID m_unit;
    bool m_solo;
};

/// First and last in a step that moves clips between patterns: what plays is scheduled again after doing and undoing it.
class ReschedulePatternsCommand final : public ICommand {
public:
    explicit ReschedulePatternsCommand(TrackManager& manager) : m_manager(manager) {}
    void execute() override { refresh(); }
    void undo() override { refresh(); }
    void redo() override { refresh(); }
    std::string getName() const override { return "Reschedule"; }
    size_t getSizeInBytes() const override { return sizeof(*this); }
    bool changesProjectState() const override { return false; }

private:
    void refresh() {
        m_manager.requestAudioGraphRebuild(GraphDirtyReason::TimelineChanged);
        m_manager.refreshTimelinePatternInstances();
    }
    TrackManager& m_manager;
};

namespace SplitBySoundDetail {

/// Runs each command as it is made, and keeps them for the one undo step.
class Steps {
public:
    template <class Command, class... Args> std::shared_ptr<Command> run(Args&&... args) {
        auto command = std::make_shared<Command>(std::forward<Args>(args)...);
        command->execute();
        m_done.push_back(command);
        return command;
    }
    void keep(std::shared_ptr<ICommand> done) { m_done.push_back(std::move(done)); }
    void undo() {
        for (auto it = m_done.rbegin(); it != m_done.rend(); ++it) (*it)->undo();
        m_done.clear();
    }
    bool commit(TrackManager& manager, const std::string& name) {
        auto step = std::make_shared<CommandTransaction>(name);
        for (const auto& command : m_done) step->add(command);
        step->markExecuted();
        if (manager.getCommandHistory().pushExecuted(step)) return true;
        undo();
        return false;
    }

private:
    std::vector<std::shared_ptr<ICommand>> m_done;
};

inline bool hasRoom(const PlaylistLane& lane, const ClipInstance& clip) {
    constexpr double kTouching = 1.0e-6;
    return std::none_of(lane.clips.begin(), lane.clips.end(), [&](const ClipInstance& other) {
        return other.startBeat < clip.endBeat() - kTouching && clip.startBeat < other.endBeat() - kTouching;
    });
}

/// The track's lane for a sound with room for the clip: one it has already, else a new one.
inline PlaylistLaneID laneFor(TrackManager& manager, Steps& steps, uint64_t trackId, const PatternSound& sound,
                              const ClipInstance& clip, bool solo) {
    auto& playlist = manager.getPlaylistModel();
    const Track* track = manager.getTrack(trackId);
    if (!track) return {};
    for (const auto& id : track->laneIds)
        if (const auto* lane = playlist.getLane(id); lane && lane->soundUnit == sound.unit && hasRoom(*lane, clip)) return id;
    const PlaylistLaneID id = steps.run<CreateLaneCommand>(playlist, sound.name)->getLaneId();
    if (!id.isValid()) return {};
    steps.run<AttachLaneToTrackCommand>(manager, trackId, id);
    steps.run<SetLaneSoundCommand>(playlist, id, sound.unit, solo);
    return id;
}

/// One pattern's part of splitBySound: its steps go into @p steps. False when it could not be done whole.
inline bool splitOne(TrackManager& manager, Steps& steps, PatternID source, const std::vector<UnitID>& only, PlaylistLaneID& first) {
    auto& playlist = manager.getPlaylistModel();
    auto& patterns = manager.getPatternManager();
    std::vector<PatternSound> sounds = soundsOf(manager, source);
    const size_t all = sounds.size();
    if (!only.empty())
        sounds.erase(std::remove_if(sounds.begin(), sounds.end(),
                                    [&](const PatternSound& s) { return std::find(only.begin(), only.end(), s.unit) == only.end(); }),
                     sounds.end());
    if (sounds.empty()) return true;
    const bool everySound = sounds.size() == all;

    struct Played {
        uint64_t track = 0;
        PlaylistLaneID lane;
        ClipInstance clip;
    };
    std::vector<Played> played;
    playlist.withLanes([&](const auto& lanes) {
        for (const auto& lane : lanes)
            for (const auto& clip : lane.clips)
                if (clip.patternId == source && lane.trackId != 0) played.push_back({lane.trackId, lane.id, clip});
        return 0;
    });
    if (played.empty()) return true;

    // A pattern for each sound: the whole pattern with the other sounds' notes taken out, so length and swing stay.
    const std::vector<MidiNote> before = patterns.getPattern(source)->getMidiNotes();
    std::vector<PatternID> parts;
    for (const auto& sound : sounds) {
        const PatternID part = steps.run<ClonePatternCommand>(patterns, source)->getClonedPatternId();
        patterns.applyPatch(part, [&](PatternSource& p) {
            auto& notes = p.getMidiNotes();
            notes.erase(std::remove_if(notes.begin(), notes.end(), [&](const MidiNote& n) { return n.unitId != sound.unit; }), notes.end());
            p.name = sound.name;
            p.copiedFrom = PatternID{}; // an idea of its own in the Patterns list, not a version of the whole
            p.splitFrom = source;
        });
        parts.push_back(part);
    }
    if (!everySound) {
        std::vector<MidiNote> rest = before;
        rest.erase(std::remove_if(rest.begin(), rest.end(),
                                  [&](const MidiNote& n) {
                                      return std::any_of(sounds.begin(), sounds.end(), [&](const PatternSound& s) { return s.unit == n.unitId; });
                                  }),
                   rest.end());
        patterns.applyPatch(source, [&](PatternSource& p) { p.getMidiNotes() = rest; });
        steps.keep(std::make_shared<EditPatternNotesCommand>(patterns, source, before, rest, "Split Notes"));
    }

    bool failed = false;
    std::vector<uint64_t> tracks;
    for (const auto& p : played)
        if (std::find(tracks.begin(), tracks.end(), p.track) == tracks.end()) tracks.push_back(p.track);
    for (const uint64_t trackId : tracks) {
        const Track* track = manager.getTrack(trackId);
        if (!track) continue;
        const PlaylistLaneID head = track->primaryLaneId();
        const bool comped = track->compLaneId.isValid();
        // A track that plays picked takes stays as it is: its split goes on a track of its own, with what was heard.
        uint64_t target = trackId;
        if (comped) {
            const auto* headLane = playlist.getLane(head);
            const bool muted = headLane && headLane->muted, solo = headLane && headLane->solo;
            auto made = steps.run<CreateTrackWithLaneCommand>(manager, patterns.getPattern(source)->name);
            target = made->getTrackId();
            if (auto* lane = playlist.getLane(made->getLaneId())) {
                if (muted) steps.run<SetLaneMuteSoloCommand>(manager, lane->id, LaneFlag::Mute, true);
                if (solo) steps.run<SetLaneMuteSoloCommand>(manager, lane->id, LaneFlag::Solo, true);
            }
        }
        for (const auto& p : played) {
            if (p.track != trackId || (comped && p.lane != head)) continue;
            const auto* lane = playlist.getLane(p.lane);
            // The track's own M and S cover its sounds (PlaylistModel::isLaneMuted). Another lane's go along.
            const bool other = p.lane != head;
            const bool silent = other && lane && lane->muted, solo = other && lane && lane->solo;
            for (size_t i = 0; i < sounds.size(); ++i) {
                ClipInstance clip = p.clip;
                clip.id = ClipInstanceID::generate();
                clip.patternId = parts[i];
                if (clip.sourceId == source.value) clip.sourceId = parts[i].value;
                clip.name.clear(); // it shows its pattern's: the sound
                clip.edits.muted = clip.edits.muted || silent;
                const PlaylistLaneID to = laneFor(manager, steps, target, sounds[i], clip, solo);
                if (!to.isValid()) {
                    failed = true;
                    continue;
                }
                steps.run<AddClipCommand>(playlist, to, clip);
                if (!first.isValid()) first = to;
            }
        }
        if (!everySound) continue;
        const CompSnapshot compBefore = comped ? captureComp(playlist, *manager.getTrack(trackId)) : CompSnapshot{};
        for (const auto& p : played)
            if (p.track == trackId && !(comped && p.lane == head)) steps.run<RemoveClipCommand>(playlist, p.clip.id);
        if (comped) {
            Track& picked = *manager.getTrack(trackId);
            rebuildComp(playlist, picked);
            steps.keep(std::make_shared<CompStateCommand>(playlist, manager, trackId, compBefore, captureComp(playlist, picked)));
        }
    }
    return !failed;
}

} // namespace SplitBySoundDetail

/// Splits the sounds @p only names (empty: all of them) out of patterns, everywhere the song plays them. Split all, and
/// a pattern stays in the Patterns list as it was, out of the song. Split some, and it keeps the others and plays on.
/// Of several patterns, one that plays a single sound goes to that sound's lane too. One undo step for all of them.
/// Returns the first lane made or filled, or an invalid id when nothing changed.
inline PlaylistLaneID splitBySound(TrackManager& manager, const std::vector<PatternID>& sources, const std::vector<UnitID>& only = {}) {
    using namespace SplitBySoundDetail;
    if (std::none_of(sources.begin(), sources.end(), [&](PatternID id) { return soundsOf(manager, id).size() > 1; })) return {};
    Steps steps;
    steps.run<ReschedulePatternsCommand>(manager);
    PlaylistLaneID first;
    bool done = true;
    for (const PatternID source : sources) {
        const PatternSource* pattern = manager.getPatternManager().getPattern(source);
        if (pattern && pattern->splitFrom.isValid() && soundsOf(manager, source).size() < 2) continue; // on its lane already
        done = done && splitOne(manager, steps, source, only, first);
    }
    steps.run<ReschedulePatternsCommand>(manager);
    if (!done || !first.isValid()) {
        steps.undo();
        return {};
    }
    return steps.commit(manager, only.empty() ? "Split by Sound" : "Split One Sound Out") ? first : PlaylistLaneID{};
}
inline PlaylistLaneID splitBySound(TrackManager& manager, PatternID source, const std::vector<UnitID>& only = {}) {
    return splitBySound(manager, std::vector<PatternID>{source}, only);
}

} // namespace Audio
} // namespace Aestra

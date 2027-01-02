// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// "Place in timeline" (the Arsenal's header button and the pattern list): put the active pattern into the arrangement as one clip,
// where Models/PatternPlacement.h says. Kept out of AestraContent.cpp, which is at its size pin.
#include "AestraContent.h"
#include "Playback/PlaybackContextController.h"
#include "Commands/AddClipCommand.h"
#include "Commands/CommandTransaction.h"
#include "Commands/CreateTrackWithLaneCommand.h"
#include "Models/PatternPlacement.h"
#include "TrackManager.h"
#include "TrackManagerUI.h"

#include <cmath>
#include <string>
#include <vector>

using namespace Aestra;
using namespace Aestra::Audio;

void AestraContent::placePatternInTimeline(PatternID pid) {
    if (!m_trackManager || !pid.isValid())
        return;
    auto& tm = *m_trackManager;
    auto& playlist = tm.getPlaylistModel();
    const auto* pattern = tm.getPatternManager().getPattern(pid);
    if (!pattern)
        return;

    // Where the arrangement stands: every clip, with its lane's place in the list.
    // Lane ids and clip data are copied out; track lookups happen after the lanes are released.
    std::vector<PlacedClip> clips;
    std::vector<PlaylistLaneID> laneIds;
    std::vector<std::vector<uint64_t>> lanePatternIds;
    playlist.withLanes([&](const auto& lanes) {
        for (size_t i = 0; i < lanes.size(); ++i) {
            laneIds.push_back(lanes[i].id);
            std::vector<uint64_t> patternsOnLane;
            for (const auto& c : lanes[i].clips) {
                clips.push_back({static_cast<int>(i), c.startBeat, c.startBeat + c.durationBeats, c.patternId.value});
                patternsOnLane.push_back(c.patternId.value);
            }
            lanePatternIds.push_back(std::move(patternsOnLane));
        }
        return 0;
    });

    // A lane can take a pattern only when it is the track's only lane, the track has no comp and no
    // take lanes, and nothing on the lane is an audio pattern. Everything else is left alone.
    std::vector<bool> laneEligible(laneIds.size(), false);
    for (size_t i = 0; i < laneIds.size(); ++i) {
        const PlaylistLaneID laneId = laneIds[i];
        const Track* track = tm.getTrackForLane(laneId);
        if (!track)
            continue;
        if (track->primaryLaneId() != laneId)
            continue;
        if (track->compLaneId.isValid())
            continue;
        if (track->laneIds.size() != 1)
            continue;
        bool hasAudio = false;
        for (uint64_t clipPatternId : lanePatternIds[i]) {
            const PatternSource* clipPattern = tm.getPatternManager().getPattern(PatternID{clipPatternId});
            if (clipPattern && clipPattern->isAudio()) {
                hasAudio = true;
                break;
            }
        }
        if (hasAudio)
            continue;
        laneEligible[i] = true;
    }

    const double beatsPerBar = static_cast<double>(tm.getTimelineClock().getBeatsPerBar());
    const PlacementTarget target =
        planPlacement(clips, static_cast<int>(laneIds.size()), laneEligible, pid.value, pattern->lengthBeats, beatsPerBar);

    // A new lane and its clip are one undo step, like a drop (the lane is part of the edit).
    std::shared_ptr<CreateTrackWithLaneCommand> laneCommand;
    PlaylistLaneID laneId;
    std::string trackName = "new track";
    if (target.lane >= 0) {
        laneId = laneIds[static_cast<size_t>(target.lane)];
        if (const Track* track = tm.getTrackForLane(laneId))
            trackName = track->name;
    } else {
        laneCommand =
            std::make_shared<CreateTrackWithLaneCommand>(tm, pattern->name.empty() ? "Pattern" : pattern->name);
        laneCommand->execute();
        laneId = laneCommand->getLaneId();
        if (!laneId.isValid()) {
            showToast("Could not make a track for the pattern");
            return;
        }
    }

    ClipInstance clip;
    clip.id = ClipInstanceID::generate();
    clip.startBeat = target.startBeat;
    clip.durationBeats = pattern->lengthBeats;
    clip.patternId = pid;
    clip.sourceId = pid.value;
    auto add = std::make_shared<AddClipCommand>(playlist, laneId, clip);
    add->execute();
    if (!playlist.getClip(clip.id)) {
        if (laneCommand)
            laneCommand->undo();
        showToast("Could not place the pattern");
        return;
    }
    auto transaction = std::make_shared<CommandTransaction>("Place Pattern in Timeline");
    if (laneCommand)
        transaction->add(laneCommand);
    transaction->add(add);
    transaction->markExecuted();
    tm.getCommandHistory().pushExecuted(transaction);

    tm.refreshTimelinePatternInstances(); // a clip added while playing must be scheduled
    if (m_trackManagerUI) {
        m_trackManagerUI->showPlacedClip(laneId, target.startBeat, pattern->lengthBeats);
    }
    setDirty(true);
    const int bar = static_cast<int>(std::floor(target.startBeat / std::max(beatsPerBar, 1.0))) + 1;
    showToast("Placed " + (pattern->name.empty() ? std::string("pattern") : pattern->name) + " at bar " +
              std::to_string(bar) + " on " + trackName);
}

double AestraContent::songPosition() const {
    return m_playbackContext ? m_playbackContext->songPosition() : m_trackManager ? m_trackManager->getPosition() : 0.0;
}

// Another project is open, its own playhead already set. What was remembered belongs to the one before.
void AestraContent::adoptProjectPosition() {
    if (!m_trackManager) return;
    if (!m_playbackContext) return;
    m_playbackContext->setSongPosition(m_trackManager->getPosition());
    m_playbackContext->clearArsenalCue();
    if (m_playbackContext->onPatternClock() && !m_trackManager->isPlaying()) m_playbackContext->parkAtArsenalCue();
}

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// ClipFollowsTrackTest — an audio clip plays through the track it is on (owner, 22 Dec 2026), unless its producer
// routed it somewhere else. Moving one of several linked clips must not take the others with it, and undo and redo
// must land on the same routing, even when redo makes the track again.
#include "Commands/ClipFollowsTrackCommand.h"
#include "Commands/ClipPlacement.h"
#include "Commands/CreateTrackWithLaneCommand.h"
#include "Commands/MacroCommand.h"
#include "Commands/MoveClipCommand.h"
#include "Models/TrackManager.h"

#include <iostream>
#include <memory>
#include <string>

using namespace Aestra::Audio;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "PASS: " : "FAIL: ") << what << "\n";
    failures += ok ? 0 : 1;
}

struct Session {
    std::shared_ptr<TrackManager> owner = std::make_shared<TrackManager>();
    TrackManager& tm = *owner;
    PlaylistModel& pl = tm.getPlaylistModel();
    PlaylistLaneID one = addTrack("One"), two = addTrack("Two");

    PlaylistLaneID addTrack(const std::string& name) {
        CreateTrackWithLaneCommand cmd(tm, name);
        cmd.execute();
        return cmd.getLaneId();
    }
    uint32_t channelOf(PlaylistLaneID lane) { return tm.resolveLaneChannelId(lane); }
    PatternID sound(uint32_t channel) {
        const PatternID id = tm.getPatternManager().createAudioPattern("snd", 4.0, AudioSlicePayload{});
        tm.getPatternManager().setPatternMixerChannel(id, channel);
        return id;
    }
    ClipInstanceID clip(PatternID sound, PlaylistLaneID lane, double beat) {
        ClipInstance c;
        c.id = ClipInstanceID::generate();
        c.patternId = sound;
        c.sourceId = sound.value;
        c.startBeat = beat;
        c.durationBeats = 4.0;
        pl.addClip(lane, c);
        return c.id;
    }
    uint32_t playsThrough(ClipInstanceID id) {
        return tm.getPatternManager().getPattern(pl.getClip(id)->patternId)->getMixerChannelId();
    }
    void move(std::vector<ClipInstanceID> ids, PlaylistLaneID to) {
        auto macro = std::make_shared<MacroCommand>("Move Clips");
        std::vector<ClipFollowsTrackCommand::Landed> landed;
        for (const auto& id : ids) {
            landed.push_back({id, pl.findClipLane(id)});
            macro->addCommand(std::make_shared<MoveClipCommand>(pl, id, pl.getClip(id)->startBeat, to));
        }
        macro->addCommand(std::make_shared<ClipFollowsTrackCommand>(tm, landed));
        tm.getCommandHistory().pushAndExecute(macro);
    }
    void undo() { tm.getCommandHistory().undo(); }
    void redo() { tm.getCommandHistory().redo(); }
};
} // namespace

int main() {
    {
        Session s;
        const auto a = s.clip(s.sound(s.channelOf(s.one)), s.one, 0.0);
        s.move({a}, s.two);
        check(s.playsThrough(a) == s.channelOf(s.two), "a moved clip plays through its new track");
        s.undo();
        check(s.playsThrough(a) == s.channelOf(s.one), "undo gives it back to the old one");
        s.redo();
        check(s.playsThrough(a) == s.channelOf(s.two), "redo moves the sound again");
    }
    {
        Session s;
        const uint32_t bus = s.tm.addChannel("Bus")->getChannelId();
        const auto routed = s.clip(s.sound(bus), s.one, 0.0);
        const auto master = s.clip(s.sound(0), s.one, 8.0);
        s.move({routed, master}, s.two);
        check(s.playsThrough(routed) == bus, "a clip its producer routed keeps that route");
        check(s.playsThrough(master) == 0, "a clip playing into Master stays there");
    }
    {
        Session s;
        const auto snd = s.sound(s.channelOf(s.one));
        const auto a = s.clip(snd, s.one, 0.0), b = s.clip(snd, s.one, 8.0), stays = s.clip(snd, s.one, 16.0);
        s.move({a, b}, s.two);
        check(s.playsThrough(a) == s.channelOf(s.two), "a linked clip that moved plays through its new track");
        check(s.playsThrough(stays) == s.channelOf(s.one), "the linked clip left behind stays on its track");
        const auto copy = s.pl.getClip(a)->patternId;
        check(copy == s.pl.getClip(b)->patternId, "linked clips moved together stay linked");
        s.undo();
        check(s.pl.getClip(a)->patternId == snd && s.pl.getClip(b)->patternId == snd, "undo links them all again");
        check(s.tm.getPatternManager().getPattern(copy) == nullptr, "undo leaves no spare copy behind");
        s.redo();
        check(s.pl.getClip(a)->patternId == copy, "redo brings back the same copy");
        check(s.playsThrough(a) == s.channelOf(s.two), "...on the new track");
        s.move({stays}, s.two);
        check(s.pl.getClip(stays)->patternId == snd && s.playsThrough(stays) == s.channelOf(s.two),
              "the last clip of a sound takes the sound itself, with no copy");
    }
    {
        Session s; // the browser's way in, onto a track made for it
        ClipInstance c;
        c.id = ClipInstanceID::generate();
        c.patternId = s.sound(0);
        c.sourceId = c.patternId.value;
        c.durationBeats = 4.0;
        check(placeClipAsOneUndoStep(s.tm, PlaylistLaneID{}, c, "New", "Add"), "new audio is placed");
        const auto home = [&] { return s.channelOf(s.pl.findClipLane(c.id)); };
        check(home() != 0 && s.playsThrough(c.id) == home(), "new audio plays through the track made for it");
        s.undo();
        check(s.pl.getClip(c.id) == nullptr, "undo takes it out");
        s.redo();
        check(s.pl.getClip(c.id) && home() != 0 && s.playsThrough(c.id) == home(),
              "redo makes the track again and the audio is on it");
    }
    return failures ? 1 : 0;
}

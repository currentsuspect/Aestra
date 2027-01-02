// © 2027 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// ClipUndoKeepsLengthTest: undo and redo give a clip back its own length (AUD-07), whatever its Speed, its Pitch and
// the song's tempo by then. Split then undo left a clip's seconds without its speed: it looked right until the song was
// reopened or its tempo changed, and then it was half or twice as long. And a clip kept from before a tempo change came
// back with the beats it had at the old one, so it was cut short.
//
// A tempo change is not an undo step, so for each edit: edit + tempo + undo must equal the tempo change alone, and
// redo after that must equal edit + tempo.

#include "Commands/AddClipCommand.h"
#include "Commands/ClipToolEdits.h"
#include "Commands/DeleteLaneCommand.h"
#include "Commands/FollowTempoCommand.h"
#include "Commands/PasteTimeCommand.h"
#include "Commands/RemoveClipCommand.h"
#include "Commands/SplitClipCommand.h"
#include "Commands/TrimClipCommand.h"
#include "GoldenAudio/GoldenAudioHarness.h"
#include "Models/PlaylistModel.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

using namespace Aestra::Audio;
using namespace GoldenAudio;

namespace {
int g_checks = 0;
int g_failures = 0;

using Clips = std::vector<ClipInstance>;
using Session = std::shared_ptr<TrackManager>;

struct Sound {
    std::string name;
    float speed = 1.0f;
    float pitch = 0.0f;
    bool follow = false;
};

// An 8-beat audio clip at beat 4, 120 BPM, reading from 1 s into a long recording.
Session makeSession(const Sound& sound) {
    const SessionConfig cfg;
    auto tm = std::make_shared<TrackManager>();
    tm->setOutputSampleRate(static_cast<double>(cfg.sampleRate));
    auto& model = tm->getPlaylistModel();
    model.setBPM(120.0);
    const uint32_t frames = static_cast<uint32_t>(cfg.sampleRate) * 12;
    addAudioTrackAtBeat(*tm, "ClipUndo", std::vector<float>(static_cast<size_t>(frames) * cfg.channels, 0.1f), frames, cfg,
                        3.0);
    const ClipInstanceID id = model.getLane(model.getLaneId(0))->clips.front().id;
    TrimClipCommand(model, id, 4.0, 12.0).execute();
    ClipEdits edits;
    edits.playbackRate = sound.speed;
    edits.pitchSemitones = sound.pitch;
    edits.followTempo = sound.follow;
    edits.tempoBpm = 120.0f;
    edits.fadeOutBeats = 0.25f;
    model.setClipEdits(id, edits);
    model.setBPM(120.0); // what opening the song does
    return tm;
}

ClipInstanceID clipId(const Session& tm) {
    auto& model = tm->getPlaylistModel();
    return model.getLane(model.getLaneId(0))->clips.front().id;
}

Clips clipsOf(const Session& tm) {
    Clips clips;
    tm->getPlaylistModel().forEachClip([&](const ClipInstance& c) { clips.push_back(c); });
    std::sort(clips.begin(), clips.end(), [](const auto& a, const auto& b) { return a.startBeat < b.startBeat; });
    return clips;
}

std::string text(const Clips& clips) {
    std::string out;
    for (const auto& c : clips) {
        out += " [" + std::to_string(c.startBeat) + " +" + std::to_string(c.durationBeats) + " beats, " +
               std::to_string(c.durationSeconds) + " s from " + std::to_string(c.sourceOffsetSeconds) + " s]";
    }
    return out.empty() ? " nothing" : out;
}

bool same(const Clips& a, const Clips& b) {
    const auto close = [](double x, double y) { return std::abs(x - y) < 1e-5; };
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [&](const auto& x, const auto& y) {
               return close(x.startBeat, y.startBeat) && close(x.durationBeats, y.durationBeats) &&
                      close(x.durationSeconds, y.durationSeconds) &&
                      close(x.sourceOffsetSeconds, y.sourceOffsetSeconds) && x.edits == y.edits;
           });
}

void expect(const Session& tm, const Clips& wanted, const std::string& what) {
    ++g_checks;
    const Clips now = clipsOf(tm);
    tm->getPlaylistModel().setBPM(tm->getPlaylistModel().getBPM()); // what reopening the song does
    const Clips reopened = clipsOf(tm);
    if (same(now, wanted) && same(reopened, wanted))
        return;
    ++g_failures;
    std::cout << "FAIL: " << what << "\n   wanted  " << text(wanted) << "\n   got     " << text(now)
              << "\n   reopened" << text(reopened) << "\n";
}

struct Edit {
    std::string name;
    std::function<void(const Session&)> run;
    std::function<bool(const Sound&)> changes = [](const Sound&) { return true; }; // false: nothing to do on this clip
};

template <typename Command, typename... Args> void push(const Session& tm, Args&&... args) {
    tm->getCommandHistory().pushAndExecute(std::make_shared<Command>(std::forward<Args>(args)...));
}

const std::vector<Edit> kEdits = {
    {"Split", [](const Session& s) { push<SplitClipCommand>(s, s->getPlaylistModel(), clipId(s), 7.0); }},
    {"Trim the end", [](const Session& s) { push<TrimClipCommand>(s, s->getPlaylistModel(), clipId(s), -1.0, 9.0); }},
    {"Trim the start", [](const Session& s) { push<TrimClipCommand>(s, s->getPlaylistModel(), clipId(s), 6.0, -1.0); }},
    {"Delete", [](const Session& s) { push<RemoveClipCommand>(s, s->getPlaylistModel(), clipId(s)); }},
    {"Delete the lane", [](const Session& s) { push<DeleteLaneCommand>(s, *s, s->getPlaylistModel().getLaneId(0)); }},
    {"Stretch", [](const Session& s) { ClipTools::stretchClip(*s, clipId(s), false, 16.0, false); }},
    {"Follow tempo", [](const Session& s) { setClipFollowsTempo(*s, clipId(s), true); },
     [](const Sound& sound) { return !sound.follow; }},
    {"Stop following tempo", [](const Session& s) { setClipFollowsTempo(*s, clipId(s), false); },
     [](const Sound& sound) { return sound.follow; }},
    {"Add",
     [](const Session& s) {
         auto& model = s->getPlaylistModel();
         ClipInstance clip = clipsOf(s).front();
         clip.id = ClipInstanceID::generate();
         clip.startBeat = 64.0;
         clip.atBpm = 0.0; // as a new clip is
         push<AddClipCommand>(s, model, model.getLaneId(0), clip);
     }},
    {"Paste time", [](const Session& s) { push<PasteTimeCommand>(s, *s, copyTime(*s, 5.0, 9.0), 64.0); }},
};

const std::vector<Sound> kSounds = {
    {"plain"},          {"Speed 0.5", 0.5f}, {"Speed 2", 2.0f}, {"Pitch +7", 1.0f, 7.0f}, {"Speed 1.5, Pitch -5", 1.5f, -5.0f},
    {"follows tempo", 1.0f, 0.0f, true},
};

void checkEdit(const Edit& edit, const Sound& sound) {
    for (const double tempo : {120.0, 240.0, 60.0, 93.0}) {
        const std::string what = edit.name + ", " + sound.name + ", tempo to " + std::to_string(static_cast<int>(tempo));
        auto untouched = makeSession(sound);
        untouched->getPlaylistModel().setBPM(tempo);
        auto edited = makeSession(sound);
        edit.run(edited);
        edited->getPlaylistModel().setBPM(tempo);

        auto tm = makeSession(sound);
        edit.run(tm);
        if (!tm->getCommandHistory().canUndo()) {
            ++g_checks;
            ++g_failures;
            std::cout << "FAIL: " << what << ": the edit did nothing\n";
            return;
        }
        tm->getPlaylistModel().setBPM(tempo);
        tm->getCommandHistory().undo();
        expect(tm, clipsOf(untouched), what + ": undo");
        tm->getCommandHistory().redo();
        expect(tm, clipsOf(edited), what + ": redo");

        // The tempo changes while the edit is undone.
        auto between = makeSession(sound);
        edit.run(between);
        between->getCommandHistory().undo();
        between->getPlaylistModel().setBPM(tempo);
        between->getCommandHistory().redo();
        expect(between, clipsOf(edited), what + ": undo, tempo, redo");
    }
}

// Time copied at one tempo and pasted at another: audio keeps its time, and still ends where the copied stretch does,
// so it never runs into the clip after it.
void checkPasteAfterTempo(const Sound& sound) {
    for (const double tempo : {120.0, 240.0, 60.0, 93.0}) {
        const std::string what =
            "Copy time, " + sound.name + ", tempo to " + std::to_string(static_cast<int>(tempo)) + ", paste";
        auto tm = makeSession(sound);
        const TimeCopy copy = copyTime(*tm, 5.0, 9.0); // 4 beats, from 1 beat into the clip
        const ClipInstance copied = copy.pieces.front().clip;
        tm->getPlaylistModel().setBPM(tempo);
        Clips wanted = clipsOf(tm);
        push<PasteTimeCommand>(tm, *tm, copy, 64.0);

        ClipInstance pasted = copied;
        pasted.edits = wanted.front().edits; // a following clip reads faster at a faster tempo
        pasted.edits.fadeInBeats = pasted.edits.fadeOutBeats = 0.0f;
        const double speed = pasted.edits.effectiveVarispeed();
        const double beats = sound.follow ? 4.0 : std::min(4.0, 4.0 * tempo / 120.0);
        pasted.startBeat = 64.0;
        pasted.durationBeats = beats;
        pasted.durationSeconds = beats * 60.0 / tempo / speed;
        wanted.push_back(pasted);
        expect(tm, wanted, what);
    }
}
} // namespace

int main() {
    for (const auto& edit : kEdits)
        for (const auto& sound : kSounds)
            if (edit.changes(sound))
                checkEdit(edit, sound);
    for (const auto& sound : kSounds)
        checkPasteAfterTempo(sound);
    std::cout << g_checks - g_failures << " of " << g_checks << " passed\n";
    return g_failures == 0 ? 0 : 1;
}

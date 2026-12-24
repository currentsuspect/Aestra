// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// ClipToolsTest: what the timeline's Stretch, Slip and Brush tools do to a clip, measured in what the engine plays.

#include "GoldenAudio/GoldenAudioHarness.h"
#include "Commands/ClipToolEdits.h"

#include <cmath>
#include <iostream>

using namespace Aestra::Audio;
using namespace GoldenAudio;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "PASS: " : "FAIL: ") << what << std::endl;
    if (!ok) ++g_failures;
}
bool isNear(double a, double b, double by) { return std::abs(a - b) <= by; }

constexpr double kRate = 48000.0;
constexpr double kPi = 3.14159265358979323846;

// Eight beats at 100 BPM: a click on every beat over a steady quiet 440 Hz tone, or only one of the two.
std::vector<float> loopAt100(bool clicks, bool tone) {
    const size_t beat = static_cast<size_t>(kRate * 0.6);
    std::vector<float> audio(beat * 8 * 2, 0.0f);
    for (size_t f = 0; f < audio.size() / 2; ++f) {
        float v = tone ? 0.25f * static_cast<float>(std::sin(2.0 * kPi * 440.0 * static_cast<double>(f) / kRate)) : 0.0f;
        const size_t in = f % beat;
        if (clicks && in < 480)
            v += 0.8f * static_cast<float>(std::exp(-static_cast<double>(in) / 90.0) *
                                           std::sin(2.0 * kPi * 1500.0 * static_cast<double>(in) / kRate));
        audio[f * 2] = audio[f * 2 + 1] = v;
    }
    return audio;
}

struct Song {
    SessionConfig cfg;
    std::shared_ptr<TrackManager> tm = std::make_shared<TrackManager>();
    ClipInstanceID id;
    Song(const std::vector<float>& audio, bool follow, double bpm) {
        cfg.bpm = 100.0f;
        tm->setOutputSampleRate(kRate);
        tm->getPlaylistModel().setBPM(100.0);
        const uint32_t frames = static_cast<uint32_t>(audio.size() / 2);
        addAudioTrack(*tm, "Loop", audio, frames, cfg);
        auto& model = tm->getPlaylistModel();
        ClipEdits edits = clip().edits;
        id = clip().id;
        edits.tempoBpm = 100.0f;
        edits.followTempo = follow;
        model.setClipEdits(id, edits);
        model.setBPM(bpm);
    }
    const ClipInstance& clip() { return tm->getPlaylistModel().getLane(tm->getPlaylistModel().getLaneId(0))->clips.front(); }
    std::vector<float> play(double seconds, bool wait = true) {
        if (wait) tm->waitForClipStretches();
        AudioEngine engine;
        cfg.bpm = static_cast<float>(tm->getPlaylistModel().getBPM());
        prepareEngine(engine, tm, cfg);
        engine.setTransportPlaying(true);
        return renderBlocks(engine, static_cast<uint64_t>(seconds * kRate), cfg);
    }
};

// The loudest sample near beat @p n, in milliseconds from where that beat is.
double clickOffMs(const std::vector<float>& out, double beatSeconds, int n) {
    const long centre = std::lround(n * beatSeconds * kRate), reach = std::lround(0.12 * kRate);
    long at = centre;
    float best = 0.0f;
    for (long f = std::max(0L, centre - reach); f < centre + reach && f * 2 < static_cast<long>(out.size()); ++f)
        if (std::abs(out[static_cast<size_t>(f) * 2]) > best) {
            best = std::abs(out[static_cast<size_t>(f) * 2]);
            at = f;
        }
    return best < 0.02f ? 1e9 : 1000.0 * static_cast<double>(at - centre) / kRate;
}

// Pitch by counting upward crossings between two moments.
double pitchHz(const std::vector<float>& out, double from, double to) {
    int crossings = 0;
    for (size_t f = static_cast<size_t>(from * kRate) + 1; f < static_cast<size_t>(to * kRate) && f * 2 < out.size(); ++f)
        crossings += out[(f - 1) * 2] < 0.0f && out[f * 2] >= 0.0f;
    return crossings / (to - from);
}
} // namespace

int main() {
    const auto worstClick = [](const std::vector<float>& heard, double beatSeconds, int from, int to) {
        double worst = 0.0;
        for (int n = from; n < to; ++n) worst = std::max(worst, std::abs(clickOffMs(heard, beatSeconds, n)));
        return worst;
    };
    {
        // Eight beats dragged out to ten at 100 BPM: each beat of the recording now lasts 0.75 s.
        Song clicks(loopAt100(true, false), false, 100.0);
        check(ClipTools::stretchClip(*clicks.tm, clicks.id, false, 10.0, true), "Stretch: the end is dragged from 8 to 10");
        check(isNear(clicks.clip().durationBeats, 10.0, 1e-4) && clicks.clip().startBeat == 0.0, "the clip is 10 beats long");
        const double off = worstClick(clicks.play(6.0), 0.75, 1, 8);
        std::cout << "  clicks land within " << off << " ms" << std::endl;
        check(off < 8.0, "its clicks are spread evenly over the new length");
        Song tone(loopAt100(false, true), false, 100.0);
        ClipTools::stretchClip(*tone.tm, tone.id, false, 10.0, true);
        check(isNear(pitchHz(tone.play(4.0), 1.0, 3.0), 440.0, 3.0), "Keep pitch: 440 Hz is still 440 Hz");
        tone.tm->getPlaylistModel().setBPM(120.0);
        check(isNear(tone.clip().durationBeats, 10.0, 1e-4), "and it stays 10 beats when the tempo changes");

        Song tape(loopAt100(false, true), false, 100.0);
        ClipTools::stretchClip(*tape.tm, tape.id, false, 10.0, false);
        check(isNear(tape.clip().durationBeats, 10.0, 1e-4) && isNear(pitchHz(tape.play(4.0), 1.0, 3.0), 352.0, 3.0),
              "Keep pitch off: slower and lower, like tape");
        tape.tm->getCommandHistory().undo();
        check(isNear(tape.clip().durationBeats, 8.0, 1e-9) && tape.clip().edits.playbackRate == 1.0f, "one undo takes it back");
    }
    {
        // By the left end, on a clip that starts later: the right end must not move, nor the recording lose its start.
        Song song(loopAt100(true, false), false, 100.0);
        auto& model = song.tm->getPlaylistModel();
        model.moveClip(song.id, 4.0);
        check(ClipTools::stretchClip(*song.tm, song.id, true, 8.0, true), "Stretch: the start is dragged from 4 to 8");
        check(isNear(song.clip().startBeat, 8.0, 1e-4) && isNear(song.clip().endBeat(), 12.0, 1e-4), "the end stays at 12");
        const double off = worstClick(song.play(7.0), 0.3, 17, 24);
        std::cout << "  clicks land within " << off << " ms" << std::endl;
        check(off < 8.0, "all of the recording is in the shorter clip");
        song.tm->getCommandHistory().undo();
        check(isNear(song.clip().startBeat, 4.0, 1e-9) && isNear(song.clip().durationBeats, 8.0, 1e-9), "one undo takes it back");
        ClipTools::stretchClip(*song.tm, song.id, false, 400.0, true);
        check(isNear(song.clip().durationBeats, 32.0, 1e-3), "a drag past four times its length stops there");
    }
    {
        // Slip: a two-beat window on the recording, moved along it.
        Song song(loopAt100(true, false), false, 100.0);
        auto& tracks = *song.tm;
        TrimClipCommand(tracks.getPlaylistModel(), song.id, -1.0, 2.0).execute();
        check(ClipTools::slipClip(tracks, song.id, -0.5), "Slip: the sound is dragged half a beat earlier");
        check(isNear(song.clip().startBeat, 0.0, 1e-9) && isNear(song.clip().durationBeats, 2.0, 1e-9), "the clip has not moved");
        const auto heard = song.play(1.2);
        check(std::abs(clickOffMs(heard, 0.6, 1)) > 100.0 || clickOffMs(heard, 0.3, 1) < 1.0, "it is heard from another place");
        check(std::abs(clickOffMs(heard, 0.3, 1)) < 8.0 && std::abs(clickOffMs(heard, 0.3, 3)) < 8.0, "half a beat earlier");
        check(!ClipTools::slipClip(tracks, song.id, 0.0), "no move, no undo step");
        ClipTools::slipClip(tracks, song.id, -100.0);
        check(isNear(song.clip().sourceOffsetSeconds, 6 * 0.6, 1e-6), "it stops at the end of the recording");
        ClipTools::slipClip(tracks, song.id, 100.0);
        check(isNear(song.clip().sourceOffsetSeconds, 0.0, 1e-9), "and at its start");
        for (int n = 0; n < 3; ++n) tracks.getCommandHistory().undo();
        check(isNear(song.clip().sourceOffsetSeconds, 0.0, 1e-9), "each slip is one undo step");
    }
    {
        using Starts = std::vector<double>;
        ClipInstance there;
        there.startBeat = 8.0;
        there.durationBeats = 4.0;
        check(ClipTools::brushStarts({}, 4.0, 0.0, 13.0) == Starts{0, 4, 8, 12}, "Brush: copies are laid end to end");
        check(ClipTools::brushStarts({there}, 4.0, 0.0, 13.0) == Starts{0, 4, 12}, "a clip already there is left alone");
        check(ClipTools::brushStarts({}, 4.0, 8.0, 7.9) == Starts{8, 4}, "dragging left paints to the left");
        check(ClipTools::brushStarts({}, 4.0, 4.0, -9.0) == Starts{4, 0}, "and stops at the start of the song");
        check(ClipTools::brushStarts({}, 0.0, 0.0, 9.0).empty(), "a clip with no length paints nothing");
    }
    std::cout << (g_failures ? "FAILED" : "ALL PASSED") << std::endl;
    return g_failures ? 1 : 0;
}

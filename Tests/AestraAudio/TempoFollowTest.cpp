// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// TempoFollowTest: a clip that follows the tempo keeps its beats and its pitch when the song's tempo changes.
// What is measured is what the engine plays, block by block: where each click lands, and the note a tone sounds at.

#include "GoldenAudio/GoldenAudioHarness.h"
#include "Commands/SplitClipCommand.h"
#include "Models/ClipStretchService.h"
#include "Models/PlaylistModel.h"
#include "Models/TempoFollow.h"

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
constexpr double kPi = 3.14159265358979323846; // Windows has no M_PI unless asked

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
    using TempoFollow::readLoop;
    {
        const auto four = readLoop(92, 4 * 4 * 60.0 / 92.0, 120);
        check(four && isNear(four->bpm, 92, 1e-6) && isNear(four->beats, 16, 1e-9), "a 4-bar loop named 92 is 16 beats at 92");
        const auto loose = readLoop(92, 4 * 4 * 60.0 / 92.3, 120);
        check(loose && isNear(loose->bpm, 92.3, 0.01), "the tempo is taken from its length, so it fills its bars exactly");
        const auto slow = readLoop(70, 8 * 60.0 / 70.0, 140);
        check(slow && isNear(slow->bpm, 140, 1e-6) && isNear(slow->beats, 16, 1e-9), "70 in a 140 song is counted double, not raced");
        const auto fast = readLoop(174, 16 * 60.0 / 174.0, 87);
        check(fast && isNear(fast->bpm, 87, 1e-6) && isNear(fast->beats, 8, 1e-9), "174 in an 87 song is counted half");
        check(!readLoop(120, 0.5, 120), "a hit named with a tempo is not a loop");
        check(!readLoop(120, 7.27, 120), "a file that is not a whole number of beats is not a loop");
        check(!readLoop(0, 8.0, 120), "no tempo, no loop");
    }

    for (const double bpm : {125.0, 80.0}) {
        const std::string at = " at " + std::to_string(static_cast<int>(bpm));
        const double beat = 60.0 / bpm;
        Song clicks(loopAt100(true, false), true, bpm);
        check(isNear(clicks.clip().durationBeats, 8.0, 1e-9), "it is still 8 beats long" + at);
        const auto heard = clicks.play(8 * beat);
        double worst = 0.0;
        for (int n = 1; n < 8; ++n) worst = std::max(worst, std::abs(clickOffMs(heard, beat, n)));
        std::cout << "  clicks land within " << worst << " ms" << at << std::endl;
        check(worst < 8.0, "every click is on the song's beat" + at);
        Song tone(loopAt100(false, true), true, bpm);
        const double hz = pitchHz(tone.play(8 * beat), 1.0, 3.0);
        std::cout << "  the tone sounds at " << hz << " Hz" << at << std::endl;
        check(isNear(hz, 440.0, 3.0), "a 440 Hz tone is still 440 Hz" + at);
        const double early = pitchHz(Song(loopAt100(false, true), true, bpm).play(3.1, false), 1.0, 3.0);
        check(isNear(early, 440.0 * bpm / 100.0, 3.0), "before its copy is made it plays in time, its pitch moved" + at);
    }

    {
        Song still(loopAt100(true, false), false, 125.0);
        check(isNear(still.clip().durationBeats, 10.0, 1e-6), "a clip that does not follow keeps its seconds, as before");
        check(still.clip().edits.tempoStretch == 1.0f, "and is never stretched");
    }
    {
        // Back to the tempo it was recorded at: the recording itself, sample for sample.
        const auto audio = loopAt100(true, true);
        Song away(audio, true, 125.0);
        away.play(0.1);
        away.tm->getPlaylistModel().setBPM(100.0);
        Song never(audio, false, 100.0);
        const auto heard = away.play(4.0);
        check(pitchHz(heard, 1.0, 3.0) > 400.0, "something is heard at all");
        check(heard == never.play(4.0), "back at its own tempo it plays exactly the recording");
    }
    {
        // Split part-way: the second half must carry on where the first stopped.
        Song song(loopAt100(true, false), true, 125.0);
        SplitClipCommand split(song.tm->getPlaylistModel(), song.id, 3.0);
        split.execute();
        const auto heard = song.play(8 * 0.48);
        double worst = 0.0;
        for (int n = 1; n < 8; ++n) worst = std::max(worst, std::abs(clickOffMs(heard, 0.48, n)));
        std::cout << "  split clicks land within " << worst << " ms" << std::endl;
        check(worst < 8.0, "split in two, both halves are still on the beat");
        song.tm->getPlaylistModel().setBPM(80.0);
        const auto slower = song.play(8 * 0.75);
        worst = 0.0;
        for (int n = 1; n < 8; ++n) worst = std::max(worst, std::abs(clickOffMs(slower, 0.75, n)));
        check(worst < 8.0, "and stay on it after another tempo change");
    }

    std::cout << (g_failures ? "TempoFollowTest FAILED" : "TempoFollowTest passed") << std::endl;
    return g_failures ? 1 : 0;
}

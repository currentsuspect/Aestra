// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Owner, 2026-12-22, two reports from one session:
//  1. duplicating notes in the piano roll while they play doubles the notes that are sounding;
//  2. scrubbing the timeline keeps the tails of the notes left behind, and a long one is never let go.
// Both come down to what the scheduler does with a sounding note when the ground under it moves.
#include "Core/AudioEngine.h"
#include "Models/TrackManager.h"
#include "../../Source/Core/TransportSeek.h"

#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace Aestra::Audio;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "  ok   " : "  FAIL ") << what << "\n";
    if (!ok) ++g_failures;
}

constexpr int kRate = 48000;
constexpr int kBlock = 512;
constexpr UnitID kUnit = 1;

// The scheduler alone, played block by block: what reaches the instrument.
struct Rig {
    TimelineClock clock{120.0}; // 24000 frames a beat
    PatternManager patterns;
    UnitManager units;
    PatternPlaybackEngine play{&clock, &patterns, &units};
    PatternID id;
    std::vector<uint32_t> held; // note ids on and not yet off
    int ons = 0, offs = 0;

    Rig() {
        units.createUnit("Keys", UnitType::Sampler);
        id = patterns.createPattern();
        auto* p = patterns.getPattern(id);
        p->type = PatternSource::Type::Midi;
        p->lengthBeats = 8.0;
        p->payload = MidiPayload{};
        play.schedulePatternInstance(id, 0.0, 1);
    }
    std::vector<MidiNote>& notes() { return std::get<MidiPayload>(patterns.getPattern(id)->payload).notes; }
    void run(uint64_t from, uint64_t to, double loopBeats) {
        ScheduleLoop loop;
        loop.length = static_cast<uint64_t>(loopBeats * clock.sampleFrameAtBeat(1.0, kRate));
        for (uint64_t f = from; f < to; f += kBlock) {
            play.refillWindow(play.refillTicket(), f, kRate, kRate / 4, loop);
            MidiBuffer midi;
            PatternPlaybackEngine::UnitMidiRoute route{kUnit, &midi};
            play.processAudio(f, kBlock, &route, 1);
            for (size_t i = 0; i < midi.getEventCount(); ++i) {
                const auto& e = midi.getEvent(i);
                const int type = e.data[0] & 0xF0;
                if (type == 0x90) { ++ons; held.push_back(e.noteId); }
                if (type == 0x80) {
                    ++offs;
                    for (size_t h = 0; h < held.size(); ++h)
                        if (held[h] == e.noteId) { held.erase(held.begin() + static_cast<std::ptrdiff_t>(h)); break; }
                }
            }
        }
    }
};

void duplicateGrowsThePattern() {
    Rig r;
    r.notes().push_back(MidiNote{60, 0.0, 4.0, 1.0f, 0.0f, kUnit});
    r.notes().push_back(MidiNote{64, 1.0, 1.0, 1.0f, 0.0f, kUnit});
    r.run(0, 36000, 8.0); // to beat 1.5: both sound
    check(r.ons == 2 && r.held.size() == 2, "two notes sounding before the duplicate");
    // Three presses in a row, each growing the pattern, as the piano roll does it.
    for (int press = 1; press <= 3; ++press) {
        r.notes().push_back(MidiNote{60, 8.0 * press, 4.0, 1.0f, 0.0f, kUnit});
        r.patterns.getPattern(r.id)->lengthBeats = 8.0 * (press + 1);
        r.play.retimeScheduledInstances();
        r.run(36000 + 2048 * (press - 1), 36000 + 2048 * press, 8.0 * (press + 1));
    }
    check(r.ons == 2, "no note is struck again, got " + std::to_string(r.ons) + " note-ons");
    r.run(36000 + 2048 * 3, 120000, 32.0);
    check(r.held.empty() && r.offs == 2, "and each still ends once, " + std::to_string(r.held.size()) + " left ringing");
}

void tempoChangeKeepsTheNote() {
    Rig r;
    r.notes().push_back(MidiNote{60, 0.0, 4.0, 1.0f, 0.0f, kUnit});
    r.run(0, 24064, 8.0);
    r.clock.setTempo(60.0);
    r.play.retimeScheduledInstances();
    r.run(48128, 48128 + 4096, 8.0);
    check(r.ons == 1, "a tempo change does not strike a held note again, got " + std::to_string(r.ons));
    r.run(48128 + 4096, 200000, 8.0);
    check(r.held.empty(), "and it ends where the new tempo puts it");
}

void aDeletedNoteStillEnds() {
    Rig r;
    r.notes().push_back(MidiNote{60, 0.0, 6.0, 1.0f, 0.0f, kUnit});
    r.run(0, 24064, 8.0);
    r.notes().clear();
    r.play.retimeScheduledInstances();
    r.run(24064, 24064 + 2048, 16.0);
    check(r.held.empty(), "a note deleted in the same breath is released, not left ringing");
}

void aSeekStrikesAfresh() {
    Rig r;
    r.notes().push_back(MidiNote{60, 0.0, 6.0, 1.0f, 0.0f, kUnit});
    r.run(0, 24064, 8.0);
    r.play.rewindScheduledInstances(); // the audio thread's restart edge, which cuts the voices
    r.run(48000, 48000 + 2048, 8.0);
    check(r.ons == 2, "after a cut, the note under the playhead sounds again, got " + std::to_string(r.ons));
}

// The app's own path: a drag while playing must reach the audio thread as a seek, which is what cuts and restarts.
void scrubbingSeeks() {
    auto tm = std::make_unique<TrackManager>();
    auto engine = std::make_unique<AudioEngine>();
    engine->setSampleRate(kRate);
    engine->setBufferConfig(kBlock, 2);
    engine->setMetronomeEnabled(false);
    engine->initialize();
    engine->setPatternPlaybackEngine(&tm->getPatternPlaybackEngine());
    tm->setOutputSampleRate(kRate);
    tm->setCommandSink([&](const AudioQueueCommand& c) { return engine->commandQueue().pushReliable(c); });
    std::vector<float> out(kBlock * 2);
    tm->play();
    for (int i = 0; i < 4; ++i) engine->processBlock(out.data(), nullptr, kBlock, 0.0);
    const uint16_t before = tm->getPatternPlaybackEngine().refillTicket();
    Aestra::seekTransport(*tm, *engine, 10.0);
    engine->processBlock(out.data(), nullptr, kBlock, 0.0);
    check(engine->isTransportPlaying() && engine->getGlobalSamplePos() >= 480000 && engine->getGlobalSamplePos() < 480000 + 4096,
          "the playhead lands where it was dragged, still playing");
    check(tm->getPatternPlaybackEngine().refillTicket() != before, "and the audio thread saw a seek, so old notes are cut");
}

void theDragFollowsTheHand() {
    Aestra::ScrubSeek s;
    check(s.next(true, 5.0, 0.0).has_value(), "pressing seeks at once");
    int seeks = 0;
    for (int i = 1; i < 60; ++i) seeks += s.next(true, 5.0, i / 60.0).has_value();
    check(seeks == 0, "held still it does not seek again, got " + std::to_string(seeks));
    check(s.next(false, 5.0, 1.0).value_or(-1) == 5.0, "letting go plays from where it was dropped");
    check(!s.next(false, 6.0, 1.1), "and then playback is left alone");
    seeks = 0;
    for (int i = 0; i < 60; ++i) seeks += s.next(true, 10.0 + i, 2.0 + i / 60.0).has_value();
    check(seeks >= 8 && seeks <= 13, "moving, it seeks a dozen times a second, got " + std::to_string(seeks));
    check(s.next(false, 70.0, 3.0).value_or(-1) == 70.0, "and the last place is never missed");
    s.next(true, 3.0, 4.0);
    check(!s.next(false, 3.0, 4.05), "a plain click seeks once");
}
} // namespace

int main() {
    duplicateGrowsThePattern();
    tempoChangeKeepsTheNote();
    aDeletedNoteStillEnds();
    aSeekStrikesAfresh();
    scrubbingSeeks();
    theDragFollowsTheHand();
    std::cout << (g_failures ? "FAILED\n" : "PASSED\n");
    return g_failures ? 1 : 0;
}

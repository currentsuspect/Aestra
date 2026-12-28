// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// SongKeyTest: the key the transport bar offers. The notes decide when they can, audio when they cannot, drums never;
// the guess follows edits, the transpose and mutes, and steps aside for a key the producer has named.

#include "Harmony/SongKey.h"
#include "Models/TrackManager.h"
#include "Music/KeyPillText.h"

#include <chrono>
#include <cmath>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace Aestra::Audio;
using namespace Aestra::Audio::Harmony;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "PASS: " : "FAIL: ") << what << "\n";
    failures += ok ? 0 : 1;
}

using Chords = std::vector<std::vector<int>>;
const Chords kFMinor = {{41, 53, 56, 60}, {46, 53, 58, 61}, {48, 55, 60, 63}, {41, 53, 56, 60}}; // Fm Bbm Cm Fm
const Chords kDMajor = {{38, 62, 66, 69}, {43, 62, 67, 71}, {45, 61, 64, 69}, {38, 62, 66, 69}}; // D G A D

struct Song {
    std::shared_ptr<TrackManager> owner = std::make_shared<TrackManager>();
    TrackManager& tm = *owner;
    PlaylistModel& pl = tm.getPlaylistModel();
    AudioKeyCache cache;

    UnitID unit(UnitType type) { return tm.getUnitManager().createUnit("Part", type); }
    PatternID midi(UnitID unit, const Chords& chords) {
        MidiPayload payload;
        for (size_t bar = 0; bar < chords.size(); ++bar)
            for (int pitch : chords[bar]) {
                MidiNote n;
                n.startBeat = bar * 4.0;
                n.durationBeats = 4.0;
                n.pitch = static_cast<uint8_t>(pitch);
                n.velocity = 0.8f;
                n.unitId = unit;
                payload.notes.push_back(n);
            }
        return tm.getPatternManager().createMidiPattern("p", chords.size() * 4.0, payload);
    }
    /** Four seconds a chord; `noise` instead of chords makes a drum loop's worth of nothing. */
    PatternID audio(const Chords& chords, bool noise = false) {
        auto buffer = std::make_shared<AudioBufferData>();
        buffer->sampleRate = 22050;
        buffer->numChannels = 1;
        const size_t each = 22050 * 2;
        buffer->interleavedData.assign(each * chords.size(), 0.0f);
        uint32_t seed = 1;
        for (size_t i = 0; i < buffer->interleavedData.size(); ++i) {
            double v = 0.0;
            if (noise) {
                seed = seed * 1664525u + 1013904223u;
                v = ((seed >> 8) / 8388608.0 - 1.0) * 0.3;
            } else {
                for (int pitch : chords[i / each])
                    for (int h = 1; h <= 4; ++h)
                        v += 0.06 / h * std::sin(6.283185307179586 * 440.0 * std::pow(2.0, (pitch - 69) / 12.0) * h * i / 22050.0);
            }
            buffer->interleavedData[i] = static_cast<float>(v);
        }
        buffer->numFrames = buffer->interleavedData.size();
        const ClipSourceID source = tm.getSourceManager().getOrCreateSource("mem" + std::to_string(++m_files) + ".wav");
        tm.getSourceManager().getSource(source)->setBuffer(buffer);
        AudioSlicePayload payload;
        payload.audioSourceId = source;
        payload.durationSeconds = buffer->durationSeconds();
        return tm.getPatternManager().createAudioPattern("a", 16.0, payload);
    }
    ClipInstanceID place(PatternID pattern) {
        const PlaylistLaneID lane = pl.createLane("Track");
        ClipInstance c;
        c.id = ClipInstanceID::generate();
        c.patternId = pattern;
        c.durationBeats = 16.0;
        pl.addClip(lane, c);
        return c.id;
    }
    std::string key() { return guessSongKey(gatherSongKeyEvidence(tm), cache).name(); }

private:
    int m_files = 0;
};
} // namespace

int main() {
    {
        Song s;
        check(s.key().empty(), "an empty song has no key to offer");
        const PatternID keys = s.midi(s.unit(UnitType::Instrument), kFMinor);
        check(s.key() == "F minor", "a pattern nobody has arranged yet still says F minor (" + s.key() + ")");
        s.place(keys);
        check(s.key() == "F minor", "and so does the arrangement (" + s.key() + ")");
        ProjectHarmony up;
        up.transposeSemitones = 2;
        s.tm.getUnitManager().setHarmony(up);
        check(s.key() == "G minor", "moved up two semitones it is heard in G minor (" + s.key() + ")");
    }
    {
        Song s; // a kit written across the keyboard, on a unit that does not follow the key
        s.place(s.midi(s.unit(UnitType::Sampler), {{36, 38, 42, 46}, {36, 39, 43, 49}}));
        check(s.key().empty(), "drums say nothing (" + s.key() + ")");
        s.place(s.midi(s.unit(UnitType::Instrument), kDMajor));
        check(s.key() == "D major", "and do not sway the part that does (" + s.key() + ")");
    }
    {
        Song s;
        s.place(s.midi(s.unit(UnitType::PitchedSampler), {{36}, {36}}));
        check(s.key().empty(), "one bass note is not a key (" + s.key() + ")");
        const ClipInstanceID loop = s.place(s.audio(kFMinor));
        check(s.key() == "F minor", "with it, an audio loop decides (" + s.key() + ")");
        s.pl.getClip(loop)->edits.muted = true;
        check(s.key().empty(), "muted, it says nothing (" + s.key() + ")");
    }
    {
        Song s;
        const ClipInstanceID loop = s.place(s.audio(kFMinor));
        s.pl.getClip(loop)->edits.pitchSemitones = -3.0f;
        check(s.key() == "D minor", "an F minor loop pitched down three semitones is in D minor (" + s.key() + ")");
    }
    {
        Song s;
        s.place(s.audio(kDMajor, true));
        check(s.key().empty(), "a noisy drum loop has no key (" + s.key() + ")");
        s.place(s.midi(s.unit(UnitType::Instrument), kFMinor));
        s.place(s.audio(kDMajor));
        check(s.key() == "F minor", "written notes outrank audio (" + s.key() + ")");
        check(s.cache.size() == 1, "and then no audio needs listening to");
    }
    {
        Song one, two; // two songs, opened one after the other, whose first files share an id
        one.place(one.audio(kFMinor));
        two.place(two.audio(kDMajor));
        const std::string first = one.key();
        two.cache = one.cache;
        check(first == "F minor" && two.key() == "D major", "a second song is heard for itself (" + two.key() + ")");
    }
    {
        Song s;
        s.pl.getClip(s.place(s.midi(s.unit(UnitType::Instrument), kFMinor)))->edits.muted = true;
        check(s.key().empty(), "the only part muted, nothing is offered (" + s.key() + ")");
    }
    {
        Song s; // eight files take a while to listen to; notes in another key are added meanwhile
        for (int i = 0; i < 8; ++i)
            s.place(s.audio(kFMinor));
        SongKeyWatch watch;
        auto now = std::chrono::steady_clock::now();
        watch.update(s.tm, now);
        now += SongKeyWatch::kSettle + std::chrono::milliseconds(1);
        watch.update(s.tm, now); // the listening starts
        s.place(s.midi(s.unit(UnitType::Instrument), kDMajor)); // written notes outrank audio
        s.tm.markModified(); // as every command does
        watch.update(s.tm, now); // the edit is seen
        now += SongKeyWatch::kSettle + std::chrono::milliseconds(1);
        std::string first;
        const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(60);
        while (std::chrono::steady_clock::now() < limit && first.empty()) {
            const Key& guess = watch.update(s.tm, now);
            if (guess.valid())
                first = guess.name();
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        check(first == "D major", "an answer about the song as it was before an edit is dropped: the first one offered is the new key (" + first + ")");
    }
    {
        Song s;
        s.place(s.midi(s.unit(UnitType::Instrument), kFMinor));
        SongKeyWatch watch;
        auto now = std::chrono::steady_clock::now();
        check(!watch.update(s.tm, now).valid(), "nothing is offered in the frame of an edit");
        const auto settle = [&] {
            watch.update(s.tm, now);
            now += SongKeyWatch::kSettle + std::chrono::milliseconds(1);
            const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(20);
            std::string before = watch.update(s.tm, now).name(), after = before;
            while (after == before && std::chrono::steady_clock::now() < limit) {
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
                after = watch.update(s.tm, now).name();
            }
            return after;
        };
        check(settle() == "F minor", "a moment later it is F minor");
        ProjectHarmony up;
        up.transposeSemitones = 1;
        s.tm.getUnitManager().setHarmony(up);
        const std::string moved = settle();
        check(moved == "F# minor" || moved == "Gb minor", "the guess follows the transpose (" + moved + ")");
    }
    {
        ProjectHarmony named, guess;
        check(keyPillText(named, guess) == "No key", "nothing known reads No key");
        guess.writtenTonic = 5;
        guess.minor = true;
        check(keyPillText(named, guess) == "F min?", "a guess reads as one");
        named.writtenTonic = 9;
        check(keyPillText(named, guess) == "A maj", "a named key wins and has no question mark");
    }
    std::cout << (failures ? "FAILURES\n" : "ALL PASS\n");
    return failures ? 1 : 0;
}

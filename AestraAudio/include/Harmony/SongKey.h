// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The key the song seems to be in, for the transport bar to offer while the producer has not named one (FD-98: a guess
// must never look like a fact, so callers show it as one). The written notes decide when there are enough of them, since
// they are exact; audio is listened to only when they do not. Drums say nothing: only units that follow the key count.
//
// The gathering reads the project and runs on the UI thread; the guessing can take seconds of audio work and runs on a
// worker. SongKeyWatch does both, and re-guesses once the producer pauses after an edit.
#pragma once

#include "Harmony/AudioKeyDetect.h"
#include "Harmony/HarmonyAnalysis.h"
#include "Models/ClipSource.h"

#include <atomic>
#include <chrono>
#include <future>
#include <map>
#include <memory>
#include <vector>

namespace Aestra {
namespace Audio {

class TrackManager;

namespace Harmony {

/** One audio file as the song uses it. */
struct SongKeyAudio {
    ClipSourceID source;
    std::shared_ptr<const AudioBufferData> buffer;
    double beats = 0.0; // how much of the song it covers
    int semitones = 0;  // how far its clips move it from the file, to the nearest semitone
};

/** What the song offers as evidence of its key, as it sounds: the global transpose is already in the notes. */
struct SongKeyEvidence {
    std::vector<HarmonyNote> notes;
    std::vector<SongKeyAudio> audio;
    double beatsPerBar = 4.0;
};

/** Results of listening to audio, kept between guesses and known by the audio itself: file ids start over in every
 *  project, and a re-recorded take is new audio under the old id. Used by one guess at a time. */
using AudioKeyCache = std::map<std::weak_ptr<const AudioBufferData>, AudioKeyResult, std::owner_less<>>;

/** Read the song: the arrangement, or every pattern while nothing is arranged yet. Muted tracks and clips are skipped. */
SongKeyEvidence gatherSongKeyEvidence(TrackManager& tracks);

/** The best guess, as it sounds; invalid when nothing in the song suggests a key. `stop` ends it early. */
Key guessSongKey(const SongKeyEvidence& evidence, AudioKeyCache& cache, const std::atomic<bool>* stop = nullptr);

/** Keeps the guess in step with the song. Every call belongs to the UI thread. */
class SongKeyWatch {
public:
    SongKeyWatch() = default;
    ~SongKeyWatch();
    SongKeyWatch(const SongKeyWatch&) = delete;
    SongKeyWatch& operator=(const SongKeyWatch&) = delete;

    /** Call each frame. Cheap unless the song changed and has been still for a moment. */
    const Key& update(TrackManager& tracks, std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now());

    static constexpr std::chrono::milliseconds kSettle{600};

private:
    struct Seen {
        uint64_t edits = ~0ull, clips = ~0ull, sources = ~0ull;
        int transpose = 0;
        bool operator==(const Seen& o) const {
            return edits == o.edits && clips == o.clips && sources == o.sources && transpose == o.transpose;
        }
    };
    Seen m_seen;
    std::chrono::steady_clock::time_point m_changedAt{};
    bool m_stale = false;
    Key m_guess;
    AudioKeyCache m_cache; // touched only by the worker while m_work is running
    std::atomic<bool> m_stop{false};
    std::future<Key> m_work;
};

} // namespace Harmony
} // namespace Audio
} // namespace Aestra

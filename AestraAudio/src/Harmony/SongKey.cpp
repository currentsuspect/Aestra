// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "Harmony/SongKey.h"

#include "Harmony/HarmonyGather.h"
#include "Models/TrackManager.h"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <iterator>

namespace Aestra {
namespace Audio {
namespace Harmony {

namespace {

constexpr int kEnoughPitchClasses = 4;     // four different notes narrow a key down; three fit too many
constexpr double kListenSeconds = 90.0;    // of each file: enough for its key, and it bounds the work
constexpr double kMinPitchedBeats = 1.0;

int pitchClassCount(const std::vector<HarmonyNote>& notes) {
    std::bitset<12> seen;
    for (const HarmonyNote& n : notes)
        if (n.pitch >= 0 && n.pitch <= 127)
            seen.set(static_cast<size_t>(n.pitch % 12));
    return static_cast<int>(seen.count());
}

void gatherAudio(TrackManager& tracks, std::vector<SongKeyAudio>& out) {
    PlaylistModel& playlist = tracks.getPlaylistModel(); // read-only use; getLane has no const overload
    const PatternManager& patterns = tracks.getPatternManager();
    const SourceManager& sources = tracks.getSourceManager();
    for (size_t i = 0; i < playlist.getLaneCount(); ++i) {
        const PlaylistLane* lane = playlist.getLane(playlist.getLaneId(i));
        if (!lane || playlist.isLaneMuted(lane->id))
            continue;
        for (const ClipInstance& clip : lane->clips) {
            const PatternSource* pattern = clip.edits.muted ? nullptr : patterns.getPattern(clip.patternId);
            const auto* slice = pattern ? std::get_if<AudioSlicePayload>(&pattern->payload) : nullptr;
            const ClipSource* source = slice ? sources.getSource(slice->audioSourceId) : nullptr;
            if (!source || !source->isReady())
                continue;
            const double rate = clip.edits.pitchRate();
            const int semitones = rate > 0.0 ? static_cast<int>(std::lround(12.0 * std::log2(rate))) : 0;
            const auto same = std::find_if(out.begin(), out.end(), [&](const SongKeyAudio& a) {
                return a.source == source->getID() && a.semitones == semitones;
            });
            if (same != out.end())
                same->beats += clip.durationBeats;
            else
                out.push_back({source->getID(), source->getSharedBuffer(), clip.durationBeats, semitones});
        }
    }
}

bool nothingArranged(TrackManager& tracks) {
    PlaylistModel& playlist = tracks.getPlaylistModel();
    for (size_t i = 0; i < playlist.getLaneCount(); ++i)
        if (const PlaylistLane* lane = playlist.getLane(playlist.getLaneId(i)); lane && !lane->clips.empty())
            return false;
    return true;
}

const AudioKeyResult& listen(const SongKeyAudio& audio, AudioKeyCache& cache) {
    for (auto it = cache.begin(); it != cache.end();) // audio nobody holds any more is never asked about again
        it = it->first.expired() ? cache.erase(it) : std::next(it);
    const auto known = cache.find(audio.buffer);
    if (known != cache.end())
        return known->second;
    const AudioBufferData& b = *audio.buffer;
    const uint64_t frames = std::min<uint64_t>(b.numFrames, static_cast<uint64_t>(kListenSeconds * b.sampleRate));
    std::vector<float> samples(static_cast<size_t>(frames * b.numChannels));
    b.copyFloats(0, samples.size(), samples.data());
    return cache[audio.buffer] = detectAudioKey(samples.data(), frames, b.numChannels, b.sampleRate);
}

} // namespace

SongKeyEvidence gatherSongKeyEvidence(TrackManager& tracks) {
    SongKeyEvidence out;
    const UnitManager& units = tracks.getUnitManager();
    const int transpose = units.harmony().transposeSemitones;
    // Only parts that are heard and follow the key speak for it. A note with no unit is from before units had ids.
    const auto speaks = [&](uint64_t unitId) {
        if (unitId == 0)
            return true;
        const UnitInfo* unit = units.getUnit(unitId);
        return unit && !unit->isMuted && unit->followsKey();
    };
    out.notes = gatherArrangementNotes(tracks, 0.0, 0.0, speaks);
    gatherAudio(tracks, out.audio);
    if (nothingArranged(tracks)) {
        double at = 0.0; // nothing arranged: the patterns one after another
        for (const auto& pattern : tracks.getPatternManager().getAllPatterns()) {
            if (!pattern || !pattern->isMidi())
                continue;
            for (const MidiNote& n : std::get<MidiPayload>(pattern->payload).notes)
                if (n.durationBeats > 0.0 && speaks(n.unitId))
                    out.notes.push_back({at + n.startBeat, n.durationBeats, n.pitch, n.velocity});
            at += std::ceil(std::max(1.0, pattern->lengthBeats) / out.beatsPerBar) * out.beatsPerBar;
        }
    }
    for (HarmonyNote& n : out.notes)
        n.pitch = transposedMidiNote(n.pitch, transpose);
    return out;
}

Key guessSongKey(const SongKeyEvidence& evidence, AudioKeyCache& cache, const std::atomic<bool>* stop) {
    const int classes = pitchClassCount(evidence.notes);
    if (classes >= kEnoughPitchClasses)
        return analyzeHarmony(evidence.notes, evidence.beatsPerBar).key; // the same answer the piano roll gives

    // Too few notes to tell: add what the audio holds, each file counting for as long as it plays.
    std::array<double, 12> weights{};
    double pitched = 0.0;
    for (const SongKeyAudio& audio : evidence.audio) {
        if (stop && stop->load(std::memory_order_relaxed))
            return {};
        if (!audio.buffer || !audio.buffer->isValid())
            continue;
        const AudioKeyResult& heard = listen(audio, cache);
        if (!heard.pitched()) // drums and noise
            continue;
        const double weight = audio.beats * heard.pitchedness;
        for (int pc = 0; pc < 12; ++pc)
            weights[static_cast<size_t>(((pc + audio.semitones) % 12 + 12) % 12)] += weight * heard.chroma[static_cast<size_t>(pc)];
        pitched += weight;
    }
    if (pitched < kMinPitchedBeats)
        return classes >= 3 ? analyzeHarmony(evidence.notes, evidence.beatsPerBar).key : Key{};
    for (const HarmonyNote& n : evidence.notes)
        weights[static_cast<size_t>(((n.pitch % 12) + 12) % 12)] += n.durationBeats;
    return keyFromAudioChroma(weights);
}

SongKeyWatch::~SongKeyWatch() {
    m_stop.store(true, std::memory_order_relaxed);
    if (m_work.valid())
        m_work.wait(); // at most the file being listened to
}

const Key& SongKeyWatch::update(TrackManager& tracks, std::chrono::steady_clock::time_point now) {
    const ProjectHarmony harmony = tracks.getUnitManager().harmony();
    const Seen seen{tracks.editRevision(), tracks.getPlaylistModel().contentGeneration(),
                    tracks.getSourceManager().getRevision(), harmony.transposeSemitones};
    if (!(seen == m_seen)) {
        m_seen = seen;
        m_changedAt = now;
        m_stale = true;
    }
    if (m_work.valid() && m_work.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        const Key heard = m_work.get();
        if (!m_stale) // the song has been edited since: this answer is about the old one
            m_guess = heard;
    }
    // A named key needs no guess; the song is read again if the name is ever taken away.
    if (!m_stale || harmony.hasKey() || m_work.valid() || now - m_changedAt < kSettle)
        return m_guess;
    m_stale = false;
    m_work = std::async(std::launch::async, [this, evidence = gatherSongKeyEvidence(tracks)] {
        return guessSongKey(evidence, m_cache, &m_stop);
    });
    return m_guess;
}

} // namespace Harmony
} // namespace Audio
} // namespace Aestra

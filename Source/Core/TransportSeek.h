// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Moving the playhead by hand. While something plays, a move is a seek the audio thread performs: it cuts what was
// sounding and starts what lies under the new place. Writing the position on its own told no instrument anything, so a
// long note's end was skipped and its tail played over wherever you scrubbed to (owner, 2026-12-22).
#pragma once

#include "Core/AudioCommandQueue.h"
#include "Core/AudioEngine.h"
#include "Models/TrackManager.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace Aestra {

/// Main thread. Seeks when playing; stopped, places the playhead.
inline void seekTransport(const Audio::TrackManager& tracks, Audio::AudioEngine& engine, double seconds) {
    const double samples = std::max(0.0, seconds) * static_cast<double>(engine.getSampleRate());
    if (!std::isfinite(samples) || samples >= 9.0e18) return; // never cast past uint64_t
    const auto position = static_cast<uint64_t>(samples);
    if (tracks.isPlaying() && engine.isTransportPlaying()) {
        Audio::AudioQueueCommand cmd{};
        cmd.type = Audio::AudioQueueCommandType::SetTransportState;
        cmd.value1 = 1.0f;
        cmd.samplePos = position;
        if (engine.commandQueue().pushReliable(cmd)) return;
    }
    engine.setGlobalSamplePos(position);
}

/// When a playhead drag should seek. Held still it lets the music play on from there (seeking every frame replayed the
/// same few milliseconds); moving, it seeks often enough to follow the hand and rarely enough to hear each place; let
/// go, playback runs from where the playhead was dropped.
class ScrubSeek {
public:
    static constexpr double kMinGapSeconds = 0.08;

    /// Once a frame. @return the position to seek to now, if any.
    std::optional<double> next(bool scrubbing, double position, double now) {
        if (scrubbing) {
            const bool first = !m_sent;
            if (!first && (*m_sent == position || now - m_sentAt < kMinGapSeconds)) return std::nullopt;
            return send(position, now);
        }
        if (!m_sent) return std::nullopt;
        const bool there = *m_sent == position && now - m_sentAt < 2.0 * kMinGapSeconds; // a plain click
        m_sent.reset();
        return there ? std::nullopt : std::optional<double>(position);
    }

private:
    std::optional<double> send(double position, double now) {
        m_sent = position;
        m_sentAt = now;
        return position;
    }
    std::optional<double> m_sent;
    double m_sentAt = 0.0;
};

} // namespace Aestra

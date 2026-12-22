// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "Core/ProjectTempo.h"

#include "AudioEngine.h"
#include "Models/TrackManager.h"

#include <cmath>

namespace Aestra {
namespace Audio {

void changeProjectTempo(AudioEngine& engine, TrackManager* trackManager, float bpm) {
    // The engine rejects an unusable tempo, but the playlist/clock writes below must not run for one
    // either: TimelineClock::setTempo has no guard of its own, so bpm=0/NaN would poison the project's
    // tempo map while the engine and playlist kept the old value (sweep probe, 15 Dec 2026).
    if (!std::isfinite(bpm) || bpm <= 0.0f) {
        return;
    }
    const double keepBeat = engine.setTempoKeepingBeat(bpm);
    if (!trackManager) {
        return;
    }
    trackManager->getPlaylistModel().setBPM(bpm);
    trackManager->getTimelineClock().setTempo(bpm);
    trackManager->getPatternPlaybackEngine().retimeScheduledInstances();
    if (keepBeat != 1.0) {
        trackManager->setPosition(trackManager->getPosition() * keepBeat);
        trackManager->setPlayStartPosition(trackManager->getPlayStartPosition() * keepBeat);
    }
}

} // namespace Audio
} // namespace Aestra

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Aestra {
namespace Audio {
namespace Harmony {

/**
 * @brief The notes inside one sound. A sampled chord played on one key is a whole chord, which the MIDI cannot say: a
 * garage stab of Cm9 played on D is Dm9, though the pattern only holds a D (owner's garage song, 24 Dec 2026).
 *
 * For a one-shot, not a song: it listens to the first part of the sound, after the hit. Each note's own overtones are
 * folded into it, so a note that is only ever an overtone of a lower one is not listed. Pure; not for the audio thread.
 */
struct SoundNotes {
    struct Note {
        int pitch = 0;       ///< MIDI note number
        double cents = 0.0;  ///< how far off that note it is
        double db = 0.0;     ///< against the loudest note in the sound
    };
    bool pitched = false;    ///< false for a clap, a hat, noise: notes is then empty
    std::vector<Note> notes; ///< lowest first, at most eight
    std::string chord;       ///< "Cm9"; empty for a single note, or when no chord Aestra knows fits
    int root = -1;           ///< pitch class of the chord, or of the single note
};
SoundNotes hearNotes(const std::vector<float>& interleaved, uint32_t channels, uint32_t sampleRate);

} // namespace Harmony
} // namespace Audio
} // namespace Aestra

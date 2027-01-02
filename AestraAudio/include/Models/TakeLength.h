// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <cstdint>

namespace Aestra::Audio {

/// The longest WAV Aestra opens, counted in samples over all its channels: about 2 GB once decoded. The reader refuses
/// more, and the recorder stops a take there, so nothing it writes is a file it cannot open again (AUD-17).
inline constexpr uint64_t kMaxWavSamples = 500000000;

/// The longest take, in frames. Every take is saved in stereo, one recorded from a single input too.
inline constexpr uint64_t kLongestTakeFrames = kMaxWavSamples / 2;

/// What to tell someone whose recording nears the longest take. Asked each UI frame; says each thing once a take.
class TakeLengthWatch {
public:
    enum class Say { Nothing, FiveMinutesLeft, OneMinuteLeft, Stop };

    /// @param frames in the take so far, 0 when nothing is recording
    Say update(uint64_t frames, uint64_t longest, double sampleRate) {
        if (frames == 0) {
            m_said = Say::Nothing;
            return Say::Nothing;
        }
        const double left =
            frames >= longest ? 0.0 : static_cast<double>(longest - frames) / (sampleRate > 1.0 ? sampleRate : 1.0);
        const Say now = left <= 0.0     ? Say::Stop
                        : left <= 60.0  ? Say::OneMinuteLeft
                        : left <= 300.0 ? Say::FiveMinutesLeft
                                        : Say::Nothing;
        if (now <= m_said)
            return Say::Nothing;
        m_said = now;
        return now;
    }

private:
    Say m_said{Say::Nothing};
};

} // namespace Aestra::Audio

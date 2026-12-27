// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <atomic>
#include <cstddef>
#include <vector>

namespace Aestra {
namespace Audio {

/**
 * @brief Makes a recording longer or shorter and keeps its pitch, its attacks and its ringing.
 *
 * One stretcher cannot do both: a window long enough for a clean tone smears a drum hit, a short one keeps the hit and
 * roughens the tone. So the sound is taken apart first (median filtering of its spectrogram), and put back together:
 *  - hits are copied as they were recorded and only moved; what is left between them is laid out again in short pieces;
 *  - what rings is stretched with a long window, begun again at each strong start, whose first moments are the recording.
 *
 * Offline, whole buffer: it looks ahead and allocates. Never on the audio thread.
 *
 * @param in  One vector per channel, all the same length.
 * @param outFrames  The length wanted.
 * @param stop  Set it to give up early (the app is closing); the answer is then empty.
 * @return One vector per channel, or empty when there is too little sound to stretch. The same input always gives the same output.
 */
std::vector<std::vector<float>> stretchKeepingPitch(const std::vector<std::vector<float>>& in, std::size_t outFrames, double sampleRate,
                                                    const std::atomic<bool>* stop = nullptr);

} // namespace Audio
} // namespace Aestra

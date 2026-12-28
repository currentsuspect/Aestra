// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// NotePan.h — a note's own pan, on its way to a hosted plugin. The pattern scheduler puts it in the event stream as 0xA0
// (key, 1..127, 64 = centre) just before its note-on; the sampler reads it there. To a hosted plugin 0xA0 is key pressure,
// so the hosts take it out of the stream, wait for the note, and send the format's own per-note pan after it.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace Aestra {
namespace Audio {

class NotePanLatch {
public:
    /// True when @p midi is a note's pan: it is held for the next note-on of that key, and must not be sent on.
    bool hold(const uint8_t* midi) {
        if ((midi[0] & 0xF0) != 0xA0) return false;
        m_waiting[slot(midi[0], midi[1])] = midi[2];
        return true;
    }
    /// The pan held for a note that starts now, 0 (left) .. 0.5 .. 1 (right), as VST3 and CLAP both write it. False when it
    /// has none: a note starts in the centre.
    bool take(uint8_t channel, uint8_t key, double& pan) {
        uint8_t& byte = m_waiting[slot(channel, key)];
        if (byte == 0) return false;
        pan = byte <= 64 ? (byte - 1) / 126.0 : 0.5 + (byte - 64) / 126.0;
        byte = 0;
        return true;
    }

private:
    static size_t slot(uint8_t channel, uint8_t key) { return static_cast<size_t>(channel & 0x0F) * 128 + (key & 0x7F); }
    std::array<uint8_t, 16 * 128> m_waiting{};
};

/// Pans a synth's whole output as its notes start, for one that cannot pan a note itself. Notes that start together share
/// the middle of their pans. Same law as the sampler: full level in the centre, the far side turned down. While every note
/// is in the centre the audio is not touched at all.
class SharedNotePan {
public:
    void prepare(double sampleRate) {
        m_step = 1.0f / static_cast<float>(std::max(1.0, sampleRate * 0.005)); // centre to one side in 5 ms
        m_pan = m_target = 0.0f;
        m_quiet = true;
        m_count = 0;
    }
    /// A note starts at @p offset in the coming block, at @p pan (0 left .. 0.5 centre .. 1 right). Offsets come in order.
    void noteStarts(int32_t offset, double pan) {
        const float value = static_cast<float>(pan * 2.0 - 1.0);
        if (m_count > 0 && (m_starts[m_count - 1].offset == offset || m_count == m_starts.size())) {
            Start& s = m_starts[m_count - 1];
            s.sum += value;
            ++s.notes;
            return;
        }
        m_starts[m_count++] = {offset, value, 1};
    }
    void apply(float* left, float* right, uint32_t frames) {
        size_t next = 0;
        for (uint32_t i = 0; i < frames; ++i) {
            while (next < m_count && m_starts[next].offset <= static_cast<int32_t>(i)) {
                m_target = m_starts[next].sum / static_cast<float>(m_starts[next].notes);
                if (m_quiet) m_pan = m_target; // nothing is sounding, so there is nothing to glide
                ++next;
            }
            m_loud = std::max(std::abs(left[i]), std::abs(right[i])) > kQuiet ? kHoldFrames : (m_loud > 0 ? m_loud - 1 : 0);
            m_quiet = m_loud == 0;
            if (m_pan != m_target) m_pan += std::clamp(m_target - m_pan, -m_step, m_step);
            if (m_pan > 0.0f) left[i] *= 1.0f - m_pan;
            if (m_pan < 0.0f) right[i] *= 1.0f + m_pan;
        }
        m_count = 0;
    }

private:
    struct Start {
        int32_t offset;
        float sum;
        int notes;
    };
    static constexpr float kQuiet = 1.0e-4f;  // -80 dB
    static constexpr int kHoldFrames = 2048; // a low note crosses zero: quiet means quiet for this long
    std::array<Start, 256> m_starts{};
    size_t m_count = 0;
    float m_pan = 0.0f, m_target = 0.0f, m_step = 0.004f;
    int m_loud = 0;
    bool m_quiet = true;
};

} // namespace Audio
} // namespace Aestra

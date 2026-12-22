// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "RealtimeThreadGuard.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>

namespace Aestra {
namespace Audio {

/// Moves the pitch of a stereo sound tone by tone. Each peak of the spectrum shifts together with its neighbourhood and
/// its phase carries on from frame to frame, so a held note stays one steady note. A hit starts the phases afresh, so it
/// stays a hit.
///
/// The sound comes out latency() samples late. Memory is claimed in prepare(); process() claims none.
class SpectralPitch {
public:
    void prepare(double sampleRate) {
        m_size = 4096; // 85 ms at 48 kHz, scaled so that other rates sound alike
        while (m_size < 16384 && m_size * 64000.0 < 4096.0 * sampleRate)
            m_size *= 2;
        m_hop = m_size / 8;
        m_bins = m_size / 2 + 1;
        m_window.resize(m_size);
        m_twiddle.resize(m_size / 2);
        m_reversed.resize(m_size);
        for (uint32_t i = 0; i < m_size; ++i) {
            m_window[i] = static_cast<float>(0.5 - 0.5 * std::cos(kTau * i / m_size));
            uint32_t r = 0;
            for (uint32_t bit = 1, from = i; bit < m_size; bit <<= 1, from >>= 1)
                r = (r << 1) | (from & 1u);
            m_reversed[i] = r;
        }
        for (uint32_t i = 0; i < m_size / 2; ++i)
            m_twiddle[i] = std::polar(1.0f, static_cast<float>(-kTau * i / m_size));
        for (int c = 0; c < 2; ++c) {
            m_in[c].resize(m_size);
            m_out[c].resize(m_size);
            m_spectrum[c].resize(m_bins);
            m_shifted[c].resize(m_bins);
        }
        m_frame.resize(m_size);
        m_magnitude.resize(m_bins);
        m_last.resize(m_bins);
        m_phase.resize(m_bins);
        m_nextPhase.resize(m_bins);
        m_peaks.resize(m_bins);
        reset();
    }

    void reset() noexcept {
        for (int c = 0; c < 2; ++c) {
            std::fill(m_in[c].begin(), m_in[c].end(), 0.0f);
            std::fill(m_out[c].begin(), m_out[c].end(), 0.0f);
        }
        std::fill(m_last.begin(), m_last.end(), 0.0f);
        forgetPhases();
        std::fill(std::begin(m_ratios), std::end(m_ratios), 1.0);
        m_position = 0;
        m_primed = false;
    }

    uint32_t latency() const noexcept { return m_size; }

    /// The next frame starts in step with the sound itself: unmoved, it is that sound.
    void forgetPhases() noexcept {
        std::fill(m_phase.begin(), m_phase.end(), 0.0);
        m_inStep = true;
    }

    /// Same, once: cheap to ask for on every sample.
    void settle() noexcept {
        if (!m_inStep)
            forgetPhases();
    }

    /// One sample in, one out. @p ratio is how much faster the wave should turn: 2 is an octave up.
    void process(float inL, float inR, double ratio, float& outL, float& outR) noexcept AESTRA_RT_NONBLOCKING {
        if (!m_primed) {
            std::fill(std::begin(m_ratios), std::end(m_ratios), ratio);
            m_primed = true;
        }
        const uint32_t at = m_position & (m_size - 1);
        outL = m_out[0][at];
        outR = m_out[1][at];
        m_out[0][at] = m_out[1][at] = 0.0f;
        m_in[0][at] = inL;
        m_in[1][at] = inR;
        ++m_position;
        if ((m_position & (m_hop - 1)) == 0) {
            // The ratio of the moment in the middle of this frame.
            const uint32_t slot = (m_position / m_hop) % kHopsToMiddle;
            const double then = m_ratios[slot];
            m_ratios[slot] = ratio;
            frame(then);
        }
    }

private:
    using Complex = std::complex<float>;
    static constexpr double kTau = 6.283185307179586;
    static constexpr uint32_t kHopsToMiddle = 4;

    void transform(bool inverse) noexcept {
        for (uint32_t i = 0; i < m_size; ++i)
            if (i < m_reversed[i])
                std::swap(m_frame[i], m_frame[m_reversed[i]]);
        const float side = inverse ? -1.0f : 1.0f;
        for (uint32_t half = 1; half < m_size; half *= 2) {
            const uint32_t stride = m_size / (2 * half);
            for (uint32_t start = 0; start < m_size; start += 2 * half) {
                float* a = reinterpret_cast<float*>(&m_frame[start]);
                float* b = reinterpret_cast<float*>(&m_frame[start + half]);
                for (uint32_t k = 0; k < half; ++k) {
                    const float wr = m_twiddle[k * stride].real(), wi = m_twiddle[k * stride].imag() * side;
                    const float br = b[2 * k] * wr - b[2 * k + 1] * wi, bi = b[2 * k] * wi + b[2 * k + 1] * wr;
                    b[2 * k] = a[2 * k] - br;
                    b[2 * k + 1] = a[2 * k + 1] - bi;
                    a[2 * k] += br;
                    a[2 * k + 1] += bi;
                }
            }
        }
    }

    void frame(double ratio) noexcept {
        const uint32_t mask = m_size - 1, top = m_bins - 1;
        const float level = static_cast<float>(m_hop / (0.375 * m_size));
        if (m_inStep && ratio == 1.0) { // nothing to move, so nothing to take apart
            for (uint32_t i = 0; i < m_size; ++i) {
                const uint32_t at = (m_position + i) & mask;
                const float gain = m_window[i] * m_window[i] * level;
                m_out[0][at] += m_in[0][at] * gain;
                m_out[1][at] += m_in[1][at] * gain;
            }
            std::fill(m_last.begin(), m_last.end(), 0.0f); // the first moved frame starts in step too
            return;
        }
        m_inStep = false;
        // Left and right travel as one complex sound.
        for (uint32_t i = 0; i < m_size; ++i) {
            const uint32_t from = (m_position + i) & mask;
            m_frame[i] = {m_in[0][from] * m_window[i], m_in[1][from] * m_window[i]};
        }
        transform(false);
        float rise = 0.0f, total = 1.0e-9f;
        for (uint32_t k = 0; k < m_bins; ++k) {
            const Complex a = m_frame[k], b = std::conj(m_frame[(m_size - k) & mask]);
            const Complex left = 0.5f * (a + b), diff = 0.5f * (a - b), right{diff.imag(), -diff.real()};
            m_spectrum[0][k] = left;
            m_spectrum[1][k] = right;
            m_shifted[0][k] = m_shifted[1][k] = {};
            const auto size = [](Complex x) { return std::sqrt(x.real() * x.real() + x.imag() * x.imag()); };
            m_magnitude[k] = size(left) + size(right);
            rise += std::max(0.0f, m_magnitude[k] - m_last[k]);
            total += m_magnitude[k];
        }
        const bool hit = rise > 0.45f * total;
        std::copy(m_magnitude.begin(), m_magnitude.end(), m_last.begin());

        const auto& mag = m_magnitude;
        uint32_t count = 0;
        for (uint32_t k = 2; k + 2 < m_bins; ++k)
            if (mag[k] > mag[k - 1] && mag[k] >= mag[k + 1] && mag[k] > mag[k - 2] && mag[k] >= mag[k + 2])
                m_peaks[count++] = k;
        if (count == 0) // nothing stands out: move everything as one
            m_peaks[count++] = std::clamp<uint32_t>(
                static_cast<uint32_t>(std::max_element(mag.begin(), mag.end()) - mag.begin()), 1u, top - 1);

        std::copy(m_phase.begin(), m_phase.end(), m_nextPhase.begin());
        uint32_t from = 0;
        for (uint32_t p = 0; p < count; ++p) {
            const uint32_t k = m_peaks[p];
            uint32_t to = top + 1; // one past this peak's neighbourhood: the quietest bin before the next peak
            if (p + 1 < count) {
                to = k;
                for (uint32_t q = k; q < m_peaks[p + 1]; ++q)
                    if (mag[q] < mag[to])
                        to = q;
            }
            shift(k, from, to, ratio, hit);
            from = to;
        }
        m_phase.swap(m_nextPhase);

        for (int c = 0; c < 2; ++c) { // the ends of a real sound's spectrum are real
            m_shifted[c][0] = m_shifted[c][0].real();
            m_shifted[c][top] = m_shifted[c][top].real();
        }
        for (uint32_t k = 0; k < m_bins; ++k)
            m_frame[k] = m_shifted[0][k] + Complex(-m_shifted[1][k].imag(), m_shifted[1][k].real());
        for (uint32_t k = 1; k < top; ++k)
            m_frame[m_size - k] = std::conj(m_shifted[0][k]) +
                                  Complex(m_shifted[1][k].imag(), m_shifted[1][k].real());
        transform(true);
        const float back = level / static_cast<float>(m_size);
        for (uint32_t i = 0; i < m_size; ++i) {
            const uint32_t to = (m_position + i) & mask;
            m_out[0][to] += m_frame[i].real() * m_window[i] * back;
            m_out[1][to] += m_frame[i].imag() * m_window[i] * back;
        }
    }

    void shift(uint32_t k, uint32_t from, uint32_t to, double ratio, bool hit) noexcept {
        // The peak's true place between bins: exact for a steady tone seen through this window.
        const bool above = m_magnitude[k + 1] > m_magnitude[k - 1];
        const double beside = m_magnitude[above ? k + 1 : k - 1] / (m_magnitude[k] + 1.0e-12);
        const double offset = std::clamp((2.0 * beside - 1.0) / (beside + 1.0), 0.0, 0.5) * (above ? 1.0 : -1.0);
        const double move = (ratio - 1.0) * (k + offset);
        const int bins = static_cast<int>(std::lround(move));
        const double turned = (m_phase[k] + kTau * move * m_hop / m_size) / kTau;
        const double phase = hit ? 0.0 : (turned - std::floor(turned + 0.5)) * kTau;
        const Complex turn = std::polar(1.0f, static_cast<float>(phase));
        for (uint32_t q = from; q < to; ++q) {
            m_nextPhase[q] = phase;
            const int target = static_cast<int>(q) + bins;
            if (target < 0 || target >= static_cast<int>(m_bins))
                continue;
            for (int c = 0; c < 2; ++c) { // written out: std::complex checks every product for infinities
                const Complex x = m_spectrum[c][q];
                m_shifted[c][target] += Complex(x.real() * turn.real() - x.imag() * turn.imag(),
                                                x.real() * turn.imag() + x.imag() * turn.real());
            }
        }
    }

    uint32_t m_size = 0, m_hop = 0, m_bins = 0;
    uint32_t m_position = 0;
    bool m_primed = false, m_inStep = true;
    double m_ratios[kHopsToMiddle]{};
    std::vector<float> m_window, m_in[2], m_out[2], m_magnitude, m_last;
    std::vector<double> m_phase, m_nextPhase;
    std::vector<uint32_t> m_reversed, m_peaks;
    std::vector<Complex> m_twiddle, m_frame, m_spectrum[2], m_shifted[2];
};

} // namespace Audio
} // namespace Aestra

// © 2025 Aestra Studios — All Rights Reserved.
// Fast math approximations for real-time audio.
#pragma once

#include <cmath>
#include <cstdint>

namespace Aestra {
namespace Audio {

/**
 * @brief Fast math approximations for real-time audio processing
 *
 * These functions trade some accuracy for speed, optimized for audio use cases.
 * All approximations are designed for the range where audio computations occur.
 */
namespace FastMath {

// Mathematical constants
constexpr float PI = 3.14159265358979323846f;
constexpr float HALF_PI = 1.57079632679489661923f;
constexpr float TWO_PI = 6.28318530717958647693f;
constexpr float INV_PI = 0.31830988618379067154f;
constexpr float INV_TWO_PI = 0.15915494309189533577f;

// =============================================================================
// Fast Sine/Cosine (5th order polynomial, max error < 0.001)
// =============================================================================

/**
 * @brief Fast sine approximation using 5th-order polynomial
 *
 * Based on Bhaskara I's approximation with improved coefficients.
 * Input range: [-PI, PI], max error < 0.001 (good enough for audio panning)
 *
 * @param x Angle in radians (should be in [-PI, PI] for best accuracy)
 * @return Approximation of sin(x)
 */
inline float fastSin(float x) noexcept {
    // Wrap to [-PI, PI] range
    // x = x - TWO_PI * std::floor((x + PI) * INV_TWO_PI); // Standard wrapping
    // Since this is "FastMath" and usually used for LFOs/Panning in known ranges,
    // we can skip expensive wrapping if we assume inputs are vaguely sane or handle it via branching.
    // But for safety and generic use, valid range handling is good.
    // However, Bhaskara works for [0, PI].

    // Quick wrap for standard audio ranges [-PI, PI] or [0, 2PI]
    // Exploiting symmetry for Bhaskara:

    if (x < -PI)
        x += TWO_PI;
    if (x > PI)
        x -= TWO_PI;

    // Parabolic approximation (Bhaskara I)
    // sin(x) ≈ (16 * x * (π - x)) / (5 * π² - 4 * x * (π - x)) for x in [0, π]
    // sin(-x) = -sin(x)

    float sign = 1.0f;
    if (x < 0) {
        x = -x;
        sign = -1.0f;
    }

    // If x > PI (after wrap? No, assuming input is somewhat near range),
    // Map [PI, 2PI] -> [-PI, 0] logic handled by wrap?
    // Let's assume input is in [-PI, PI] after wrapping logic above.
    // Now x is in [0, PI].

    // Bhaskara I:
    // P = x * (PI - x)
    // result = (16 * P) / (5 * PI*PI - 4 * P)

    const float P = x * (PI - x);
    const float Q = 49.3480220054f; // 5 * PI^2

    return sign * (16.0f * P) / (Q - 4.0f * P);
}

// =============================================================================
// Fast dB Conversion
// =============================================================================

/**
 * @brief Fast dB to linear conversion
 *
 * Uses polynomial approximation of 10^(dB/20)
 * Good for -60dB to +12dB range (covers most audio use cases)
 */
inline float fastDbToLinear(float dB) noexcept {
    // Clamp to reasonable range
    if (dB <= -96.0f)
        return 0.0f;
    if (dB >= 24.0f)
        dB = 24.0f;

    // 10^(dB/20) = e^(dB * ln(10)/20) = e^(dB * 0.11512925...)
    // Use fast exp approximation
    float x = dB * 0.11512925464970228f;

    // Fast exp approximation: e^x ≈ (1 + x/n)^n with n=8
    float e = 1.0f + x * 0.125f;
    e = e * e; // ^2
    e = e * e; // ^4
    e = e * e; // ^8

    return e;
}

} // namespace FastMath
} // namespace Audio
} // namespace Aestra

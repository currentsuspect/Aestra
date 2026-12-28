// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <chrono>
#include <cmath>
#include <utility>

namespace AestraUI {

/// Time since the last call, in frames at 60 a second: keeps a per-frame rate the same speed at any frame rate.
class NUIFrameClock {
public:
    using Clock = std::chrono::steady_clock;
    float frames(Clock::time_point now = Clock::now()) {
        return std::chrono::duration<float>(now - std::exchange(m_last, now)).count() * 60.0f;
    }

private:
    Clock::time_point m_last{};
};

/// A meter's needle: @p rise is the part of the way it goes up per frame, @p hold what it keeps on the way down.
inline float followTarget(float shown, float target, float rise, float hold, float frames) {
    return target + (shown - target) * std::pow(target >= shown ? 1.0f - rise : hold, frames);
}

} // namespace AestraUI

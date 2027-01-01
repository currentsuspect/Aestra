// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "NUIAnimation.h"
#include <algorithm>
#include <cmath>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace AestraUI {

// NUIAnimation Implementation
NUIAnimation::NUIAnimation()
    : duration_(300.0f)
    , delay_(0.0f)
    , progress_(0.0f)
    , startValue_(0.0f)
    , endValue_(1.0f)
    , currentValue_(0.0f)
    , easing_(NUIEasingType::EaseOutCubic)
    , direction_(NUIAnimationDirection::Forward)
    , state_(NUIAnimationState::Stopped)
    , loop_(false)
    , reverse_(false)
    , pausedDuration_(0.0f)
{
}

void NUIAnimation::start() {
    if (state_ == NUIAnimationState::Running) return;
    
    state_ = NUIAnimationState::Running;
    startTime_ = std::chrono::high_resolution_clock::now();
    pausedDuration_ = 0.0f;
    progress_ = 0.0f;
    reverse_ = false;
}

void NUIAnimation::stop() {
    state_ = NUIAnimationState::Stopped;
    progress_ = 0.0f;
    currentValue_ = startValue_;
}

void NUIAnimation::pause() {
    if (state_ == NUIAnimationState::Running) {
        state_ = NUIAnimationState::Paused;
        pauseTime_ = std::chrono::high_resolution_clock::now();
    }
}

void NUIAnimation::resume() {
    if (state_ == NUIAnimationState::Paused) {
        state_ = NUIAnimationState::Running;
        auto now = std::chrono::high_resolution_clock::now();
        pausedDuration_ += std::chrono::duration<float, std::milli>(now - pauseTime_).count();
    }
}

void NUIAnimation::reset() {
    stop();
    currentValue_ = startValue_;
}

} // namespace AestraUI

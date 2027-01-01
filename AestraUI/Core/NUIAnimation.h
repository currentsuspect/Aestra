// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUITypes.h"
#include <functional>
#include <chrono>
#include <vector>

namespace AestraUI {

// Easing function types
enum class NUIEasingType {
    Linear,
    EaseIn,
    EaseOut,
    EaseInOut,
    EaseOutCubic,
    EaseInCubic,
    EaseInOutCubic,
    EaseOutElastic,
    EaseInElastic,
    EaseInOutElastic,
    EaseOutBounce,
    EaseInBounce,
    EaseInOutBounce
};

// Animation state
enum class NUIAnimationState {
    Stopped,
    Running,
    Paused,
    Completed
};

// Animation direction
enum class NUIAnimationDirection {
    Forward,
    Reverse,
    Alternate
};

// Animation class for smooth property transitions
class NUIAnimation {
public:
    NUIAnimation();
    ~NUIAnimation() = default;

    // Animation control
    void start();
    void stop();
    void pause();
    void resume();
    void reset();

    // Getters
    float getCurrentValue() const { return currentValue_; }
    float getProgress() const { return progress_; }
    NUIAnimationState getState() const { return state_; }
    bool isRunning() const { return state_ == NUIAnimationState::Running; }
    bool isCompleted() const { return state_ == NUIAnimationState::Completed; }

private:
    // Animation properties
    float duration_;
    float delay_;
    float progress_;
    float startValue_;
    float endValue_;
    float currentValue_;
    
    NUIEasingType easing_;
    NUIAnimationDirection direction_;
    NUIAnimationState state_;
    bool loop_;
    bool reverse_;

    // Timing
    std::chrono::high_resolution_clock::time_point startTime_;
    std::chrono::high_resolution_clock::time_point pauseTime_;
    float pausedDuration_;

    // Callbacks
    std::function<void(float)> onUpdate_;
    std::function<void()> onComplete_;
};

} // namespace AestraUI

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// NUIProgressFill — FD-106: the control you pressed is the progress bar.
//
// A button or a menu row that is running a long job fills left to right with the job's progress. This is the model of
// that fill (the widget only draws shown()): it eases toward the progress it is told, never runs backwards while the
// job runs, never jumps, and goes away at once when told there is no job. No glow, no lift: a plain flat fill.

#include <algorithm>
#include <cmath>

namespace AestraUI {

class NUIProgressFill {
public:
    /// The job's progress, 0..1. A negative value means "no job": the fill disappears now.
    void set(float target) {
        if (!(target >= 0.0f)) {
            active_ = false;
            target_ = 0.0f;
            shown_ = 0.0f;
            return;
        }
        active_ = true;
        target_ = std::min(target, 1.0f);
    }

    /// Ease toward the target. ~10 per second: a 0.5 gap closes by half in 70 ms.
    /// @return true while the fill is still moving (the owner repaints).
    bool update(float seconds) {
        if (!active_)
            return false;
        const float before = shown_;
        const float gap = target_ - shown_;
        if (gap > 0.0f) {
            shown_ += gap * (1.0f - std::exp(-10.0f * std::max(0.0f, seconds)));
            if (target_ - shown_ < 0.0005f)
                shown_ = target_;
        }
        return shown_ != before;
    }

    bool active() const { return active_; }
    float shown() const { return active_ ? shown_ : 0.0f; }
    float target() const { return target_; }

private:
    bool active_ = false;
    float target_ = 0.0f;
    float shown_ = 0.0f;
};

} // namespace AestraUI

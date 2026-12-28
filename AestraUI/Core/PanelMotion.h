// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <algorithm>
#include <cmath>

namespace AestraUI {

/**
 * @brief How a floating panel opens and closes (owner-approved motion spec, 13 Dec 2026): it fades in and grows from
 *        97% over the Normal duration on ease-out, and fades out and settles to 98% over the Fast duration on
 *        ease-in. Pure: the panel feeds it time and reads opacity and scale.
 *
 * One number, how visible the panel is (0..1), moves toward the target. Reversing mid-way (opened again while it is
 * closing) keeps the shown value where it is and carries on from there, so nothing jumps. A duration of 0 (reduced
 * motion) snaps.
 */
class PanelMotion {
public:
    enum class Phase { Hidden, Opening, Shown, Closing };

    /// Durations in ms; the panel passes the theme's durationNormal (open) and durationFast (close).
    void setDurations(float openMs, float closeMs) {
        m_openMs = std::max(0.0f, openMs);
        m_closeMs = std::max(0.0f, closeMs);
    }

    void open() {
        if (m_phase == Phase::Shown || m_phase == Phase::Opening) return;
        const float shown = amount();
        m_phase = Phase::Opening;
        m_t = 1.0f - std::cbrt(1.0f - shown); // the ease-out time that shows the same amount
        if (m_openMs <= 0.0f) finish(Phase::Shown);
    }

    void close() {
        if (m_phase == Phase::Hidden || m_phase == Phase::Closing) return;
        const float shown = amount();
        m_phase = Phase::Closing;
        m_t = std::cbrt(shown); // the ease-in time that shows the same amount (1 = fully shown)
        if (m_closeMs <= 0.0f) finish(Phase::Hidden);
    }

    /// Advance by @p dtSeconds. True while it is still moving (the caller repaints).
    bool update(double dtSeconds) {
        const float dtMs = static_cast<float>(dtSeconds * 1000.0);
        if (m_phase == Phase::Opening) {
            m_t = std::min(1.0f, m_t + dtMs / std::max(1.0f, m_openMs));
            if (m_t >= 1.0f) finish(Phase::Shown);
        } else if (m_phase == Phase::Closing) {
            m_t = std::max(0.0f, m_t - dtMs / std::max(1.0f, m_closeMs));
            if (m_t <= 0.0f) finish(Phase::Hidden);
        }
        return moving();
    }

    Phase phase() const { return m_phase; }
    bool moving() const { return m_phase == Phase::Opening || m_phase == Phase::Closing; }
    bool closing() const { return m_phase == Phase::Closing; }
    /// The panel is gone once a close has finished.
    bool hidden() const { return m_phase == Phase::Hidden; }

    /// How visible it is now, eased: the panel's opacity.
    float amount() const {
        switch (m_phase) {
        case Phase::Hidden: return 0.0f;
        case Phase::Shown: return 1.0f;
        case Phase::Opening: { const float u = 1.0f - m_t; return 1.0f - u * u * u; } // ease-out cubic
        case Phase::Closing: return m_t * m_t * m_t;                                    // ease-in cubic
        }
        return 1.0f;
    }

    /// Its scale about its centre: 97% -> 100% opening, 100% -> 98% closing.
    float scale() const {
        const float a = amount();
        return m_phase == Phase::Closing ? 0.98f + 0.02f * a : 0.97f + 0.03f * a;
    }

    /// Start already shown (a panel that is visible when the motion is attached, or a restored layout).
    void setShown() { finish(Phase::Shown); }

private:
    void finish(Phase p) {
        m_phase = p;
        m_t = (p == Phase::Shown) ? 1.0f : 0.0f;
    }

    Phase m_phase{Phase::Hidden};
    float m_t{0.0f};
    float m_openMs{250.0f};
    float m_closeMs{150.0f};
};

} // namespace AestraUI

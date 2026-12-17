// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// Who may hold the one preview voice right now. Header-only and UI-thread only, so the rule is testable without a
// window (and nothing here ever runs on the audio thread).
//
// The browser's file preview and the clip editor's "Play clip" share the single PreviewEngine voice, the Audition
// hub plays through its own engine over the same exclusive surface, and the Sample Editor's Preview sounds a unit
// through the main graph. A version's bounce (the Versions dock, Bring over's Listen) plays on the PreviewEngine
// voice too. None of them knew when another took over: starting the clip left the browser's
// "playing" state (and playhead) running on the clip's audio, and starting a browser preview left the clip
// editor drawing a playhead over the browser file. The coordinator makes the hand-over explicit: claiming calls
// ONLY the previous owner's registered stop callback, and that callback resets ITS OWN UI state — never the
// engine voice the new owner is about to start (a callback that stopped the engine would kill the new voice).
// Stopping is separate: an owner releases when IT stops its own voice, and may stop that voice only while it
// still owns it. Momentary auditions (piano-roll key presses, the Rumble pad) are not owners and never claim.

#include <array>
#include <cstddef>
#include <functional>

enum class PreviewOwner { None, BrowserPreview, ClipEditor, Audition, SampleEditor, Versions };

class PreviewOwnership {
public:
    PreviewOwner current() const { return m_current; }

    /// Hand the preview voice to @p owner; returns the previous owner. When the owner changes, the previous
    /// owner's stop callback runs first (once), so its UI state is reset before the new owner starts its voice.
    /// Claiming the current owner again calls nothing.
    PreviewOwner claim(PreviewOwner owner) {
        const PreviewOwner previous = m_current;
        if (owner == previous)
            return previous;
        if (previous != PreviewOwner::None) {
            if (auto& callback = m_callbacks[index(previous)])
                callback();
        }
        m_current = owner;
        return previous;
    }

    /// Give the voice up, but only if @p owner is the one holding it. A release from anyone else is ignored, so
    /// a late stop from a taken-over owner cannot clear the new owner's claim.
    void release(PreviewOwner owner) {
        if (m_current == owner)
            m_current = PreviewOwner::None;
    }

    /// Register (or replace) the UI-state reset @c claim runs when @p owner is taken over from. UI thread only;
    /// the callback must not stop the shared engine voice.
    void setStopCallback(PreviewOwner owner, std::function<void()> callback) {
        if (owner != PreviewOwner::None)
            m_callbacks[index(owner)] = std::move(callback);
    }

private:
    static constexpr std::size_t index(PreviewOwner owner) { return static_cast<std::size_t>(owner); }

    PreviewOwner m_current{PreviewOwner::None};
    std::array<std::function<void()>, 6> m_callbacks{}; // indexed by owner; slot 0 (None) unused
};

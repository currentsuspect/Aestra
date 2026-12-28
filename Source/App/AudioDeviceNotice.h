// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// What the user is told when the audio interface drops out and comes back (#650, FD-64).
// Pure, so the wording and the "say it once" rule are testable without a window. Main thread only.
#pragma once

#include <string>
#include <utility>

namespace Aestra {

struct AudioDeviceNotice {
    bool show = false;
    std::string text;
    bool lasting = false; ///< there is no sound for as long as this is true: it stays, with a way to the audio settings
    bool needsRestart = false; ///< the audio settings can't fix it: no button to them
};

class AudioDeviceNoticeState {
public:
    /// The interface was lost and Aestra is running on the silent safety driver. Said once per loss.
    AudioDeviceNotice onLost() {
        if (m_substituted) return {};
        m_substituted = true;
        return {true, "No sound: your audio interface disconnected", true};
    }

    /// Output is on a real device again. Only said if we told the user it had gone.
    AudioDeviceNotice onRestored(const std::string& deviceName) {
        if (!m_substituted) return {};
        m_substituted = false;
        return {true, deviceName.empty() ? "Sound is back" : "Sound is back: " + deviceName};
    }

    /// Startup: no real audio device could be opened, so Aestra is running on the silent driver. Said once.
    /// The technical reason goes to the log; the user is told what it means and what to try.
    /// @p canPick: the audio system is up and only the device would not open, so the settings can fix it. Otherwise
    /// nothing in Aestra can, and the notice says what does.
    AudioDeviceNotice onUnavailableAtStart(bool canPick) {
        if (m_unavailableAtStartSaid) return {};
        m_unavailableAtStartSaid = m_unavailableAtStartShowing = true;
        if (canPick) return {true, "No sound: Aestra couldn't open your audio device", true};
        return {true, "No sound: connect an audio device, then restart Aestra", true, true};
    }

    /// A stream started later on. True when the startup notice is up and has just become wrong.
    bool onStartedAfterAll() { return std::exchange(m_unavailableAtStartShowing, false); }

    bool substituted() const { return m_substituted; }

private:
    bool m_substituted = false;
    bool m_unavailableAtStartSaid = false;
    bool m_unavailableAtStartShowing = false;
};

} // namespace Aestra

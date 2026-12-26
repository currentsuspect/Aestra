// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

namespace Aestra {

/// Whether an autosave goes ahead when a plugin's settings could not be read (26 Dec 2026). A busy plugin gets one more
/// try, so a good recovery file is not replaced for nothing. After that the song is written with the plugin's last good
/// settings: a crashed one never answers again, and refusing for ever left the rest of the session without autosave.
/// One is shared by every copy of the function that autosaves: the journal copies it for each entry it writes.
class AutosavePatience {
public:
    /// @param missed a plugin's settings are missing from this autosave
    /// @param closing it may just not have had the time to answer: keep the file there is
    bool goAhead(bool missed, bool closing = false) {
        if (missed && closing) return false;
        const bool again = m_missedBefore;
        m_missedBefore = missed;
        return !missed || again;
    }

private:
    bool m_missedBefore{false};
};

} // namespace Aestra

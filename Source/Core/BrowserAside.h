// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

namespace Aestra {

/**
 * @brief The sound browser steps aside while Audition is open, and comes back as the producer left it.
 *
 * What is saved between sessions is what the producer chose, never the browser being out of Audition's way: quitting
 * from Audition used to save it as hidden, so the next session had no browser at all.
 */
class BrowserAside {
public:
    /// Audition opened over a browser that was showing or not. Opening it twice changes nothing.
    void enter(bool visible) {
        if (!m_aside) m_chosen = visible;
        m_aside = true;
    }
    /// Audition closed: whether the browser shows now. @p visible when it was not open.
    bool leave(bool visible) {
        const bool show = m_aside ? m_chosen : visible;
        m_aside = false;
        return show;
    }
    /// What the producer chose, whatever is on the screen now.
    bool chosen(bool visible) const { return m_aside ? m_chosen : visible; }
    /// The producer (or a restored session) asks for it shown or hidden: whether it shows now. Kept for later in Audition.
    bool ask(bool wanted) {
        if (!m_aside) return wanted;
        m_chosen = wanted;
        return false;
    }

private:
    bool m_aside = false;
    bool m_chosen = true;
};

} // namespace Aestra

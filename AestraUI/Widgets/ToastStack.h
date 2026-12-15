// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// The toast policy, header-only so it is testable in every CI lane. One rule for every message:
//
//   - a toast stays as long as its text takes to read: the owner's T = T_base + (W / R) x 1000 ms
//     (toastSecondsFor); no caller picks its own (13 Dec 2026)
//   - up to kMaxToasts show at once, newest at the bottom, older ones stacked above it
//   - a fourth message pushes the oldest off the top at once, rather than waiting its turn
//   - the same text as one already showing moves that one to the bottom and restarts its time,
//     so a repeated action never stacks copies of itself
//   - a toast with buttons (ActionToastTimer) stays kActionToastSeconds and holds while the pointer is over it

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace AestraUI {

// The owner's reading-time formula (13 Dec 2026):  T = T_base + (W / R) x 1000  (milliseconds)
//   T_base: time to notice the toast and look at it; W: words in the text; R: reading speed, 4 words a second.
inline constexpr double kToastBaseMs = 2000.0;   ///< T_base
inline constexpr double kWordsPerSecond = 4.0;   ///< R (240 words a minute, the adult average)
inline constexpr double kToastMaxSeconds = 10.0; ///< the owner's 8-10 s cap for ordinary notifications (32 words)
inline constexpr double kToastSeconds = kToastBaseMs / 1000.0; ///< what an empty text gets: T_base alone
inline constexpr std::size_t kMaxToasts = 3;

/// How long @p text stays, in seconds: T = T_base + (W / R) x 1000 ms, at most kToastMaxSeconds.
inline double toastSecondsFor(const std::string& text) {
    std::size_t words = 0;
    bool inWord = false;
    for (const char c : text) {
        const bool space = c == ' ' || c == '\n' || c == '\t';
        if (!space && !inWord) ++words;
        inWord = !space;
    }
    const double ms = kToastBaseMs + (static_cast<double>(words) / kWordsPerSecond) * 1000.0;
    return std::min(ms / 1000.0, kToastMaxSeconds);
}

struct ToastEntry {
    std::string text;
    double age = 0.0;                ///< seconds of lifetime used (stands still while held)
    double duration = kToastSeconds; ///< how long it stays (toastSecondsFor its text)
    double fadeAge = 0.0;            ///< seconds on screen for the fade-in: advances even while held, so a
                                     ///< toast pushed during a hold still fades in instead of sitting invisible
};

class ToastStack {
public:
    /// Oldest first, so the last entry is the newest and sits at the bottom.
    const std::vector<ToastEntry>& entries() const { return m_entries; }
    bool empty() const { return m_entries.empty(); }

    void push(const std::string& text) {
        m_entries.erase(std::remove_if(m_entries.begin(), m_entries.end(),
                                       [&](const ToastEntry& e) { return e.text == text; }),
                        m_entries.end());
        m_entries.push_back({text, 0.0, toastSecondsFor(text), 0.0});
        if (m_entries.size() > kMaxToasts) m_entries.erase(m_entries.begin(), m_entries.end() - kMaxToasts);
    }

    /// While the pointer is over a toast the time stands still for all of them (owner, 13 Dec 2026).
    void setHeld(bool held) { m_held = held; }
    bool held() const { return m_held; }

    /// Ages every toast and drops the ones that have had their time. True when the stack changed.
    /// While held, lifetimes stand still but fade-ins keep running (see fadeAge).
    bool update(double dt) {
        for (auto& e : m_entries) e.fadeAge += dt;
        if (m_held) return false;
        for (auto& e : m_entries) e.age += dt;
        const std::size_t before = m_entries.size();
        m_entries.erase(std::remove_if(m_entries.begin(), m_entries.end(),
                                       [](const ToastEntry& e) { return e.age >= e.duration; }),
                        m_entries.end());
        return m_entries.size() != before;
    }

private:
    std::vector<ToastEntry> m_entries;
    bool m_held = false;
};

/// A toast with buttons (the "no sound yet" notice): it stays 6 s, and the time stands still while the pointer is over it.
inline constexpr double kActionToastSeconds = 6.0;

class ActionToastTimer {
public:
    void setHovered(bool hovered) { m_hovered = hovered; }
    /// Ages the toast unless the pointer is over it. True once it has had its time.
    bool update(double dt) {
        if (!m_hovered) m_age += dt;
        return m_age >= kActionToastSeconds;
    }
    /// Seconds of its time already used (stands still while hovered), for the fades.
    double age() const { return m_age; }

private:
    double m_age = 0.0;
    bool m_hovered = false;
};

} // namespace AestraUI

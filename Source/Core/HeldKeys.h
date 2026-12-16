// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <unordered_set>

/// Which keys are down right now, so a held key's repeated key-downs can be told from fresh presses (PR #1604
/// review): the platforms send a held key as press after press with no release between, and the file picker must not
/// let the Enter that asked "replace it?" also answer it.
namespace Aestra {

class HeldKeys {
public:
    /// A key went down. @return true when it was already down (a repeat from holding it), false for a fresh press.
    bool press(int key) { return !m_down.insert(key).second; }
    /// A key came up: its next press is a fresh one.
    void release(int key) { m_down.erase(key); }
    /// The window lost focus: releases may never arrive, so nothing counts as held any more.
    void clear() { m_down.clear(); }

private:
    std::unordered_set<int> m_down;
};

} // namespace Aestra

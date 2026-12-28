// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

namespace Aestra {
namespace KeyRouting {

inline bool isSaveChord(bool pressed, bool ctrl, bool shift, bool alt, bool isS) {
    return pressed && ctrl && !shift && !alt && isS;
}

/**
 * @brief Does the app see a key before the focused widget does?
/**
 * @brief Does the app see a key before the focused widget does?
 *
 * The one rule both key dispatchers follow (AestraWindowManager and AestraRootComponent). Releases go first (note
 * latches must hear them even after focus moved), and so do Ctrl chords (undo must not be swallowed by a widget).
 * Space and the selection keys (Escape, Delete, Backspace, F2) go first only when no text field is being typed in:
 * otherwise Escape cancelled the piano roll's selection instead of the field you were typing a gain into, and
 * Backspace could reach a panel's delete instead of the character before the caret.
 */
inline bool appKeyGoesFirst(bool released, bool ctrl, bool isSpace, bool isSelectionKey, bool typingInField)
{
    if (released || ctrl)
        return true;
    if (typingInField)
        return false;
    return isSpace || isSelectionKey;
}

} // namespace KeyRouting
} // namespace Aestra

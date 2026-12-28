// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

/// Where a typed character goes (owner, 16 Dec 2026: the save window's Name field took no typing). A sheet (Open a
/// project, the file picker) blocks the root tree, but its own search and name fields still need the characters, so
/// the platform bridge hands every character to the app and this decides; the bridge used to drop them all while
/// the root was blocked, which left every field on a sheet deaf.
namespace Aestra::CharacterRoute {

enum class To { Nothing, Sheet, Focused };

/// @param codepoint the typed character. Printable ASCII goes to whoever types; a letter beyond it (é, ñ) goes only to
/// a sheet, which can tell you it can't take it yet, since no field keeps it (PR #1604 review)
/// @param sheetVisible a sheet is up: it takes the character
/// @param otherModalVisible a dialog without text fields blocks the root (recovery, missing audio, confirm, about)
/// @param inputHeld input is held for a moment (a bounce)
/// @return who hears it
inline To route(unsigned int codepoint, bool sheetVisible, bool otherModalVisible, bool inputHeld) {
    if (codepoint < 32 || codepoint == 127 || (codepoint >= 0x80 && codepoint < 0xA0)) return To::Nothing;
    if (sheetVisible) return To::Sheet;
    if (codepoint > 126) return To::Nothing;
    if (otherModalVisible || inputHeld) return To::Nothing;
    return To::Focused;
}

} // namespace Aestra::CharacterRoute

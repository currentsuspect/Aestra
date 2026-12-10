// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Who hears a key first, the app or the focused widget (KeyRouting.h). Owner report 30 Nov: Escape in the mixer's
// type-a-gain field cancelled the piano roll's selection instead of the field, because the selection keys went to
// the app before the field being typed in.

#include "KeyRouting.h"

#include <iostream>
#include <string>

using Aestra::KeyRouting::appKeyGoesFirst;
using Aestra::KeyRouting::isSaveChord;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << "  " << (ok ? "PASS " : "FAIL ") << what << "\n";
    if (!ok)
        ++g_failures;
}
} // namespace

int main() {
    // released, ctrl, space, selectionKey, typing
    check(!appKeyGoesFirst(false, false, false, true, true), "Escape/Delete/Backspace while typing: the field first");
    check(!appKeyGoesFirst(false, false, true, false, true), "Space while typing: the field first (it types a space)");
    check(appKeyGoesFirst(false, false, false, true, false), "Escape/Delete with no field: the app first (selection)");
    check(appKeyGoesFirst(false, false, true, false, false), "Space with no field: the app first (play/stop)");
    check(appKeyGoesFirst(false, true, false, false, true), "Ctrl chords go to the app even while typing (undo)");
    check(appKeyGoesFirst(true, false, false, false, true), "releases always reach the app (note latches)");
    check(!appKeyGoesFirst(false, false, false, false, false), "an ordinary key: the focused widget first");

    // Ctrl+S saves. pressed, ctrl, shift, alt, isS.
    check(isSaveChord(true, true, false, false, true), "Ctrl+S press: save");
    check(!isSaveChord(false, true, false, false, true), "Ctrl+S release: no save");
    check(!isSaveChord(true, false, false, false, true), "S alone: no save");
    check(!isSaveChord(true, true, true, false, true), "Ctrl+Shift+S: not save (Save As stays free)");
    check(!isSaveChord(true, true, false, true, true), "Ctrl+Alt+S: no save");
    check(!isSaveChord(true, true, false, false, false), "Ctrl+D: no save");
    std::cout << (g_failures == 0 ? "ALL PASS\n" : "FAILURES\n");
    return g_failures == 0 ? 0 : 1;
}

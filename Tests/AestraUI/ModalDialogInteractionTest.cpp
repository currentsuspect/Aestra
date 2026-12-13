// © 2026 Aestra Studios — All Rights Reserved.

#include "Widgets/AestraPanelWindow.h"
#include "ConfirmationDialog.h"
#include "NUIThemeSystem.h"
#include "RecoveryDialog.h"

#include <iostream>

using namespace Aestra;
using namespace AestraUI;

namespace {

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cout << "[FAIL] " << message << '\n';
        ++failures;
    }
}

NUIMouseEvent leftButton(float x, float y, bool pressed) {
    NUIMouseEvent event;
    event.type = pressed ? NUIMouseEventType::Down : NUIMouseEventType::Up;
    event.position = {x, y};
    event.button = NUIMouseButton::Left;
    event.pressed = pressed;
    event.released = !pressed;
    return event;
}

void testRecoveryRequiresMatchingPressAndRelease() {
    RecoveryDialog dialog;
    dialog.setBounds({0.0f, 0.0f, 800.0f, 600.0f});
    RecoveryResponse response = RecoveryResponse::None;
    int callbacks = 0;
    dialog.show("", [&](RecoveryResponse value) {
        response = value;
        ++callbacks;
    });

    // The card says where its buttons are; copying its geometry here broke on every restyle.
    const auto lastSaved = dialog.buttonRect(RecoveryResponse::OpenLastSaved);
    const float discardX = lastSaved.x + lastSaved.width * 0.5f;
    const float buttonY = lastSaved.y + lastSaved.height * 0.5f;

    check(dialog.onMouseEvent(leftButton(discardX, buttonY, true)), "recovery consumes the button press");
    check(dialog.isDialogVisible() && callbacks == 0, "recovery waits for the matching release");
    check(dialog.onMouseEvent(leftButton(discardX, buttonY, false)), "recovery consumes the button release");
    check(!dialog.isDialogVisible() && response == RecoveryResponse::OpenLastSaved && callbacks == 1,
          "one recovery click activates Open last saved version exactly once");
}

void testConfirmationReleaseCannotEscapeModal() {
    ConfirmationDialog dialog;
    dialog.setBounds({0.0f, 0.0f, 800.0f, 600.0f});
    DialogResponse response = DialogResponse::None;
    int callbacks = 0;
    dialog.show("Unsaved Changes", "Save before closing?", [&](DialogResponse value) {
        response = value;
        ++callbacks;
    });

    // The dialog says where its buttons are; copying its geometry here broke on every restyle.
    const auto dontSave = dialog.buttonRect(DialogResponse::DontSave);
    const float dontSaveX = dontSave.x + dontSave.width * 0.5f;
    const float buttonY = dontSave.y + dontSave.height * 0.5f;
    dialog.onMouseEvent(leftButton(dontSaveX, buttonY, true));
    dialog.onMouseEvent(leftButton(dontSaveX, buttonY, false));
    check(!dialog.isDialogVisible() && response == DialogResponse::DontSave && callbacks == 1,
          "confirmation consumes the full click and activates Don't Save once");
}

bool overlaps(const NUIRect& a, const NUIRect& b) {
    return a.x < b.right() && b.x < a.right() && a.y < b.bottom() && b.y < a.bottom();
}

// No bleed (owner, 13 Dec 2026): at a narrow window the answers stack instead of hiding one another, and every one
// stays inside the window. The 400 px case hid "Start a new project" behind "Recover as an alt".
void testNarrowWindowAnswersNeverOverlap() {
    for (const float w : {400.0f, 520.0f, 900.0f}) {
        RecoveryDialog card;
        card.setBounds({0.0f, 0.0f, w, 640.0f});
        RecoveryInfo::Info info;
        info.autosaveMs = {1797200000000ull, 1797200060000ull};
        info.detail = "No version of this project has been saved yet.";
        card.show("", [](RecoveryResponse) {}, info);
        const NUIRect a = card.buttonRect(RecoveryResponse::Recover), b = card.buttonRect(RecoveryResponse::RecoverAsAlt),
                      c = card.buttonRect(RecoveryResponse::OpenLastSaved);
        check(!overlaps(a, b) && !overlaps(a, c) && !overlaps(b, c), "recovery answers never overlap at any width");
        check(a.x >= 0.0f && c.x >= 0.0f && a.right() <= w && b.right() <= w && c.right() <= w, "recovery answers stay inside the window");

        ConfirmationDialog prompt;
        prompt.setBounds({0.0f, 0.0f, w, 640.0f});
        prompt.showVersionSwitch("Unsaved work", "Save before switching?", [](DialogResponse) {});
        const NUIRect s1 = prompt.buttonRect(DialogResponse::Save), s2 = prompt.buttonRect(DialogResponse::SaveAsBranch),
                      s3 = prompt.buttonRect(DialogResponse::Cancel), s4 = prompt.buttonRect(DialogResponse::DontSave);
        check(!overlaps(s1, s2) && !overlaps(s1, s3) && !overlaps(s1, s4) && !overlaps(s2, s3) && !overlaps(s2, s4) && !overlaps(s3, s4),
              "version-switch answers never overlap at any width");
        check(s4.x >= 0.0f && s1.right() <= w, "version-switch answers stay inside the window");
    }
}

} // namespace

int main() {
    testRecoveryRequiresMatchingPressAndRelease();
    testConfirmationReleaseCannotEscapeModal();
    testNarrowWindowAnswersNeverOverlap();

    if (failures == 0) {
        std::cout << "Modal dialog interaction tests passed\n";
        return 0;
    }
    std::cout << failures << " modal dialog interaction test(s) failed\n";
    return 1;
}

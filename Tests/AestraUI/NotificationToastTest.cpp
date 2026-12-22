// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// NotificationToastTest: a notice about a state that lasts (no sound) stays until it is answered or over.
#include "NotificationToast.h"

#include <iostream>
#include <string>

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "PASS: " : "FAIL: ") << what << "\n";
    if (!ok) ++g_failures;
}
AestraUI::ActionToastSpec spec(const std::string& text, bool stays, int* closed = nullptr) {
    AestraUI::ActionToastSpec s;
    s.text = text;
    s.primaryLabel = "Audio settings";
    s.stays = stays;
    if (closed) s.onClose = [closed] { ++*closed; };
    return s;
}
} // namespace

int main() {
    AestraUI::NotificationToast toast;
    int closed = 0;
    toast.showAction(spec("Passing", false, &closed));
    toast.onUpdate(60.0);
    check(!toast.actionShowing() && closed == 1, "a passing notice leaves when its time is up");
    toast.showAction(spec("No sound", true, &closed));
    toast.onUpdate(600.0);
    check(toast.actionShowing() && closed == 1, "a lasting one is still there ten minutes later");
    toast.showAction(spec("Passing", false));
    toast.dismissLasting();
    check(!toast.actionShowing(), "a passing notice did not push it off, and it goes when its cause is over");
    toast.showAction(spec("Passing", false));
    toast.dismissLasting();
    check(toast.actionShowing(), "the end of that cause leaves other notices alone");
    return g_failures ? 1 : 0;
}

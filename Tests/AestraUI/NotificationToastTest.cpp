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

    // The app updates its content twice a frame, each time with the whole frame: a notice still gets its full 6 seconds.
    AestraUI::NotificationToast timed;
    double now = 100.0;
    timed.setClock([&now] { return now; });
    timed.setVisible(false);
    const auto run = [&](double seconds) {
        for (int frame = 0; frame < static_cast<int>(seconds * 60.0 + 0.5); ++frame) {
            now += 1.0 / 60.0;
            timed.onUpdate(1.0 / 60.0);
            timed.onUpdate(1.0 / 60.0);
        }
    };
    timed.showAction(spec("Vital stopped working", false));
    run(5.5);
    check(timed.actionShowing(), "a notice updated twice a frame is still there after 5.5 seconds");
    run(1.0);
    check(!timed.actionShowing(), "and gone after 6.5");
    now += 3600.0; // hidden for an hour, not updated
    timed.showAction(spec("Later", false));
    run(5.5);
    check(timed.actionShowing(), "time spent hidden does not count against the next notice");
    timed.dismissAction();
    timed.show("Added a sound to the Arsenal"); // 6 words: 3.5 seconds
    run(3.2);
    check(!timed.stack().empty(), "a text message keeps its reading time too");
    run(0.6);
    check(timed.stack().empty(), "and leaves after it");
    return g_failures ? 1 : 0;
}

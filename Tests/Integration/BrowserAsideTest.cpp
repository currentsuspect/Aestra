// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The sound browser around Audition: found 24 Dec 2026, when quitting from Audition lost it for the next session.
#include "BrowserAside.h"

#include <cstdio>

int main() {
    int failed = 0;
    const auto check = [&](bool ok, const char* what) {
        std::printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
        if (!ok) ++failed;
    };
    Aestra::BrowserAside a;
    check(a.chosen(true) && !a.chosen(false), "outside Audition, what is on the screen is what was chosen");
    a.enter(true);
    check(a.chosen(false), "quitting from Audition saves the browser as showing");
    a.enter(false);
    check(a.chosen(false), "opening Audition again while it is open changes nothing");
    check(a.leave(false), "leaving Audition brings it back");
    check(!a.leave(false) && a.leave(true), "leaving when it was not open changes nothing");
    a.enter(false);
    check(!a.chosen(false) && !a.leave(false), "a browser the producer had hidden stays hidden");
    a.enter(true);
    check(!a.ask(true), "a session restored into Audition does not put the browser over it");
    check(!a.ask(!a.chosen(false)) && !a.leave(false), "F4 inside Audition hides it for when Audition closes");
    check(a.ask(true) && !a.ask(false), "outside Audition it does as asked");
    std::printf(failed ? "FAILED\n" : "ALL PASSED\n");
    return failed ? 1 : 0;
}

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// #650 (FD-64): the words the user sees when the audio interface drops out and returns, and that each is said once.
#include "App/AudioDeviceNotice.h"

#include <iostream>

namespace {
int g_failures = 0;
void check(bool cond, const std::string& label) {
    std::cout << (cond ? "PASS: " : "FAIL: ") << label << "\n";
    if (!cond) ++g_failures;
}
} // namespace

int main() {
    using Aestra::AudioDeviceNoticeState;
    {
        AudioDeviceNoticeState s;
        const auto lost = s.onLost();
        check(lost.show, "a lost interface is announced");
        check(lost.text == "No sound: your audio interface disconnected", "lost wording is plain and says what it means");
        check(lost.lasting, "it stays: there is no sound until the interface is back");
        check(!s.onLost().show, "a loss is announced once, not on every report");
        const auto back = s.onRestored("Scarlett 2i2");
        check(!back.lasting, "the good news passes");
        check(back.show && back.text == "Sound is back: Scarlett 2i2", "restore names the device");
        check(!s.substituted(), "state is clear after the restore");
    }
    {
        AudioDeviceNoticeState s;
        check(!s.onRestored("X").show, "a restore with nothing announced stays quiet");
        s.onLost();
        check(s.onRestored("").text == "Sound is back", "an unnamed device is still reported");
        check(s.onLost().show, "a second loss after a restore is announced again");
    }
    {
        // Startup with no real device (#1274): said once, in plain words, and apart from the lost/restored pair.
        AudioDeviceNoticeState s;
        const auto none = s.onUnavailableAtStart(true);
        check(none.show, "no device at startup is announced");
        check(none.text == "No sound: Aestra couldn't open your audio device", "startup wording says what happened");
        check(none.lasting && !none.needsRestart, "it stays, with its button to the audio settings");
        const auto nothing = AudioDeviceNoticeState{}.onUnavailableAtStart(false);
        check(nothing.text == "No sound: connect an audio device, then restart Aestra" && nothing.needsRestart,
              "with no audio system at all it says what does help");
        check(!s.onUnavailableAtStart(true).show, "the startup message is said once");
        check(s.onStartedAfterAll(), "sound that starts later takes the message away");
        check(!s.onStartedAfterAll() && !AudioDeviceNoticeState{}.onStartedAfterAll(), "once, and only when it was said");
        check(!s.substituted(), "it does not pretend an interface was lost");
        check(!s.onRestored("X").show, "nothing 'is back' follows a startup that never had a device");
    }
    std::cout << (g_failures == 0 ? "ALL PASSED\n" : "FAILURES: " + std::to_string(g_failures) + "\n");
    return g_failures == 0 ? 0 : 1;
}

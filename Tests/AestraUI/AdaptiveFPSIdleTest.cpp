// © 2026 Aestra Studios — All Rights Reserved.
//
// SPEC 3 §4: after input, the adaptive-FPS governor must fall idle once the idle timeout
// passes. It used to latch: the idle timer only advanced while "user active" was false, and
// that flag only cleared once the timer passed the timeout, so after the first mouse move
// getIdleTime() stayed 0 forever and the render gate presented every frame of an untouched
// app. A short timeout keeps this test to a few tens of milliseconds.

#include "Core/NUIAdaptiveFPS.h"
#include "Core/NUIComponent.h"
#include "Core/NUIFrameClock.h"

#include <cmath>
#include <chrono>
#include <iostream>
#include <thread>

namespace {
int g_failures = 0;
void check(bool ok, const char* what) {
    std::cout << (ok ? "PASS: " : "FAIL: ") << what << "\n";
    if (!ok) ++g_failures;
}
void frame(AestraUI::NUIAdaptiveFPS& fps) {
    const auto start = fps.beginFrame();
    fps.endFrame(start, 1.0 / 60.0);
}
} // namespace

int main() {
    using namespace std::chrono_literals;
    AestraUI::NUIAdaptiveFPS::Config config;
    config.idleTimeout = 0.05; // 50 ms
    AestraUI::NUIAdaptiveFPS fps(config);

    fps.signalActivity(AestraUI::NUIAdaptiveFPS::ActivityType::MouseMove);
    frame(fps);
    check(fps.getIdleTime() < 0.05, "right after input the governor is active (idle time below the timeout)");

    // Frames keep running with no further input, as they do at idle.
    for (int i = 0; i < 6; ++i) {
        std::this_thread::sleep_for(15ms);
        frame(fps);
    }
    check(fps.getIdleTime() >= 0.05, "with no input for longer than the timeout, the governor goes idle");

    fps.signalActivity(AestraUI::NUIAdaptiveFPS::ActivityType::KeyPress);
    frame(fps);
    check(fps.getIdleTime() < 0.05, "new input makes it active again");

    // Continuous visuals (playback meters) hold it active without input.
    fps.setAudioVisualizationActive(true);
    for (int i = 0; i < 6; ++i) {
        std::this_thread::sleep_for(15ms);
        frame(fps);
    }
    check(fps.getIdleTime() == 0.0, "while audio visualization runs it never goes idle");
    fps.setAudioVisualizationActive(false);
    for (int i = 0; i < 6; ++i) {
        std::this_thread::sleep_for(15ms);
        frame(fps);
    }
    check(fps.getIdleTime() >= 0.05, "and once it stops, it goes idle again");

    // The locked modes keep their frame rate but must still track idleness the same way.
    for (const auto mode : {AestraUI::NUIAdaptiveFPS::Mode::Locked30, AestraUI::NUIAdaptiveFPS::Mode::Locked60}) {
        AestraUI::NUIAdaptiveFPS locked(config);
        locked.setMode(mode);
        locked.signalActivity(AestraUI::NUIAdaptiveFPS::ActivityType::MouseMove);
        frame(locked);
        check(locked.getIdleTime() < 0.05, "a locked mode starts active after input");
        for (int i = 0; i < 6; ++i) {
            std::this_thread::sleep_for(15ms);
            frame(locked);
        }
        check(locked.getIdleTime() >= 0.05, "a locked mode goes idle after the timeout too");
    }

    // A component keeps a fractional size: setBounds() calls onResize() with the size truncated
    // to ints, and the default onResize() used to re-apply that truncation, so 146.56 became 146
    // inside the same call and the parent's next layout "changed" it back, every frame.
    AestraUI::NUIComponent box;
    box.setBounds(AestraUI::NUIRect(10.0f, 20.0f, 146.56f, 26.0f));
    check(box.getBounds().width == 146.56f, "a fractional width survives setBounds (not truncated to 146)");
    box.setDirty(false);
    box.setBounds(AestraUI::NUIRect(10.0f, 20.0f, 146.56f, 26.0f));
    check(!box.isDirty(), "re-applying the same bounds does not invalidate");
    box.onResize(200, 40);
    check(box.getBounds().width == 200.0f && box.getBounds().height == 40.0f, "a real onResize still resizes");

    // Waiting for the graphics card is part of the frame, not extra to it.
    using Fps = AestraUI::NUIAdaptiveFPS;
    check(std::abs(Fps::restAfterPresent(0.010, 0.004) - 0.006) < 1e-9, "the wait for the graphics card shortens the rest");
    check(Fps::restAfterPresent(0.010, 0.012) == 0.0, "a present longer than the rest leaves none, never a negative one");
    check(Fps::restAfterPresent(0.010, 0.0) == 0.010, "a present that did not wait leaves the whole rest");

    // A frame a little over one 60 Hz refresh keeps aiming for 60, so it runs as fast as it can; it is not cut to 30.
    {
        Fps busy;
        busy.signalActivity(Fps::ActivityType::MouseMove);
        check(!Fps().handsOn(), "nobody has touched a new app");
        for (int i = 0; i < 14; ++i) {
            const auto start = busy.beginFrame();
            std::this_thread::sleep_for(20ms);
            busy.endFrame(start, 0.020);
        }
        check(busy.canSustain60FPS(), "a 20 ms frame is not cut down to 30 fps");
        check(busy.handsOn(), "moving the mouse counts as hands on");
        Fps playing;
        playing.setAudioVisualizationActive(true);
        check(!playing.handsOn(), "playback alone does not");
    }

    // Full speed from the first move, at the screen's own rate or an even part of it.
    {
        Fps still(config);
        std::this_thread::sleep_for(60ms); // a new app counts as in use at first
        frame(still);
        check(still.getCurrentTargetFPS() == 30.0, "an app nobody touches rests at 30");
        still.signalActivity(Fps::ActivityType::MouseMove);
        frame(still);
        check(still.getCurrentTargetFPS() == 60.0, "the first move is at 60 already, not two seconds later");

        const auto rateOf = [](double hz, std::chrono::milliseconds work, bool hands) {
            Fps fps;
            fps.setDisplayRate(hz);
            for (int i = 0; i < 14; ++i) {
                if (hands) fps.signalActivity(Fps::ActivityType::MouseDrag);
                else fps.setAudioVisualizationActive(true);
                const auto start = fps.beginFrame();
                if (work.count() > 0) std::this_thread::sleep_for(work);
                fps.endFrame(start, 0.0);
            }
            return std::round(fps.getCurrentTargetFPS() * 10.0) / 10.0;
        };
        check(rateOf(165.0, 0ms, true) == 165.0, "a fast frame runs at the full 165 Hz");
        check(rateOf(165.0, 5ms, true) == 82.5, "a 5 ms frame runs at every second refresh");
        check(rateOf(165.0, 14ms, true) == 60.0, "a slow one is where it was");
        check(rateOf(165.0, 0ms, false) == 60.0, "playback alone stays at 60");
        check(rateOf(60.0, 0ms, true) == 60.0 && rateOf(0.0, 0ms, true) == 60.0 && rateOf(59.0, 0ms, true) == 60.0,
              "a 60 Hz screen, or one that does not say, changes nothing");
    }

    // A meter moves at one speed on every screen (review, #1723).
    const auto after = [](int rate, float from, float to) { // a fifth of a second
        AestraUI::NUIFrameClock clock;
        auto now = AestraUI::NUIFrameClock::Clock::now();
        clock.frames(now);
        for (int i = 0; i < rate / 5; ++i) {
            now += std::chrono::nanoseconds(1000000000LL / rate);
            from = AestraUI::followTarget(from, to, 0.1f, 0.92f, clock.frames(now));
        }
        return from;
    };
    float up = 0.0f, down = 1.0f;
    for (int i = 0; i < 12; ++i) { // as it was written, for 60 a second
        up += (1.0f - up) * 0.1f;
        down *= 0.92f;
    }
    for (const int rate : {30, 60, 165})
        check(std::fabs(after(rate, 0.0f, 1.0f) - up) < 0.002f && std::fabs(after(rate, 1.0f, 0.0f) - down) < 0.002f,
              "a meter rises and falls as fast at any frame rate");

    if (g_failures == 0) {
        std::cout << "Adaptive FPS idle tests passed\n";
        return 0;
    }
    std::cout << g_failures << " adaptive FPS idle test(s) failed\n";
    return 1;
}

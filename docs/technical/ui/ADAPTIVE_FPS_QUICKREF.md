# Adaptive frame rate

Aestra draws slowly when nothing happens and quickly when you use it. That keeps the computer cool and leaves the processor to the sound. `NUIAdaptiveFPS` (`AestraUI/Core/`) decides how long to rest after each frame.

## What it aims for

| What is happening | Frames a second |
| --- | --- |
| Nothing for 2 seconds | The loop runs 30 times a second, but draws only when something changed, and about 3 times a second otherwise |
| Playing, or something on screen is moving by itself | 60 |
| You are using the mouse or the keyboard | Your monitor's rate, or an even part of it (a half, a third) when frames take too long. Never below 60 |
| Frames take longer than 33 ms to make | 30 |

An even part of the monitor's rate matters because it keeps every picture up for the same time. Aiming for 60 on a 165 Hz screen shows one picture for two refreshes and the next for three, which looks uneven.

Going up is at once. Going back down is gradual.

## Where it is set up

`AestraWindowManager` (`Source/Core/AestraWindowManager.cpp`) makes the one the app uses:

```cpp
AestraUI::NUIAdaptiveFPS::Config fpsConfig;
fpsConfig.fps30 = 30.0;
fpsConfig.fps60 = 60.0;
fpsConfig.idleTimeout = 2.0;             // seconds before it slows down
fpsConfig.performanceThreshold = 0.033;  // work per frame past which 60 is given up
fpsConfig.performanceSampleCount = 10;   // frames to average
fpsConfig.transitionSpeed = 0.05;        // how gradually it changes
fpsConfig.enableLogging = false;
```

There is no setting or shortcut for it in the app. To hold one rate while you test, call `setMode()` with `Mode::Locked30` or `Mode::Locked60`. To see what it decides, set `enableLogging`, which prints to the terminal.

## In the main loop

```cpp
const auto start = fps->beginFrame();
// update and draw
const double rest = fps->endFrame(start, deltaTime);
// present the frame, then rest for what is left of the time
fps->sleep(AestraUI::NUIAdaptiveFPS::restAfterPresent(rest, presentSeconds));
```

Showing a frame can wait for the graphics card, and that wait counts as part of the rest.

## Skipping a frame

Before it draws, `AestraApp::shouldRenderThisFrame()` asks whether there is anything to show. It draws when a component is dirty, when you used the mouse or the keyboard in the last 2 seconds, while something plays or is armed to record, and while a menu or a dialog needs it. Otherwise it skips the frame, apart from one about every 0.3 seconds. So call `setDirty(true)` when your component changes. Without it, the change can take a third of a second to show.

## Telling it something is happening

Call `signalActivity()` with what happened: `MouseMove`, `MouseClick`, `MouseDrag`, `Scroll`, `KeyPress`, `WindowResize`, `Animation` or `AudioVisualization`. The window manager already does it for the mouse, the wheel and the keyboard. The last two keep the rate at 60, and don't count as you using the app.

`getStats()` has the current target, the real rate and the average frame time. **View → Performance stats** (F12) shows the same numbers.

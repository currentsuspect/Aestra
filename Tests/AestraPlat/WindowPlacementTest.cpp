// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// The window opens where all of it can be seen: AestraPlat/include/WindowPlacement.h.

#include "../../AestraPlat/include/WindowPlacement.h"

#include <iostream>
#include <string>

using Aestra::WindowPlacement::inside;
using Aestra::WindowPlacement::Rect;

int main() {
    struct Case {
        const char* name;
        Rect window, area, want;
    };
    const Case cases[] = {
        {"first run on a 1366 x 768 laptop: moved in, clear of the taskbar", {100, 100, 1280, 720}, {0, 0, 1366, 720}, {86, 0, 1280, 720}},
        {"first run on 1920 x 1080: left alone", {100, 100, 1280, 720}, {0, 0, 1920, 1032}, {100, 100, 1280, 720}},
        {"a size saved on a bigger screen shrinks to this one", {40, 40, 1600, 900}, {0, 0, 1366, 720}, {0, 0, 1366, 720}},
        {"a second screen to the left keeps its window", {-1800, 50, 1280, 720}, {-1920, 0, 1920, 1080}, {-1800, 50, 1280, 720}},
        {"a screen that is gone: brought back", {2500, 300, 1280, 720}, {0, 0, 1920, 1032}, {640, 300, 1280, 720}},
        {"a taskbar on top", {100, 0, 1280, 720}, {0, 48, 1920, 1032}, {100, 48, 1280, 720}},
        {"the screen is not known: left alone", {100, 100, 1280, 720}, {}, {100, 100, 1280, 720}},
    };
    int failures = 0;
    for (const auto& c : cases) {
        const Rect got = inside(c.window, c.area);
        const bool ok = got.x == c.want.x && got.y == c.want.y && got.width == c.want.width && got.height == c.want.height;
        std::cout << (ok ? "PASS " : "FAIL ") << c.name << "\n";
        failures += ok ? 0 : 1;
    }
    using Aestra::WindowPlacement::screenFor;
    const std::vector<Rect> two = {{0, 0, 1920, 1080}, {1920, 0, 1920, 1080}};
    const auto screen = [&](const char* name, const Rect& window, const std::vector<Rect>& screens, int want) {
        const bool ok = screenFor(window, screens) == want;
        std::cout << (ok ? "PASS " : "FAIL ") << name << "\n";
        failures += ok ? 0 : 1;
    };
    screen("mostly on the second screen", {1700, 100, 1280, 720}, two, 1);
    screen("on neither, nearer the second", {4000, 100, 1280, 720}, two, 1);
    screen("on neither, nearer the first", {-2000, 100, 1280, 720}, two, 0);
    screen("no screens", {0, 0, 1280, 720}, {}, -1);
    return failures == 0 ? 0 : 1;
}

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// About plays the logo's animation twice and then leaves the finished mark standing still.
#include "Components/ProjectLoadingMark.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

int main() {
    namespace Mark = Aestra::ProjectLoadingMark;
    int failures = 0;
    const auto expect = [&](bool ok, const char* what) {
        if (!ok) { std::printf("FAIL: %s\n", what); ++failures; }
    };
    expect(Mark::playThenRest(0.0, 2).fillOpacity == 0.0f, "it starts from nothing");
    expect(Mark::playThenRest(1.9, 2).fillOpacity < 0.05f, "the first time round fades away");
    float lowest = 1.0f;
    for (double s = 2.0 + 0.55 * 2.0; s < 9.0; s += 0.02) lowest = std::min(lowest, std::min(Mark::playThenRest(s, 2).fillOpacity, Mark::playThenRest(s, 2).shardOpacity));
    expect(lowest > 0.99f, "the second time it stays, and never blinks");
    const auto a = Mark::playThenRest(4.0, 2), b = Mark::playThenRest(60.0, 2);
    expect(a.scale == b.scale && a.outlineOpacity == b.outlineOpacity && b.outlineOpacity < 0.01f && b.cutOpacity == 0.0f, "then nothing moves");
    expect(!Mark::resting(3.5, 2) && Mark::resting(3.9, 2), "frames stop being asked for once it rests");
    if (failures == 0) std::printf("OK\n");
    return failures;
}

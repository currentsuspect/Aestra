// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// FD-106: the progress fill on the control that was pressed eases toward real progress, never jumps, never runs
// backwards while the job runs, and disappears the moment there is no job.
#include "../../AestraUI/Core/NUIProgressFill.h"

#include <cstdio>

using AestraUI::NUIProgressFill;

namespace {
int g_failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        ++g_failures;
}
} // namespace

int main() {
    NUIProgressFill fill;
    check(!fill.active() && fill.shown() == 0.0f, "starts with no fill");

    fill.set(0.0f);
    check(fill.active() && fill.shown() == 0.0f, "a job at 0% shows an empty fill, not nothing");

    // A big jump in the job's progress is eased: no single 60 fps frame moves the fill more than 20%.
    fill.set(1.0f);
    float prev = fill.shown();
    bool smooth = true, monotone = true;
    for (int i = 0; i < 600; ++i) {
        fill.update(1.0f / 60.0f);
        smooth = smooth && (fill.shown() - prev) <= 0.2f;
        monotone = monotone && fill.shown() >= prev;
        prev = fill.shown();
    }
    check(smooth, "no frame jumps by more than 20%");
    check(monotone, "never runs backwards");
    check(fill.shown() == 1.0f, "arrives at the job's progress");

    // Progress that goes down (a phase change) does not pull the fill back.
    fill.set(0.3f);
    fill.update(0.1f);
    check(fill.shown() == 1.0f, "a lower target does not pull the fill back");

    // Done: gone at once.
    fill.set(-1.0f);
    check(!fill.active() && fill.shown() == 0.0f, "no job: the fill is gone now");
    fill.set(0.4f);
    check(fill.shown() == 0.0f, "a new job starts empty");

    // Values are clamped.
    fill.set(7.0f);
    for (int i = 0; i < 600; ++i)
        fill.update(1.0f / 60.0f);
    check(fill.shown() == 1.0f, "never beyond full");
    return g_failures == 0 ? 0 : 1;
}

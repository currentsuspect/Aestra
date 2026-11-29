// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// The strip's solid top tint. Owner, 22 Nov: solid, only the top; 29 Nov: "cover only the channel name area". Pure header.

#include "StripWash.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <string>

using namespace AestraUI;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << "  " << (ok ? "PASS " : "FAIL ") << what << "\n";
    if (!ok)
        ++g_failures;
}
bool near(float a, float b, float tol = 1e-5f) { return std::fabs(a - b) <= tol; }
} // namespace

int main() {
    std::cout << "[1] the tint covers the channel name: from the top to 4px under the name (owner, 29 Nov)\n";
    {
        struct Row { const char* what; float nameBottom, height, expect; };
        // The name's bottom as the strip lays it out. Owner, 29 Nov: the output chip, inserts, sends, pan and M/S/IN
        // below the name are plain.
        const Row rows[] = {
            {"Normal 452px, name ends at 32", 32.0f, 452.0f, 36.0f},
            {"Wide 560px, name ends at 32", 32.0f, 560.0f, 36.0f},
            {"master 600px, name and Output end at 48", 48.0f, 600.0f, 52.0f},
            {"fractional name bottom rounds to whole px", 31.6f, 452.0f, 36.0f},
            {"a strip shorter than its name: capped at the strip", 32.0f, 20.0f, 20.0f},
        };
        for (const auto& r : rows) {
            check(StripWash::tintHeight(r.nameBottom, r.height) == r.expect, std::string(r.what) + ": tint ends 4px under the name");
            check(near(StripWash::alphaAt(r.expect - 1.0f, r.nameBottom, r.height), StripWash::kAlpha), std::string(r.what) + ": tinted just above the edge");
            if (r.expect < r.height)
                check(StripWash::alphaAt(r.expect, r.nameBottom, r.height) == 0.0f, std::string(r.what) + ": plain from the edge on");
        }
        check(StripWash::tintHeight(32.0f, 452.0f) != 228.0f, "no longer the old edge at the meter well (228 of 452)");
    }
    std::cout << "[2] it is one value: no gradient\n";
    {
        bool flat = true;
        for (float y = 0.0f; y < StripWash::tintHeight(32.0f, 452.0f); y += 1.0f)
            if (!near(StripWash::alphaAt(y, 32.0f, 452.0f), StripWash::kAlpha)) flat = false;
        check(flat, "every row of the name zone has the same opacity");
    }

    std::cout << "[3] bad input is no tint, never a stray one\n";
    check(StripWash::tintHeight(100.0f, 0.0f) == 0.0f && StripWash::tintHeight(100.0f, -3.0f) == 0.0f, "no height, no tint");
    check(StripWash::tintHeight(-20.0f, 452.0f) == 0.0f, "a name above the strip: no tint");
    check(StripWash::tintHeight(0.0f, 452.0f) == 0.0f, "no name (bottom at 0): no tint");
    check(StripWash::tintHeight(std::numeric_limits<float>::quiet_NaN(), 452.0f) == 0.0f, "NaN name bottom is nothing");
    check(StripWash::alphaAt(std::numeric_limits<float>::quiet_NaN(), 232.0f, 452.0f) == 0.0f, "NaN row is nothing");

    std::cout << "[4] strength: a tint, not a fill\n";
    check(StripWash::kAlpha > 0.05f && StripWash::kAlpha <= 0.30f, "between 5% and 30%");

    std::cout << "[5] the top rows follow the corners\n";
    check(StripWash::cornerInset(0, 8.0f) >= 2.0f, "row 0 of a radius 8 corner is pulled in");
    check(StripWash::cornerInset(8, 8.0f) == 0.0f && StripWash::cornerInset(20, 8.0f) == 0.0f, "rows past the radius are full width");
    check(StripWash::cornerInset(0, 8.0f) >= StripWash::cornerInset(3, 8.0f), "insets shrink downward");

    std::cout << (g_failures == 0 ? "ALL PASS\n" : "FAILURES\n");
    return g_failures == 0 ? 0 : 1;
}

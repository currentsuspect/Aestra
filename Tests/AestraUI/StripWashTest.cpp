// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// The strip's colour mark (StripWash.h): a 2px line of the track colour at the top, nothing else tinted
// (owner, 13 Dec 2026 mixer redesign; replaces the tint over the name).

#include "StripWash.h"

#include <iostream>
#include <limits>
#include <string>

using namespace AestraUI;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        std::cout << "[FAIL] " << what << '\n';
        ++failures;
    }
}
} // namespace

int main() {
    for (const float h : {120.0f, 452.0f, 560.0f}) {
        check(StripWash::markHeight(h) == 2.0f, "the line is 2px on a " + std::to_string(static_cast<int>(h)) + "px strip");
        check(StripWash::inMark(0.0f, h) && StripWash::inMark(1.5f, h), "the top two rows are the line");
        check(!StripWash::inMark(2.0f, h) && !StripWash::inMark(30.0f, h), "nothing under the line is coloured (the name sits on the plain strip)");
    }
    check(StripWash::markHeight(1.0f) == 1.0f, "a 1px strip is all line, never more than the strip");
    check(StripWash::markHeight(0.0f) == 0.0f && StripWash::markHeight(-3.0f) == 0.0f, "no height, no line");
    check(StripWash::markHeight(std::numeric_limits<float>::quiet_NaN()) == 0.0f, "NaN height is nothing");
    check(!StripWash::inMark(std::numeric_limits<float>::quiet_NaN(), 452.0f), "NaN row is nothing");
    check(!StripWash::inMark(-1.0f, 452.0f), "above the strip is nothing");

    if (failures == 0) std::cout << "StripWash tests passed\n";
    return failures == 0 ? 0 : 1;
}

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The project loading animation's model (Source/Components/ProjectLoadingMark.h): the mark's geometry and the
// website loader's timing, checked at the moments the loader's keyframes name.

#include "Components/ProjectLoadingMark.h"

#include <cmath>
#include <iostream>
#include <string>

using namespace Aestra::ProjectLoadingMark;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        std::cerr << "[FAIL] " << what << std::endl;
        ++g_failures;
    }
}
bool near(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) <= eps; }
double at(float loopShare) { return loopShare * kLoopSeconds; }
} // namespace

int main() {
    // Geometry: the paths parse whole and close.
    const auto main = parsePath(kMainPath);
    const auto shard = parsePath(kShardPath);
    const auto cut = parsePath(kCutPath);
    check(main.size() == 52 && near(main.front().x, main.back().x) && near(main.front().y, main.back().y),
          "the mark's outline parses and closes");
    check(shard.size() == 20 && near(shard.front().x, shard.back().x), "the shard parses and closes");
    check(cut.size() == 9 && near(cut.back().x, 960.2f), "the cut parses");
    for (const auto& p : main)
        check(p.x >= kViewMin && p.y >= kViewMin && p.x <= kViewMin + kViewSize && p.y <= kViewMin + kViewSize,
              "every outline point is inside the view");

    // Spans: the whole line, nothing, and a middle piece of the right length.
    const auto whole = polylineSpan(cut, 0.0f, 1.0f);
    check(near(polylineLength(whole), polylineLength(cut), 0.01f), "the full span is the whole cut");
    check(polylineSpan(cut, 0.5f, 0.5f).empty() && polylineSpan(cut, 0.7f, 0.2f).empty(), "an empty span draws nothing");
    check(near(polylineLength(polylineSpan(cut, 0.2f, 0.38f)), 0.18f * polylineLength(cut), 0.05f),
          "a span is its share of the length");

    // Easing: the curve's ends and its monotonic middle.
    check(near(cubicBezier(0.65f, 0, 0.35f, 1, 0.0f), 0.0f) && near(cubicBezier(0.65f, 0, 0.35f, 1, 1.0f), 1.0f),
          "the ease keeps its ends");
    float last = 0.0f;
    for (int i = 1; i <= 20; ++i) {
        const float v = cubicBezier(0.22f, 0.8f, 0.3f, 1.0f, i / 20.0f);
        check(v >= last - 1e-4f, "the shard ease never goes back");
        last = v;
    }

    // The loop, at the website loader's keyframes.
    const Frame start = frameAt(0.0);
    check(near(start.outlineDrawn, 0.0f) && near(start.outlineOpacity, 1.0f) && near(start.fillOpacity, 0.0f) &&
              near(start.shardOpacity, 0.0f) && near(start.cutOpacity, 0.0f) && near(start.scale, 1.0f),
          "the loop starts with only the outline about to draw");
    check(near(frameAt(at(0.25f)).outlineDrawn, 1.0f), "the outline has drawn on by a quarter of the loop");
    check(frameAt(at(0.12f)).outlineDrawn > 0.05f && frameAt(at(0.12f)).outlineDrawn < 0.95f, "and draws on gradually");
    check(near(frameAt(at(0.40f)).outlineOpacity, 0.12f), "the outline then settles to a faint line");
    const Frame full = frameAt(at(0.60f));
    check(near(full.fillOpacity, 1.0f) && near(full.shardOpacity, 1.0f) && near(full.shardOffset, 0.0f),
          "the violet has flooded in and the shard is home");
    check(frameAt(at(0.36f)).shardOffset > 0.0f && frameAt(at(0.36f)).shardOffset < 120.0f, "the shard slides in");
    check(near(frameAt(at(0.20f)).shardOffset, 120.0f), "the shard waits outside before it moves");
    const Frame light = frameAt(at(0.38f));
    check(near(light.cutOpacity, 1.0f) && light.cutFrom > 0.0f && light.cutTo < 1.0f &&
              near(light.cutTo - light.cutFrom, kCutWindow),
          "a light the cut's window long travels along it");
    check(frameAt(at(0.31f)).cutFrom < frameAt(at(0.44f)).cutFrom, "the light moves toward the cut's end");
    check(near(frameAt(at(0.85f)).scale, 1.03f) && near(frameAt(at(0.10f)).scale, 1.0f), "the mark settles 3% larger");
    const Frame rest = frameAt(at(0.95f));
    check(near(rest.fillOpacity, 0.0f) && near(rest.shardOpacity, 0.0f) && near(rest.outlineOpacity, 0.0f) &&
              near(rest.cutOpacity, 0.0f),
          "the loop ends on a short rest");
    const Frame again = frameAt(kLoopSeconds + 0.0);
    check(near(again.outlineDrawn, start.outlineDrawn) && near(again.fillOpacity, start.fillOpacity), "and loops");
    check(near(frameAt(-1.0).outlineDrawn, 0.0f), "a time before the start shows the first frame");

    const Frame still = frameAt(at(0.1f), true);
    check(near(still.fillOpacity, 1.0f) && near(still.shardOpacity, 1.0f) && near(still.shardOffset, 0.0f) &&
              near(still.outlineOpacity, 0.0f) && near(still.cutOpacity, 0.0f),
          "reduced motion shows the finished mark, still");

    // The overlay: no flash for a load that is over at once, then a short fade.
    check(overlayVisibility(0.0) == 0.0f && overlayVisibility(0.1) == 0.0f, "a quick load shows nothing");
    check(overlayVisibility(0.2) > 0.0f && overlayVisibility(0.2) < 1.0f && overlayVisibility(0.5) == 1.0f,
          "a longer one fades the screen down");

    check(progressLine(3, 18) == "3 of 18 audio files" && progressLine(1, 1) == "1 of 1 audio file" &&
              progressLine(0, 0).empty() && progressLine(9, 4) == "4 of 4 audio files",
          "the line under the bar counts the audio files");

    if (g_failures) {
        std::cerr << g_failures << " check(s) failed" << std::endl;
        return 1;
    }
    std::cout << "[PASS] ProjectLoadingMarkTest" << std::endl;
    return 0;
}

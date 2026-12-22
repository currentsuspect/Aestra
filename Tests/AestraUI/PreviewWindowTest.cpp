// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The browser's preview draws the seconds that are playing (PreviewWindow.h), and a clip's bar and body share one edge.
#include "../../Source/Components/PreviewWindow.h"
#include "../../Source/Components/TimelineClipPaint.h"

#include <cmath>
#include <iostream>

namespace PW = AestraUI::PreviewWindow;

namespace {
int g_failures = 0;
void check(bool ok, const char* what) {
    std::cout << (ok ? "  ok   " : "  FAIL ") << what << "\n";
    if (!ok) ++g_failures;
}
bool near(double a, double b) { return std::abs(a - b) < 1e-6; }
} // namespace

int main() {
    std::cout << "[1] a place in the picture is a time in the sound\n";
    for (const double length : {2.0, 8.0, 24.0, 40.0}) {
        constexpr uint32_t rate = 8000;
        std::vector<float> stereo(static_cast<size_t>(length * rate) * 2, 0.0f);
        const double hit = length * 0.75; // a tenth of a second of sound, three quarters in
        for (size_t f = static_cast<size_t>(hit * rate); f < static_cast<size_t>((hit + 0.1) * rate); ++f)
            stereo[f * 2] = stereo[f * 2 + 1] = 0.8f;
        const auto levels = PW::levels(stereo, 2, rate);
        check(near(levels.size() / PW::kLevelsPerSecond, length), "the levels last as long as the sound");
        check(PW::peak(levels, hit, hit + 0.1) > 0.79f, "the hit is drawn when it is heard");
        check(PW::peak(levels, hit - 0.2, hit - 0.01) == 0.0f && PW::peak(levels, hit + 0.11, hit + 0.3) == 0.0f,
              "and nowhere else");
        const auto w = PW::at(hit, length);
        check(w.fractionOf(hit) >= 0.0 && w.fractionOf(hit) <= 1.0, "the playhead is inside the picture");
        check(near(w.timeAt(w.fractionOf(hit)), hit), "a click on the playhead seeks to the playhead");
    }

    std::cout << "[2] what is shown\n";
    check(near(PW::at(1.0, 2.0).span, 2.0) && near(PW::at(1.0, 2.0).start, 0.0), "a short sound is shown whole");
    check(near(PW::at(5.0, 8.0).start, 0.0) && near(PW::at(5.0, 8.0).span, 8.0), "a plain preview holds still");
    check(near(PW::at(30.0, 60.0).fractionOf(30.0), 0.5), "a long one follows the playhead");
    check(near(PW::at(59.0, 60.0).timeAt(1.0), 60.0), "and stops at the sound's end");
    check(near(PW::at(3.0, 0.0).span, 0.0) && near(PW::at(3.0, std::nan("")).span, 0.0), "no length, no window");
    check(PW::levels({}, 2, 48000).empty() && PW::levels({0.5f}, 0, 48000).empty(), "nothing decoded, nothing drawn");
    check(PW::peak({}, 0.0, 1.0) == 0.0f && PW::peak({1.0f}, 5.0, 6.0) == 0.0f, "past the end is silence");

    std::cout << "[3] clip edge\n";
    const AestraUI::NUIRect clip(100.0f, 20.0f, 200.0f, 46.0f);
    const auto painted = Aestra::Audio::ClipPaint::paintedRect(clip);
    check(painted.x == 101.0f && painted.right() == clip.right(), "colour starts after the seam and ends with the clip");
    check(Aestra::Audio::ClipPaint::menuSlot(clip).x == painted.x, "the menu's shade starts with it");
    check(Aestra::Audio::ClipPaint::paintedRect({5.0f, 0.0f, 0.4f, 10.0f}).width == 0.0f, "a sliver is never negative");

    std::cout << (g_failures ? "PreviewWindowTest FAILED\n" : "PreviewWindowTest passed\n");
    return g_failures ? 1 : 0;
}

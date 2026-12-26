// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// TransportWaitChipTest — the record aids in the transport are lamp chips (Count-in, Loop record,
// Punch, Metronome). "Wait for Input" is hidden until recording can wait for the first MIDI note (owner
// decision): its toggle had no listener and nothing read its state, so a lit Wait chip promised
// behaviour that did not exist. This pins the layout: exactly the four live chips, in order,
// at their widths, and the record module's required width, which carries no Wait chip. Pressing Punch
// reports on, then off.

#include "TransportBar.h"
#include "TransportModuleStyle.h"
#include "NUIButton.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

using namespace AestraUI;

namespace {
int g_failures = 0;
void expect(bool ok, const std::string& what) {
    if (!ok) {
        std::cerr << "[FAIL] " << what << "\n";
        ++g_failures;
    }
}
bool isClose(float a, float b, float eps) { return std::fabs(a - b) <= eps; }
} // namespace

int main() {
    Aestra::TransportBar bar;
    bar.setBounds({0.0f, 0.0f, 1800.0f, 48.0f});
    bar.onResize(1800, 48);

    // The record chips: pill-height buttons wider than a panel key (28px), sorted left to right.
    std::vector<NUIRect> chips;
    for (const auto& child : bar.getChildren()) {
        const auto* button = dynamic_cast<NUIButton*>(child.get());
        if (!button || !button->isVisible())
            continue;
        const NUIRect r = button->getBounds();
        if (r.height > 23.0f && r.height < 25.0f && r.width > 40.0f)
            chips.push_back(r);
    }
    std::sort(chips.begin(), chips.end(), [](const NUIRect& a, const NUIRect& b) { return a.x < b.x; });

    // chipWidth(label) = 2*10 pad + 6 lamp + 6 gap + text at 11px (0.54em a letter, 0.30 a space):
    //   "Count-in"    8 letters              -> 20 + 12 + 47.52 = 79.52
    //   "Loop record" 10 letters + a space   -> 20 + 12 + 62.70 = 94.70
    //   "Punch"       5 letters              -> 20 + 12 + 29.70 = 61.70
    //   Metronome     lamp + 13px pendulum   -> 20 + 12 + 13    = 45.00
    // ("Wait" would be 55.76, between Count-in and Loop record.)
    const float expectedWidths[] = {79.52f, 94.70f, 61.70f, 45.0f};
    expect(chips.size() == 4, "the transport shows exactly four record chips (no Wait chip)");
    if (chips.size() == 4) {
        const char* names[] = {"Count-in", "Loop record", "Punch", "Metronome"};
        for (size_t i = 0; i < 4; ++i)
            expect(isClose(chips[i].width, expectedWidths[i], 1.5f),
                   std::string("record chip ") + std::to_string(i + 1) + " is " + names[i] + " (width " +
                       std::to_string(chips[i].width) + ", expected " + std::to_string(expectedWidths[i]) + ")");
    } else {
        std::cout << "  record chips found: " << chips.size() << "\n";
        for (const auto& c : chips)
            std::cout << "    width " << c.width << " at x " << c.x << "\n";
    }

    // requiredWidth: the record module is its two pads, the four chips and the three gaps between them.
    const float recordWidth =
        Aestra::TransportBar::requiredWidth(true, true, true) - Aestra::TransportBar::requiredWidth(false, true, true);
    const float expectedRecord = Aestra::TransportModule::kPadX * 2.0f + 79.52f + 94.70f + 61.70f + 45.0f + 4.0f * 3.0f;
    expect(isClose(recordWidth, expectedRecord, 0.1f),
           "record module width carries the four chips and no Wait chip (got " + std::to_string(recordWidth) +
               ", expected " + std::to_string(expectedRecord) + ")");

    // Pressing Punch reports the new state each time.
    std::vector<bool> heard;
    bar.setOnPunchToggle([&heard](bool on) { heard.push_back(on); });
    if (chips.size() == 4) {
        const NUIPoint middle(chips[2].x + chips[2].width * 0.5f, chips[2].y + chips[2].height * 0.5f);
        for (int press = 0; press < 2; ++press) {
            NUIMouseEvent event;
            event.position = middle;
            event.button = NUIMouseButton::Left;
            event.pressed = true;
            bar.onMouseEvent(event);
            event.pressed = false;
            event.released = true;
            bar.onMouseEvent(event);
        }
    }
    expect(heard == std::vector<bool>{true, false}, "pressing Punch turns it on, pressing again turns it off");

    if (g_failures == 0) {
        std::cout << "TransportWaitChipTest: all checks passed\n";
        return 0;
    }
    std::cerr << "TransportWaitChipTest: " << g_failures << " failure(s)\n";
    return 1;
}

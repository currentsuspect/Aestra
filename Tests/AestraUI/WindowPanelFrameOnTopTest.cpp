// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// A panel's frame is drawn over its content (QA, 6 Dec 2026). The content fills the panel's whole width below the title bar, so a
// frame drawn before the content was painted over on the left, right and bottom: only the top line showed. This renders a
// WindowPanel whose content fills its own bounds with a solid colour, records every fill, and checks that the last fill
// covering a pixel on each side of the frame is the frame's colour.

#include "NUIThemeSystem.h"
#include "Support/NullRenderer.h"
#include "WindowPanel.h"

#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace AestraUI;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        std::cout << "[FAIL] " << what << "\n";
        ++g_failures;
    }
}

struct Fill {
    NUIRect r;
    NUIColor c;
};

class Recorder : public Aestra::Testing::NullRenderer {
public:
    std::vector<Fill> fills;
    void fillRect(const NUIRect& r, const NUIColor& c) override { fills.push_back({r, c}); }
    void fillRoundedRect(const NUIRect& r, float, const NUIColor& c) override { fills.push_back({r, c}); }
    void drawLine(const NUIPoint& a, const NUIPoint& b, float t, const NUIColor& c) override {
        fills.push_back({{std::min(a.x, b.x) - t * 0.5f, std::min(a.y, b.y) - t * 0.5f, std::abs(b.x - a.x) + t, std::abs(b.y - a.y) + t}, c});
    }
    // The colour of the last fill that covers the pixel centred at (x, y).
    bool lastAt(float x, float y, NUIColor& out) const {
        for (auto it = fills.rbegin(); it != fills.rend(); ++it)
            if (x >= it->r.x && x < it->r.right() && y >= it->r.y && y < it->r.bottom()) {
                out = it->c;
                return true;
            }
        return false;
    }
};

// Content that paints its whole area, as the mixer, the Arsenal and the piano roll do.
class SolidContent : public NUIComponent {
public:
    void onRender(NUIRenderer& r) override { r.fillRect(getBounds(), NUIColor(1.0f, 0.0f, 1.0f, 1.0f)); }
};

bool same(const NUIColor& a, const NUIColor& b) {
    return std::abs(a.r - b.r) < 1e-4f && std::abs(a.g - b.g) < 1e-4f && std::abs(a.b - b.b) < 1e-4f && std::abs(a.a - b.a) < 1e-4f;
}
} // namespace

int main() {
    auto panel = std::make_shared<Aestra::Audio::WindowPanel>("Mixer");
    panel->setContent(std::make_shared<SolidContent>());
    panel->setBounds({100.0f, 50.0f, 400.0f, 300.0f});
    panel->onResize(400, 300);
    Recorder r;
    panel->onRender(r);
    const NUIColor border = NUIThemeManager::getInstance().getColor("border");
    const struct { float x, y; const char* side; } probes[] = {
        {300.5f, 50.5f, "top"}, {300.5f, 349.5f, "bottom"}, {100.5f, 200.5f, "left"}, {499.5f, 200.5f, "right"},
    };
    for (const auto& p : probes) {
        NUIColor got;
        const bool painted = r.lastAt(p.x, p.y, got);
        check(painted && same(got, border), std::string("the frame's ") + p.side + " line is the last thing painted on its pixel");
    }
    // Control: inside the panel, the content is what shows.
    NUIColor inside;
    check(r.lastAt(300.5f, 200.5f, inside) && same(inside, NUIColor(1.0f, 0.0f, 1.0f, 1.0f)), "the content shows inside the frame");

    if (g_failures == 0) std::cout << "WindowPanelFrameOnTopTest passed\n";
    return g_failures == 0 ? 0 : 1;
}

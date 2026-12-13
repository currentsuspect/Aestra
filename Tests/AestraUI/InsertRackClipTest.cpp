// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// The insert rack stays inside the inspector it is drawn in (owner report, 13 Dec 2026: "bleed found"). With the
// inspector scrolled, the rack's top was above the inspector's viewport, and the rack clipped to its own bounds and
// then cleared the clip: its rows painted over the channel header and the mixer toolbar, and everything drawn after
// it in the inspector lost its clip too.

#include "Widgets/PluginBrowserPanel.h"
#include "../Support/NullRenderer.h"

#include <iostream>
#include <optional>
#include <string>
#include <vector>

using namespace AestraUI;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        std::cout << "[FAIL] " << what << '\n';
        ++failures;
    }
}

// Remembers the clip in force, and the widest clip the rack ever set.
class ClipRecorder : public Aestra::Testing::NullRenderer {
public:
    std::optional<NUIRect> clip;
    std::vector<NUIRect> set;
    void setClipRect(const NUIRect& r) override { clip = r; set.push_back(r); }
    void clearClipRect() override { clip.reset(); }
};
} // namespace

int main() {
    EffectChainRack rack;
    rack.setBounds({0.0f, 100.0f, 240.0f, 120.0f}); // scrolled: its top 50 px are above the viewport
    const NUIRect viewport{0.0f, 150.0f, 240.0f, 300.0f};
    rack.setOuterClip(viewport);

    ClipRecorder r;
    r.setClipRect(viewport); // what the inspector does before drawing its column
    r.set.clear();
    rack.onRender(r);

    bool inside = true;
    for (const auto& c : r.set) inside = inside && c.y >= viewport.y - 0.01f && c.bottom() <= viewport.bottom() + 0.01f;
    check(!r.set.empty() && inside, "every clip the rack sets stays inside the inspector's viewport");
    check(r.clip.has_value() && r.clip->y == viewport.y && r.clip->height == viewport.height,
          "after the rack, the inspector's clip is back in force for what it draws next");

    if (failures == 0) std::cout << "Insert rack clip tests passed\n";
    return failures == 0 ? 0 : 1;
}

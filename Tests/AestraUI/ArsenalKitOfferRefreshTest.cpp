// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// "Start with a kit" follows the units' samples at draw time, not only at layout (CodeRabbit on #1535). Undoing a sample load
// through Muse clears the unit's path but runs no layout, so an offer worked out at layout alone stayed hidden. This renders a
// real ArsenalPanel and records the text it draws.

#include "ArsenalPanel.h"
#include "Support/NullRenderer.h"

#include <algorithm>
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

class TextRecorder : public Aestra::Testing::NullRenderer {
public:
    std::vector<std::string> texts;
    void drawText(const std::string& t, const NUIPoint&, float, const NUIColor&) override { if (!t.empty()) texts.push_back(t); }
    void drawTextCentered(const std::string& t, const NUIRect&, float, const NUIColor&) override { if (!t.empty()) texts.push_back(t); }
};

bool drawsKitOffer(Aestra::Audio::ArsenalPanel& panel) {
    TextRecorder r;
    panel.onRender(r);
    return std::find(r.texts.begin(), r.texts.end(), "Start with a kit") != r.texts.end();
}
} // namespace

int main() {
    auto tm = std::make_shared<Aestra::Audio::TrackManager>();
    auto& units = tm->getUnitManager();
    const auto id = units.createUnit("Kick", Aestra::Audio::UnitGroup::Drums);
    auto arsenal = std::make_shared<Aestra::Audio::ArsenalPanel>(tm);
    arsenal->setBounds({260.0f, 90.0f, 1100.0f, 670.0f});
    arsenal->setVisible(true);
    arsenal->refreshUnits();
    arsenal->onResize(1100, 670);
    check(drawsKitOffer(*arsenal), "control: with no sample anywhere, the kit is offered");

    units.getUnit(id)->audioClipPath = "/tmp/kick.wav"; // a sample loads
    arsenal->onResize(1100, 670);
    check(!drawsKitOffer(*arsenal), "control: once a unit has a sample, the offer goes");

    units.getUnit(id)->audioClipPath.clear(); // undo of the load (LoadSampleCommand::undo), with no layout after it
    check(drawsKitOffer(*arsenal), "after the load is undone, the next frame offers the kit again without a layout");

    // Rolled up (owner, 27 Dec 2026): the pattern strip, the ruler and "Place in timeline" stayed on screen.
    const auto drawn = [&] {
        TextRecorder r;
        arsenal->onRender(r);
        return r.texts;
    };
    check(drawn().size() > 1, "control: open, it draws more than its title");
    arsenal->setMinimized(true);
    const auto rolledUp = drawn();
    check(rolledUp.size() == 1 && rolledUp.front() == "ARSENAL", "rolled up, the Arsenal draws its title and nothing else");
    arsenal->setMinimized(false);
    check(drawsKitOffer(*arsenal), "opened again, it is all back");

    if (g_failures == 0) std::cout << "ArsenalKitOfferRefreshTest passed\n";
    return g_failures == 0 ? 0 : 1;
}

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// The browser divider sits under floating windows (owner, 13 Dec 2026: it drew over a floating Verb and took the
// press there), and above the workspace, so it still works wherever nothing floats over it.

#include "../../Source/Core/DividerLayering.h"

#include <iostream>
#include <memory>
#include <string>

using namespace AestraUI;

namespace {
int failures = 0;
void expect(bool c, const std::string& m) {
    std::cout << (c ? "PASS: " : "FAIL: ") << m << "\n";
    if (!c) ++failures;
}
} // namespace

int main() {
    auto overlay = std::make_shared<NUIComponent>();
    overlay->setBounds({0, 88, 1366, 680});
    auto verb = std::make_shared<NUIComponent>();
    verb->setBounds({135, 396, 760, 372}); // the owner's screenshot: the Verb across the divider at x=266
    overlay->addChild(verb);
    auto popupLayer = std::make_shared<NUIComponent>();
    popupLayer->setBounds({0, 88, 1366, 680}); // a layer as big as the overlay is not a window
    overlay->addChild(popupLayer);

    using Aestra::DividerLayering::coveredByFloating;
    expect(coveredByFloating(overlay.get(), {266, 447}), "where the Verb covers the divider, the divider is not there");
    expect(!coveredByFloating(overlay.get(), {266, 300}), "above the Verb the divider works as before");
    verb->setVisible(false);
    expect(!coveredByFloating(overlay.get(), {266, 447}), "a hidden window covers nothing");
    expect(!coveredByFloating(nullptr, {266, 447}), "no overlay, nothing covered");

    if (failures) {
        std::cout << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "All divider layering checks passed\n";
    return 0;
}

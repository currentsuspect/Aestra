// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// NativeWindowOcclusionTest — a plugin editor's own window is hidden while another panel sits on top of it.
//
// A plugin's editor is a real X window, so it always draws over anything Aestra paints. Raise the mixer or another panel over an
// editor and Aestra's frame goes behind it while the plugin's window stays in front: its controls, and the close button, are
// unreachable. The owner chose: hide a covered plugin window until it is raised. coveredByPanelAbove() answers "is an opaque
// panel above this one and over this rectangle", by the real z-order: later siblings are above, layers are transparent.

#include "Widgets/AestraPanelWindow.h"
#include "Widgets/EditorSurfacePlacement.h"
#include "Widgets/NativeWindowOcclusion.h"

#include <cmath>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace AestraUI;

namespace {
int g_failures = 0;

void check(bool condition, const std::string& label) {
    std::cout << (condition ? "PASS: " : "FAIL: ") << label << std::endl;
    if (!condition) {
        ++g_failures;
    }
}

// An opaque panel, as the mixer, the piano roll and the plugin windows are.
class Panel : public NUIComponent {
public:
    Panel(NUIRect r) { setBounds(r); }
    bool occludesNativeWindows() const override { return true; }
};
// A transparent layer or a control: not something a native window must hide behind.
class Layer : public NUIComponent {
public:
    Layer(NUIRect r) { setBounds(r); }
};

// A plugin editor panel as the real ones are: an AestraPanelWindow.
class Editor : public AestraPanelWindow {
public:
    Editor(NUIRect r) { setBounds(r); }
    void drawContent(NUIRenderer&, const NUIRect&) override {}
    // As every real editor does (#481): a click over its empty body is its own, so it never falls through to the one behind.
    bool onMouseEvent(const NUIMouseEvent& e) override {
        if (AestraPanelWindow::onMouseEvent(e)) return true;
        return consumeInsideBounds(e);
    }
};

NUIMouseEvent press(float x, float y) {
    NUIMouseEvent e;
    e.type = NUIMouseEventType::Down;
    e.position = {x, y};
    e.button = NUIMouseButton::Left;
    e.pressed = true;
    return e;
}

const NUIRect kWindow{0, 0, 1200, 800};
const NUIRect kView{100, 100, 400, 300}; // the plugin's own view
} // namespace

int main() {
    auto root = std::make_shared<Layer>(kWindow);
    auto popups = std::make_shared<Layer>(kWindow); // the full-window layer editors live in
    root->addChild(popups);
    auto editor = std::make_shared<Panel>(NUIRect{90, 70, 420, 340});
    popups->addChild(editor);

    check(!coveredByPanelAbove(*editor, kView), "alone, an editor is not covered");

    auto other = std::make_shared<Panel>(NUIRect{300, 200, 400, 300}); // overlaps the view
    popups->addChild(other);
    check(coveredByPanelAbove(*editor, kView), "a panel added after it, overlapping its view, covers it");
    check(!coveredByPanelAbove(*other, NUIRect{300, 200, 400, 300}), "and the panel on top is not covered by the one below");

    popups->removeChild(other);
    other = std::make_shared<Panel>(NUIRect{700, 500, 200, 200}); // elsewhere
    popups->addChild(other);
    check(!coveredByPanelAbove(*editor, kView), "a panel above it that does not overlap its view does not cover it");

    other->setBounds(NUIRect{300, 200, 400, 300});
    other->setVisible(false);
    check(!coveredByPanelAbove(*editor, kView), "a hidden panel covers nothing");
    other->setVisible(true);

    // Raising the editor puts it above the other one: now the other is the covered one.
    editor->bringToFront();
    check(!coveredByPanelAbove(*editor, kView), "after the editor is raised it is no longer covered");
    check(coveredByPanelAbove(*other, NUIRect{300, 200, 400, 300}), "and the other panel now is");

    // The mixer: a panel in another layer, raised above the editors' layer.
    auto mixer = std::make_shared<Panel>(NUIRect{50, 50, 900, 600});
    root->addChild(mixer);
    check(coveredByPanelAbove(*editor, kView), "a panel in a layer above the editors' layer covers the editor");
    popups->bringToFront(); // a deliberate open raises the editors' layer
    check(!coveredByPanelAbove(*editor, kView), "raising the editors' layer above it uncovers the editor");

    // Layers are transparent: a full-window layer above does not cover anything by itself, but an opaque panel in it does.
    auto overlay = std::make_shared<Layer>(kWindow);
    root->addChild(overlay);
    check(!coveredByPanelAbove(*editor, kView), "an empty full-window layer above does not cover the editor");
    auto menuLike = std::make_shared<Panel>(NUIRect{120, 120, 100, 100});
    overlay->addChild(menuLike);
    check(coveredByPanelAbove(*editor, kView), "but an opaque panel inside that layer does");

    // Controls that are not panels (a button, a label) never cover a native window.
    overlay->removeChild(menuLike);
    auto control = std::make_shared<Layer>(NUIRect{120, 120, 100, 100});
    overlay->addChild(control);
    check(!coveredByPanelAbove(*editor, kView), "a control that is not a panel does not cover it");

    // The hide is delayed a moment, so a toast or a quick drag across the editor does not make it flicker.
    check(!shouldHideNativeWindow(0.0), "not covered yet: shown");
    check(!shouldHideNativeWindow(kHideAfterCoveredSeconds * 0.5), "covered for a moment: still shown");
    check(shouldHideNativeWindow(kHideAfterCoveredSeconds), "covered for the delay: hidden");
    check(awayCoveredSeconds(0.2, 0.05, false) == 0.0, "uncovered, the count starts again at once");
    check(awayCoveredSeconds(0.2, 0.05, true) > 0.24, "covered, it keeps counting");

    // --- the editors' layer stays above the mixer, whatever is raised or added after it ------------------------------------
    {
        auto top = std::make_shared<Layer>(kWindow);
        auto editorsLayer = std::make_shared<Layer>(kWindow);
        editorsLayer->setAlwaysOnTop(true);
        auto mixerPanel = std::make_shared<Panel>(NUIRect{50, 50, 900, 600});
        top->addChild(editorsLayer);
        top->addChild(mixerPanel); // added after
        check(top->getChildren().back() == editorsLayer, "a layer marked always-on-top stays last when a sibling is added after it");
        mixerPanel->bringToFront();
        check(top->getChildren().back() == editorsLayer, "and when the mixer is raised");
        auto another = std::make_shared<Panel>(NUIRect{10, 10, 100, 100});
        top->addChild(another);
        another->bringToFront();
        check(top->getChildren().back() == editorsLayer, "and after several raises and adds");
        auto plain = std::make_shared<Layer>(kWindow);
        top->addChild(plain);
        plain->bringToFront();
        check(top->getChildren().back() != plain, "a layer that is not marked is raised as before");
        editorsLayer->setAlwaysOnTop(false);
        mixerPanel->bringToFront();
        check(top->getChildren().back() == mixerPanel, "and without the mark nothing is held on top");
    }

    // --- a press on an editor raises it (any editor panel), reaching the one behind where it sticks out ----------------------
    {
        auto top = std::make_shared<Layer>(kWindow);
        auto layer = std::make_shared<Layer>(kWindow);
        top->addChild(layer);
        auto a = std::make_shared<Editor>(NUIRect{100, 100, 300, 300});
        auto b = std::make_shared<Editor>(NUIRect{250, 250, 300, 300}); // opened later, on top of a
        layer->addChild(a);
        layer->addChild(b);
        check(layer->getChildren().back() == b, "premise: the newer editor is on top");
        NUIComponent::dispatchMouseEvent(top.get(), press(300, 300)); // inside both: the top one takes it
        check(layer->getChildren().back() == b, "a press in the overlap goes to the editor on top, which stays on top");
        NUIComponent::dispatchMouseEvent(top.get(), press(120, 120)); // only the one behind
        check(layer->getChildren().back() == a, "a press where the editor behind sticks out raises it");
    }

    // --- new editors cascade, so the older one's title bar stays visible ------------------------------------------------
    {
        const Layout::NUIAnchoredRect centred{0.5, 0.5, 400.0, 300.0};
        const auto none = EditorPlacement::cascadedOpenPreference(centred, 0, 800.0, 500.0);
        check(none.anchorX == 0.5 && none.anchorY == 0.5, "the first editor opens centred, as before");
        const auto second = EditorPlacement::cascadedOpenPreference(centred, 1, 800.0, 500.0);
        check(std::abs((second.anchorX - 0.5) * 800.0 - EditorPlacement::kCascadeStepPx) < 0.001, "the second opens one step right of the centre");
        check(std::abs((second.anchorY - 0.5) * 500.0 - EditorPlacement::kCascadeStepPx) < 0.001, "and one step down");
        const auto third = EditorPlacement::cascadedOpenPreference(centred, 2, 800.0, 500.0);
        check(third.anchorX > second.anchorX && third.anchorY > second.anchorY, "each further editor steps on");
        const auto wrapped = EditorPlacement::cascadedOpenPreference(centred, 1 + EditorPlacement::kCascadeSteps, 800.0, 500.0);
        check(wrapped.anchorX == second.anchorX && wrapped.anchorY == second.anchorY, "after a few steps it starts over instead of walking off the screen");
        const auto tight = EditorPlacement::cascadedOpenPreference(centred, 3, 0.0, 0.0);
        check(tight.anchorX == 0.5 && tight.anchorY == 0.5, "with no room to move, it stays where it was");
        check(tight.width == 400.0 && tight.height == 300.0, "and the size is never touched");
    }

    // --- a new editor never lands on an open one: placement looks at where they ARE, not how many (CodeRabbit, #1508) -----
    {
        using EditorPlacement::OpenEditor;
        using EditorPlacement::cascadedOpenPlacement;
        const double W = 1200.0, H = 800.0;
        const auto topLeft = [&](const Layout::NUIAnchoredRect& p) {
            return std::pair<double, double>{p.anchorX * (W - p.width), p.anchorY * (H - p.height)};
        };
        const auto titleVisible = [](const OpenEditor& older, double x, double y, double w, double h) {
            // the older one's title strip is clickable unless the new rect covers all of it
            const bool covered = x <= older.x && y <= older.y && x + w >= older.x + older.w && y + h >= older.y + EditorPlacement::kTitleStripPx;
            return !covered;
        };
        // Three equal editors A (centre), B (+1 step), C (+2 steps); B closes; a new D must not take C's place.
        const Layout::NUIAnchoredRect eq{0.5, 0.5, 400.0, 300.0};
        const double cx = (W - 400.0) / 2.0, cy = (H - 300.0) / 2.0, st = EditorPlacement::kCascadeStepPx;
        const std::vector<OpenEditor> ac{{cx, cy, 400.0, 300.0}, {cx + 2 * st, cy + 2 * st, 400.0, 300.0}};
        const auto d = cascadedOpenPlacement(eq, ac, W, H);
        const auto [dx, dy] = topLeft(d);
        check(!(std::abs(dx - (cx + 2 * st)) < 1.0 && std::abs(dy - (cy + 2 * st)) < 1.0), "after a middle editor closes, a new one does not land exactly on another");
        bool allVisible = true;
        for (const auto& o : ac) allVisible = allVisible && titleVisible(o, dx, dy, 400.0, 300.0);
        check(allVisible, "and every open editor's title bar stays clickable");
        // Different sizes: a small centred editor, then a big one must not cover its title bar.
        const std::vector<OpenEditor> small{{(W - 400.0) / 2.0, (H - 300.0) / 2.0, 400.0, 300.0}};
        const Layout::NUIAnchoredRect big{0.5, 0.5, 800.0, 500.0};
        const auto b = cascadedOpenPlacement(big, small, W, H);
        const auto [bx, by] = topLeft(b);
        check(titleVisible(small.front(), bx, by, 800.0, 500.0), "a bigger editor opening over a smaller one leaves its title bar clickable");
        check(b.width == 800.0 && b.height == 500.0, "and its own size is never touched");
        // Tight room (40 px to move): two cascaded editors still get distinct places.
        const Layout::NUIAnchoredRect fat{0.5, 0.5, W - 40.0, H - 40.0};
        const std::vector<OpenEditor> one{{20.0, 20.0, W - 40.0, H - 40.0}};
        const auto t1 = cascadedOpenPlacement(fat, one, W, H);
        const std::vector<OpenEditor> two{{20.0, 20.0, W - 40.0, H - 40.0}, {topLeft(t1).first, topLeft(t1).second, W - 40.0, H - 40.0}};
        const auto t2 = cascadedOpenPlacement(fat, two, W, H);
        check(std::abs(topLeft(t1).first - topLeft(t2).first) >= 1.0 || std::abs(topLeft(t1).second - topLeft(t2).second) >= 1.0,
              "with little room, cascade positions stay distinct instead of piling on one spot");
        check(cascadedOpenPlacement(eq, {}, W, H).anchorX == 0.5, "with nothing open, the editor opens centred");
        // CodeRabbit (#1508): an editor as wide as the region (no room across) still has room down; it cascades there
        // instead of landing on an equal one, and the axis with no room stays at the region's start.
        const Layout::NUIAnchoredRect wide{0.5, 0.5, W, 300.0};
        const std::vector<OpenEditor> wideOpen{{0.0, (H - 300.0) / 2.0, W, 300.0}};
        const auto w2 = cascadedOpenPlacement(wide, wideOpen, W, H);
        const double w2y = w2.anchorY * (H - 300.0);
        check(std::abs(w2y - wideOpen.front().y) >= 1.0 && titleVisible(wideOpen.front(), 0.0, w2y, W, 300.0),
              "a full-width editor cascades down, leaving the older one's title bar clickable");
        check(std::isfinite(w2.anchorX) && std::isfinite(w2.anchorY) && w2.width == W && w2.height == 300.0,
              "and the axis with no room gives a finite anchor and the size is untouched");
        // Neither axis has room: nowhere to move, the preference is returned as it is.
        const Layout::NUIAnchoredRect full{0.5, 0.5, W, H};
        const auto f2 = cascadedOpenPlacement(full, {{0.0, 0.0, W, H}}, W, H);
        check(f2.anchorX == 0.5 && f2.anchorY == 0.5, "an editor filling the region stays where it was asked");
    }

    // --- a child that sticks out of a transparent parent still counts (CodeRabbit, #1508) ----------------------------------
    {
        auto root = std::make_shared<Layer>(NUIRect{0, 0, 1000, 800});
        auto behind = std::make_shared<Layer>(NUIRect{100, 100, 300, 200});
        root->addChild(behind);
        auto layer = std::make_shared<Layer>(NUIRect{600, 600, 50, 50}); // its own bounds miss the view
        root->addChild(layer);
        layer->addChild(std::make_shared<Panel>(NUIRect{150, 150, 200, 100})); // drawn unclipped, over the view
        check(coveredByPanelAbove(*behind, behind->getBounds()), "a panel outside its layer's bounds still covers the view");
    }

    if (g_failures > 0) {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "native window occlusion passed\n";
    return 0;
}

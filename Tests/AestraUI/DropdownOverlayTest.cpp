// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Open popup lists must draw ABOVE every panel, with no ancestor clip rect, and
// must take mouse input inside their bounds before any panel sitting on top of
// them. Regression coverage for the root-level popup overlay pass: an open
// NUIDropdown / route picker used to draw inside its own tree position, so a
// later sibling of any ancestor (a floating editor panel) painted over the
// list and clipped it, and took the clicks meant for the list rows.
//
// The tree is a plain root (the same shape NUIDropdownInteractionTest uses):
// a clipping container holding the widget, plus a LATER sibling panel that
// covers the popup area. The recording renderer asserts draw order and the
// clip rect active at each draw.

#include "NUIDropdown.h"
#include "UIInsertRoutePicker.h"

#include "../../AestraUI/Graphics/NUIRenderer.h"

#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace AestraUI;

namespace {

int g_failures = 0;

void check(bool condition, const char* message) {
    std::cout << (condition ? "  PASS " : "  FAIL ") << message << "\n";
    if (!condition)
        ++g_failures;
}

// ---------------------------------------------------------------- recording

struct RecordedCall {
    std::string kind;
    std::string text;
    NUIRect rect{};
    NUIColor color{};
    bool hasClip = false;
    NUIRect clip{};
};

class RecordingRenderer : public NUIRenderer {
public:
    std::vector<RecordedCall> calls;

    bool initialize(int, int) override { return true; }
    void shutdown() override {}
    void resize(int, int) override {}
    void beginFrame() override {}
    void endFrame() override {}
    void clear(const NUIColor&) override {}
    void pushTransform(float, float, float = 1.0f) override {}
    void popTransform() override {}
    void setClipRect(const NUIRect& rect) override {
        clip_ = rect;
        hasClip_ = true;
        calls.push_back({"setClipRect", "", rect, {}, hasClip_, clip_});
    }
    void clearClipRect() override {
        hasClip_ = false;
        calls.push_back({"clearClipRect", "", {}, {}, false, {}});
    }
    void setOpacity(float) override {}
    void fillRect(const NUIRect& rect, const NUIColor& color) override {
        calls.push_back({"fillRect", "", rect, color, hasClip_, clip_});
    }
    void fillRoundedRect(const NUIRect& rect, float, const NUIColor& color) override {
        calls.push_back({"fillRoundedRect", "", rect, color, hasClip_, clip_});
    }
    void strokeRect(const NUIRect& rect, float, const NUIColor& color) override {
        calls.push_back({"strokeRect", "", rect, color, hasClip_, clip_});
    }
    void strokeRoundedRect(const NUIRect& rect, float, float, const NUIColor& color) override {
        calls.push_back({"strokeRoundedRect", "", rect, color, hasClip_, clip_});
    }
    void fillCircle(const NUIPoint& p, float, const NUIColor& color) override {
        calls.push_back({"fillCircle", "", {p.x, p.y, 0.0f, 0.0f}, color, hasClip_, clip_});
    }
    void strokeCircle(const NUIPoint&, float, float, const NUIColor&) override {}
    void drawLine(const NUIPoint&, const NUIPoint&, float, const NUIColor&) override {}
    void drawPolyline(const NUIPoint*, int, float, const NUIColor&) override {}
    void fillWaveform(const NUIPoint*, const NUIPoint*, int, const NUIColor&) override {}
    void fillWaveformGradient(const NUIPoint*, const NUIPoint*, int, const NUIColor&, const NUIColor&) override {}
    void fillRectGradient(const NUIRect&, const NUIColor&, const NUIColor&, bool = true) override {}
    void fillCircleGradient(const NUIPoint&, float, const NUIColor&, const NUIColor&) override {}
    void drawGlow(const NUIRect&, float, float, const NUIColor&) override {}
    void drawShadow(const NUIRect&, float, float, float, const NUIColor&) override {}
    void drawText(const std::string& text, const NUIPoint& position, float, const NUIColor& color) override {
        calls.push_back({"drawText", text, {position.x, position.y, 0.0f, 0.0f}, color, hasClip_, clip_});
    }
    void drawTextCentered(const std::string& text, const NUIRect& rect, float, const NUIColor& color) override {
        calls.push_back({"drawTextCentered", text, rect, color, hasClip_, clip_});
    }
    NUISize measureText(const std::string& text, float fontSize) override {
        return {static_cast<float>(text.size()) * fontSize * 0.6f, fontSize};
    }
    void drawTexture(uint32_t, const NUIRect& rect, const NUIRect& src) override {
        calls.push_back({"drawTexture", "", rect, {}, hasClip_, clip_});
        (void)src;
    }
    void drawTexture(const NUIRect&, const unsigned char*, int, int) override {}
    uint32_t loadTexture(const std::string&) override { return 0; }
    uint32_t createTexture(const uint8_t*, int, int) override { return 0; }
    void deleteTexture(uint32_t) override {}
    void beginBatch() override {}
    void endBatch() override {}
    void flush() override {}
    void setCachingEnabled(bool) override {}
    NUIRenderCache* getRenderCache() override { return nullptr; }
    void invalidateCache(uint64_t) override {}
    bool renderCachedOrUpdate(uint64_t, const NUIRect&, const std::function<void()>&) override { return false; }
    int getWidth() const override { return 1366; }
    int getHeight() const override { return 768; }
    const char* getBackendName() const override { return "record"; }

private:
    bool hasClip_ = false;
    NUIRect clip_{};
};

bool isCoverFill(const RecordedCall& call) {
    return (call.kind == "fillRect" || call.kind == "fillRoundedRect") && call.color.r == 1.0f &&
           call.color.g == 0.0f && call.color.b == 1.0f;
}

int firstIndexOf(const std::vector<RecordedCall>& calls, const std::string& text) {
    for (size_t i = 0; i < calls.size(); ++i)
        if ((calls[i].kind == "drawText" || calls[i].kind == "drawTextCentered") && calls[i].text == text)
            return static_cast<int>(i);
    return -1;
}

int countText(const std::vector<RecordedCall>& calls, const std::string& text) {
    int n = 0;
    for (const auto& call : calls)
        if ((call.kind == "drawText" || call.kind == "drawTextCentered") && call.text == text)
            ++n;
    return n;
}

int firstCoverIndex(const std::vector<RecordedCall>& calls) {
    for (size_t i = 0; i < calls.size(); ++i)
        if (isCoverFill(calls[i]))
            return static_cast<int>(i);
    return -1;
}

bool clipCovers(const RecordedCall& call, const NUIRect& bounds) {
    if (!call.hasClip)
        return true; // clip reset to the full window
    // The list must draw unclipped: the active clip rect contains its bounds.
    return call.clip.x <= bounds.x && call.clip.y <= bounds.y && call.clip.right() >= bounds.right() &&
           call.clip.bottom() >= bounds.bottom();
}

// ------------------------------------------------------------------- actors

// A panel that paints a magenta fill and swallows presses inside its bounds:
// the "later sibling of an ancestor" that used to cover open popup lists.
class CoverPanel : public NUIComponent {
public:
    int presses = 0;
    void onRender(NUIRenderer& renderer) override {
        renderer.fillRect(getBounds(), NUIColor(1.0f, 0.0f, 1.0f, 1.0f));
    }
    bool onMouseEvent(const NUIMouseEvent& event) override {
        if (event.pressed && getBounds().contains(event.position))
            ++presses;
        return getBounds().contains(event.position);
    }
};

// A container that clips its children to its own bounds, like a WindowPanel:
// an inline popup list poking below the panel got cut off.
class ClippingContainer : public NUIComponent {
public:
    void onRender(NUIRenderer& renderer) override {
        renderer.setClipRect(getBounds());
        renderChildren(renderer);
        renderer.clearClipRect();
    }
};

NUIMouseEvent downAt(float x, float y) {
    NUIMouseEvent event;
    event.type = NUIMouseEventType::Down;
    event.position = {x, y};
    event.button = NUIMouseButton::Left;
    event.pressed = true;
    return event;
}

NUIMouseEvent upAt(float x, float y) {
    NUIMouseEvent event = downAt(x, y);
    event.type = NUIMouseEventType::Up;
    event.pressed = false;
    event.released = true;
    return event;
}

void click(NUIComponent& root, float x, float y) {
    NUIComponent::dispatchMouseEvent(&root, downAt(x, y));
    NUIComponent::dispatchMouseEvent(&root, upAt(x, y));
}

// ---------------------------------------------------------------- scenarios

void testDropdownListDrawsAboveLaterSiblingPanel() {
    std::cout << "[dropdown list vs later sibling panel]\n";
    auto root = std::make_shared<NUIComponent>();
    root->setBounds(0.0f, 0.0f, 800.0f, 600.0f);

    auto container = std::make_shared<ClippingContainer>();
    container->setBounds(40.0f, 40.0f, 320.0f, 80.0f); // bottom = 120: the list pokes below it

    auto dropdown = std::make_shared<NUIDropdown>();
    dropdown->setBounds(60.0f, 50.0f, 160.0f, 32.0f); // field bottom = 82, list starts at 88
    dropdown->addItem("Alpha", 1);
    dropdown->addItem("Beta", 2);
    container->addChild(dropdown);

    auto cover = std::make_shared<CoverPanel>();
    cover->setBounds(40.0f, 80.0f, 400.0f, 200.0f); // covers the whole list area

    root->addChild(container);
    root->addChild(cover); // later sibling of the dropdown's ancestor

    click(*root, 70.0f, 60.0f); // trigger
    check(dropdown->isOpen(), "trigger press opens the dropdown");

    RecordingRenderer renderer;
    root->onRender(renderer);

    const int coverIdx = firstCoverIndex(renderer.calls);
    const int alphaIdx = firstIndexOf(renderer.calls, "Alpha");
    check(coverIdx >= 0, "cover panel painted");
    check(alphaIdx >= 0, "open list drew its first item");
    check(alphaIdx > coverIdx, "list draws AFTER the later sibling panel's fill");
    check(countText(renderer.calls, "Alpha") == 1, "list is drawn exactly once (no inline + overlay double draw)");

    if (alphaIdx >= 0) {
        // List bounds: field x/width, top = 82 + gap, height = rows + card padding.
        // The container clip (40,40,320,80) ends at y=120, inside the list.
        const NUIRect listBounds{60.0f, 88.0f, 160.0f, 200.0f};
        check(clipCovers(renderer.calls[static_cast<size_t>(alphaIdx)], listBounds),
              "no clip rect smaller than the list is active when the list draws");
    }

    // Input: a press on the first row, inside the area the cover panel sits on.
    click(*root, 100.0f, 107.0f);
    check(dropdown->getSelectedValue() == 1, "press inside the list selects the row under the cover panel");
    check(cover->presses == 0, "cover panel does not get the press inside the open list");
    check(!dropdown->isOpen(), "selecting a row closes the dropdown");

    // Outside click: closes the dropdown and still reaches the panel (as today).
    click(*root, 70.0f, 60.0f); // reopen
    check(dropdown->isOpen(), "dropdown reopened");
    click(*root, 400.0f, 250.0f); // on the cover panel, outside list and field
    check(!dropdown->isOpen(), "outside press closes the dropdown");
    check(cover->presses == 1, "outside press still reaches the panel after closing the dropdown");

    // Hidden host: the list must not ghost when its panel is hidden.
    click(*root, 70.0f, 60.0f); // reopen
    check(dropdown->isOpen(), "dropdown reopened for hidden-host check");
    container->setVisible(false);
    RecordingRenderer hiddenRenderer;
    root->onRender(hiddenRenderer);
    check(countText(hiddenRenderer.calls, "Alpha") == 0, "list does not draw while its host panel is hidden");
    container->setVisible(true);
    click(*root, 70.0f, 60.0f); // trigger toggles it closed again
    check(!dropdown->isOpen(), "dropdown closed after hidden-host check");
}

void testModalDialogTargetKeepsItsPresses() {
    std::cout << "[modal dialog dispatch target vs open popup]\n";
    // A dialog dispatched as its own target (the unsaved-changes confirmation
    // pattern) keeps its presses: an unrelated open popup behind it must not
    // take them just because the press lands inside the popup's bounds.
    auto root = std::make_shared<NUIComponent>();
    root->setBounds(0.0f, 0.0f, 900.0f, 600.0f);

    auto panel = std::make_shared<ClippingContainer>();
    panel->setBounds(100.0f, 100.0f, 300.0f, 90.0f);

    auto picker = std::make_shared<UIInsertRoutePicker>();
    picker->setRoutes({{1, 1, "AlphaRoute", 0}, {2, 2, "BetaRoute", 0}}, 1);
    picker->setTriggerBounds({200.0f, 120.0f, 340.0f, 28.0f});
    panel->addChild(picker);
    root->addChild(panel);

    uint32_t routedId = 0;
    picker->setOnRouteSelected([&routedId](uint32_t routeId) { routedId = routeId; });

    click(*root, 300.0f, 134.0f); // trigger centre: popup opens (dialog not in tree yet)
    check(picker->isOpen(), "route picker popup open");

    auto dialog = std::make_shared<CoverPanel>();
    dialog->setBounds(0.0f, 0.0f, 900.0f, 600.0f); // modal over the whole window
    root->addChild(dialog);

    // Press on the picker's second row, but dispatched to the dialog as target.
    NUIComponent::dispatchMouseEvent(dialog.get(), downAt(300.0f, 250.0f));
    NUIComponent::dispatchMouseEvent(dialog.get(), upAt(300.0f, 250.0f));
    check(dialog->presses == 1, "dialog target receives the press inside the open popup's bounds");
    check(routedId == 0, "popup behind the dialog does not take the press");
    check(picker->isOpen(), "popup stays open behind the modal dialog");
}

void testRoutePickerPopupDrawsAboveLaterSiblingPanel() {
    std::cout << "[route picker popup vs later sibling panel]\n";
    auto root = std::make_shared<NUIComponent>();
    root->setBounds(0.0f, 0.0f, 900.0f, 600.0f);

    auto panel = std::make_shared<ClippingContainer>();
    panel->setBounds(100.0f, 100.0f, 300.0f, 90.0f); // bottom = 190, popup runs to y=442

    auto picker = std::make_shared<UIInsertRoutePicker>();
    picker->setRoutes({{1, 1, "AlphaRoute", 0}, {2, 2, "BetaRoute", 0}, {3, 3, "GammaRoute", 0}}, 1);
    picker->setTriggerBounds({200.0f, 120.0f, 340.0f, 28.0f}); // bottom = 148; popup y = 154
    panel->addChild(picker);

    auto cover = std::make_shared<CoverPanel>();
    cover->setBounds(190.0f, 140.0f, 380.0f, 320.0f); // covers the popup area, not the trigger

    root->addChild(panel);
    root->addChild(cover);

    uint32_t routedId = 0;
    picker->setOnRouteSelected([&routedId](uint32_t routeId) { routedId = routeId; });

    click(*root, 300.0f, 134.0f); // trigger centre
    check(picker->isOpen(), "trigger press opens the route picker popup");

    RecordingRenderer renderer;
    root->onRender(renderer);

    const int coverIdx = firstCoverIndex(renderer.calls);
    const int betaIdx = firstIndexOf(renderer.calls, "BetaRoute");
    check(coverIdx >= 0, "cover panel painted");
    check(betaIdx >= 0, "open popup drew its route rows");
    check(betaIdx > coverIdx, "route popup rows draw AFTER the later sibling panel's fill");
    check(countText(renderer.calls, "BetaRoute") == 1, "route popup is drawn exactly once");

    if (betaIdx >= 0) {
        // The Beta row's rect (the picker clips its own rows to the list
        // viewport by design; what must not clip it is an ANCESTOR rect —
        // the panel clip (100,100,300,90) ends at x=400, left of this row).
        const NUIRect betaRow{201.0f, 232.0f, 338.0f, 36.0f};
        check(clipCovers(renderer.calls[static_cast<size_t>(betaIdx)], betaRow),
              "no ancestor clip rect smaller than the popup row is active when the popup draws");
    }

    // Input: press on the second route row (popup y=154 + search 42 + row 36 + half row).
    click(*root, 300.0f, 250.0f);
    check(routedId == 2, "press inside the popup routes to the row under the cover panel");
    check(cover->presses == 0, "cover panel does not get the press inside the open popup");
    check(!picker->isOpen(), "routing closes the popup");
}

void testStandaloneDropdownKeepsInlineDraw() {
    std::cout << "[standalone dropdown keeps inline draw]\n";
    // Rendered outside any root (the offscreen-cache / unit-test shape), the
    // list must still draw from onRender itself: no overlay pass is running.
    auto dropdown = std::make_shared<NUIDropdown>();
    dropdown->setBounds(10.0f, 10.0f, 140.0f, 32.0f);
    dropdown->addItem("Solo", 7);

    dropdown->onMouseEvent(downAt(20.0f, 20.0f));
    check(dropdown->isOpen(), "standalone dropdown opens");

    RecordingRenderer renderer;
    dropdown->onRender(renderer);
    check(countText(renderer.calls, "Solo") == 1, "standalone dropdown draws its list inline, exactly once");
}

} // namespace

int main() {
    testDropdownListDrawsAboveLaterSiblingPanel();
    testRoutePickerPopupDrawsAboveLaterSiblingPanel();
    testModalDialogTargetKeepsItsPresses();
    testStandaloneDropdownKeepsInlineDraw();

    if (g_failures != 0) {
        std::cout << g_failures << " dropdown overlay check(s) failed\n";
        return 1;
    }
    std::cout << "All dropdown overlay checks passed\n";
    return 0;
}

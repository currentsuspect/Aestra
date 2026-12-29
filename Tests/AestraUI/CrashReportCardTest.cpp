// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The question after a crash: only the Send button sends, the whole report can be read first, and no text leaves the card.

#include "CrashReportCard.h"

#include "../../Tests/Support/NullRenderer.h"

#include <iostream>
#include <string>
#include <vector>

using namespace Aestra;
using namespace AestraUI;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << "  " << (ok ? "PASS " : "FAIL ") << what << "\n";
    if (!ok) ++g_failures;
}

struct Drawn { std::string text; NUIRect box; bool clipped; };

class RecordingRenderer : public Aestra::Testing::NullRenderer {
public:
    std::vector<Drawn> texts;
    NUIRect card, clip;
    bool clipping = false;
    void drawShadow(const NUIRect& rect, float, float, float, const NUIColor&) override { card = rect; }
    void setClipRect(const NUIRect& rect) override { clip = rect; clipping = true; }
    void clearClipRect() override { clipping = false; }
    void drawText(const std::string& text, const NUIPoint& at, float size, const NUIColor&) override {
        texts.push_back({text, {at.x, at.y, measureText(text, size).width, size}, clipping});
    }
    void drawTextCentered(const std::string& text, const NUIRect& rect, float size, const NUIColor&) override {
        const float w = measureText(text, size).width;
        texts.push_back({text, {rect.x + (rect.width - w) * 0.5f, rect.y, w, rect.height}, clipping});
    }
};

struct Rig {
    CrashReportCard card;
    RecordingRenderer renderer;
    std::vector<bool> answers;

    explicit Rig(NUIRect window = {0, 0, 1366, 768}, bool dump = true) {
        card.setBounds(window);
        std::string report = "first line of the report\n";
        for (int i = 0; i < 400; ++i) report += "line " + std::to_string(i) + " with some more words after it so that a narrow window has to wrap it\n";
        card.show(report + "very last line", dump, [this](bool send) { answers.push_back(send); });
        draw();
    }
    void draw() { renderer.texts.clear(); card.onRender(renderer); }
    bool sees(const std::string& part) const {
        for (const auto& t : renderer.texts)
            if (t.text.find(part) != std::string::npos) return true;
        return false;
    }
    void mouse(NUIPoint at, bool pressed) {
        NUIMouseEvent e;
        e.position = at;
        e.button = NUIMouseButton::Left;
        e.pressed = pressed;
        e.released = !pressed;
        card.onMouseEvent(e);
        draw();
    }
    NUIPoint on(const std::string& label) const {
        for (const auto& t : renderer.texts)
            if (t.text == label) return {t.box.x + 4.0f, t.box.y + t.box.height * 0.5f};
        check(false, "there is something called \"" + label + "\"");
        return {};
    }
    void click(const std::string& label) { const NUIPoint at = on(label); mouse(at, true); mouse(at, false); }
    void key(NUIKeyCode code) { NUIKeyEvent e; e.keyCode = code; e.pressed = true; card.onKeyEvent(e); draw(); }
    void wheel(float by) { NUIMouseEvent e; e.position = {683, 384}; e.wheelDelta = by; card.onMouseEvent(e); draw(); }
    bool textInside() const {
        for (const auto& t : renderer.texts) {
            const NUIRect& box = renderer.card;
            const bool wide = t.box.x >= box.x && t.box.right() <= box.right() + 0.5f;
            const bool tall = t.clipped || (t.box.y >= box.y && t.box.bottom() <= box.bottom());
            if (!wide || !tall) { std::cout << "    outside: " << t.text << "\n"; return false; }
        }
        return !renderer.texts.empty();
    }
};
} // namespace

int main() {
    { Rig r; r.click("Send report"); check(r.answers == std::vector<bool>{true} && !r.card.isDialogVisible(), "Send report sends, once"); r.key(NUIKeyCode::Escape); check(r.answers.size() == 1, "and it is over"); }
    { Rig r; r.click("Don't send"); check(r.answers == std::vector<bool>{false}, "Don't send does not"); }
    { Rig r; r.key(NUIKeyCode::Escape); check(r.answers == std::vector<bool>{false}, "Escape means no"); }
    { Rig r; const NUIPoint cross{r.renderer.card.right() - 24.0f, r.renderer.card.y + 24.0f}; r.mouse(cross, true); r.mouse(cross, false); check(r.answers == std::vector<bool>{false}, "the cross means no"); }
    { Rig r; for (const auto k : {NUIKeyCode::Enter, NUIKeyCode::Space}) r.key(k); check(r.answers.empty() && r.card.isDialogVisible(), "Enter and Space send nothing"); }
    { Rig r; r.mouse(r.on("Don't send"), true); r.mouse(r.on("Send report"), false); check(r.answers.empty(), "a press dragged onto Send sends nothing"); }
    { Rig with, without({0, 0, 1366, 768}, false); check(with.sees("memory dump") && !without.sees("memory dump"), "a memory dump is named in the question, and only when there is one"); }
    {
        Rig r;
        check(!r.sees("first line of the report"), "the report is folded away at first");
        r.click("See what is in it");
        check(r.sees("first line of the report") && !r.sees("very last line"), "one click shows it from the start");
        for (int i = 0; i < 6; ++i) r.wheel(-1.0f);
        check(!r.sees("first line of the report") && !r.sees("very last line"), "the wheel moves it");
        for (int i = 0; i < 80; ++i) r.key(NUIKeyCode::PageDown);
        check(r.sees("very last line"), "and it can be read to the very end");
        check(r.answers.empty() && r.sees("Send report"), "reading answers nothing");
        r.click("Hide it");
        check(!r.sees("very last line"), "and it folds away again");
    }
    for (const NUIRect window : {NUIRect{0, 0, 1366, 768}, NUIRect{0, 0, 800, 600}, NUIRect{0, 0, 420, 420}}) {
        Rig r(window);
        const std::string size = std::to_string(static_cast<int>(window.width)) + " wide";
        check(r.textInside(), "no text leaves the card, " + size);
        r.click("See what is in it");
        check(r.textInside() && r.renderer.card.y >= window.y && r.renderer.card.bottom() <= window.bottom(), "nor with the report open, " + size);
    }
    std::cout << (g_failures ? "FAILED\n" : "ok\n");
    return g_failures ? 1 : 0;
}

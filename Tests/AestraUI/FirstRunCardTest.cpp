// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// FirstRunCardTest: Muse's greeting (SPEC-021 v1). Nothing is answered for the person; a skipped question stays "none";
// Back undoes an answer; the keyboard does all of it; one click answers one question; nothing happens before Start; and
// no text leaves the card, in a small window too.

#include "FirstRunCard.h"

#include "../../Tests/Support/NullRenderer.h"

#include <iostream>
#include <string>
#include <vector>

using namespace Aestra;
using namespace AestraUI;
using Step = FirstRunCard::Step;

namespace {

int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << "  " << (ok ? "PASS " : "FAIL ") << what << "\n";
    if (!ok) ++g_failures;
}

struct Drawn { std::string text; NUIRect box; };

class RecordingRenderer : public Aestra::Testing::NullRenderer {
public:
    std::vector<Drawn> texts;
    NUIRect card;
    void drawShadow(const NUIRect& rect, float, float, float, const NUIColor&) override { card = rect; }
    void drawText(const std::string& text, const NUIPoint& at, float size, const NUIColor&) override {
        const auto s = measureText(text, size);
        texts.push_back({text, {at.x, at.y, s.width, size}});
    }
    void drawTextCentered(const std::string& text, const NUIRect& rect, float size, const NUIColor&) override {
        const auto s = measureText(text, size);
        texts.push_back({text, {rect.x + (rect.width - s.width) * 0.5f, rect.y, s.width, rect.height}});
    }
};

struct Rig {
    FirstRunCard card;
    RecordingRenderer renderer;
    std::vector<FirstRunAnswers> started;

    explicit Rig(NUIRect window = {0, 0, 1366, 768}) {
        card.setBounds(window);
        card.setOnStart([this](const FirstRunAnswers& a) { started.push_back(a); });
        card.show("Opens the demo song, Red Sunflower (13 MB, downloaded once)");
        draw();
    }
    void draw() {
        renderer.texts.clear();
        card.onRender(renderer);
    }
    void key(NUIKeyCode code, bool repeat = false) {
        NUIKeyEvent e;
        e.keyCode = code;
        e.pressed = true;
        e.repeat = repeat;
        card.onKeyEvent(e);
        draw();
    }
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
    void click(const std::string& label) {
        for (const auto& t : renderer.texts)
            if (t.text == label) {
                const NUIPoint at{t.box.x + 4.0f, t.box.y + t.box.height * 0.5f};
                mouse(at, true);
                mouse(at, false);
                return;
            }
        check(false, "there is something called \"" + label + "\"");
    }
    bool textInsideCard() const {
        for (const auto& t : renderer.texts)
            if (t.box.x < renderer.card.x || t.box.right() > renderer.card.right() + 0.5f || t.box.y < renderer.card.y ||
                t.box.bottom() > renderer.card.bottom()) {
                std::cout << "    outside: " << t.text << "\n";
                return false;
            }
        return !renderer.texts.empty();
    }
};

void testKeyboard() {
    std::cout << "arrows and Enter\n";
    Rig rig;
    rig.key(NUIKeyCode::Enter);
    check(rig.card.step() == Step::Experience, "Enter is Let's go");
    rig.key(NUIKeyCode::Enter);
    check(rig.card.step() == Step::Experience, "a question with nothing chosen waits: Enter does not guess");
    rig.key(NUIKeyCode::Down);
    rig.key(NUIKeyCode::Down);
    rig.key(NUIKeyCode::Enter);
    check(rig.card.answers().experience == "little" && rig.card.step() == Step::MakeFirst, "the second answer is taken");
    rig.key(NUIKeyCode::Down);
    rig.key(NUIKeyCode::Enter, true);
    check(rig.card.step() == Step::MakeFirst, "a held Enter answers nothing");
    rig.key(NUIKeyCode::Enter);
    check(rig.card.step() == Step::Setup && rig.sees("A new beat at 140 BPM") && rig.sees("On; off-key"), "the setup says what it will do");
    check(rig.started.empty(), "nothing is set before Start");
    rig.key(NUIKeyCode::Enter);
    check(rig.started.size() == 1 && rig.started[0].makeFirst == "beat" && !rig.started[0].skipped && !rig.card.isDialogVisible(),
          "Start hands over the answers once and the card goes");
}

void testMouse() {
    std::cout << "clicks\n";
    Rig rig;
    rig.click("Let's go");
    rig.click("It's my work");
    check(rig.card.step() == Step::MakeFirst && rig.card.answers().makeFirst == "none", "one click answers one question");
    rig.click("Back");
    rig.click("Never");
    rig.click("Record something");
    check(rig.card.answers().experience == "never" && rig.sees("One audio track, armed"), "Back changes an answer");
    rig.click("Back");
    rig.click("Skip");
    check(rig.card.answers().makeFirst == "none" && rig.sees("The window as it is"), "Skip takes an answer back to none");
    rig.click("Start");
    check(rig.started.size() == 1, "Start works by click");
}

void testSkipping() {
    std::cout << "skipping\n";
    Rig rig;
    rig.click("Skip, set me up with the usual");
    check(rig.card.step() == Step::Setup && rig.sees("I'll stay quiet") && rig.sees("Off"), "the usual is what a regular gets");
    rig.click("Back");
    check(rig.card.step() == Step::Hello && !rig.card.answers().skipped, "Back from there is hello again");
    rig.key(NUIKeyCode::Enter);
    rig.key(NUIKeyCode::Down);
    rig.key(NUIKeyCode::Enter);
    rig.key(NUIKeyCode::Escape);
    check(rig.card.step() == Step::Setup && rig.card.answers().experience == "never" && rig.card.answers().makeFirst == "none",
          "Esc skips the rest and keeps what was said");
    rig.key(NUIKeyCode::Escape);
    check(rig.started.size() == 1 && rig.started[0].skipped, "Esc on the last card starts");
}

void testFits() {
    std::cout << "text stays on the card\n";
    for (const NUIRect window : {NUIRect(0, 0, 1366, 768), NUIRect(0, 0, 420, 560)}) {
        Rig rig(window);
        bool inside = rig.textInsideCard();
        rig.key(NUIKeyCode::Enter);
        inside = rig.textInsideCard() && inside;
        rig.key(NUIKeyCode::Down);
        rig.key(NUIKeyCode::Enter);
        inside = rig.textInsideCard() && inside;
        rig.key(NUIKeyCode::Escape);
        inside = rig.textInsideCard() && inside;
        const auto& c = rig.renderer.card;
        check(inside && c.x >= window.x && c.right() <= window.right() && c.bottom() <= window.bottom(),
              "all four steps at " + std::to_string(static_cast<int>(window.width)) + " px");
    }
}

} // namespace

int main() {
    std::cout << "FirstRunCardTest: Muse's greeting\n";
    testKeyboard();
    testMouse();
    testSkipping();
    testFits();
    std::cout << (g_failures ? "FirstRunCardTest: FAILED\n" : "FirstRunCardTest: all passed\n");
    return g_failures ? 1 : 0;
}

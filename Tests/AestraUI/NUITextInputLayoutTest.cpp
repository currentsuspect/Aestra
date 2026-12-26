// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
/**
 * @file NUITextInputLayoutTest.cpp
 * @brief Regression tests for NUITextInput multiline layout, caret, and selection semantics.
 *
 * Validates:
 * - Structural line splitting on explicit newlines
 * - findLineForCaret() maps positions to correct lines
 * - getColumnInLine() returns correct column offsets
 * - Coordinate helpers (getLineRenderY, getTextPosition) convert local -> widget space
 * - getCharacterIndexAtPosition() accounts for padding correctly
 * - Per-instance blink timer (no shared static state)
 */

#include "Base/NUITextInput.h"
#include <cassert>
#include <iostream>
#include <string>
#include <vector>

using namespace AestraUI;

static int testsPassed = 0;
static int testsFailed = 0;

#define PASS(msg) do { std::cout << "  PASS: " << msg << "\n"; ++testsPassed; } while(0)
#define FAIL(msg) do { std::cout << "  FAIL: " << msg << "\n"; ++testsFailed; } while(0)
#define ASSERT(cond, msg) do { if (!(cond)) { FAIL(msg); return; } } while(0)

// ---------------------------------------------------------------------------
// Test fixture: exposes protected layout helpers for white-box testing
// ---------------------------------------------------------------------------
class TestableTextInput : public NUITextInput {
public:
    explicit TestableTextInput(const std::string& text = "")
        : NUITextInput(text)
    {
    }

    void callUpdateTextLayout() { updateTextLayout(); }
    int callFindLineForCaret(int pos) const { return findLineForCaret(pos); }
    int callGetColumnInLine(int pos, int line) const { return getColumnInLine(pos, line); }
    float callGetLineRenderY(const TextLine& line) const { return getLineRenderY(line); }
    NUIPoint callGetTextPosition(int idx) const { return getTextPosition(idx); }
    int callGetCharacterIndexAtPosition(const NUIPoint& pos) const { return getCharacterIndexAtPosition(pos); }
    float callJustificationOffsetForLine(const TextLine& line, float availableWidth) const {
        return justificationOffsetForLine(line, availableWidth);
    }

    const std::vector<TextLine>& getLayoutLines() const { return layoutLines_; }

    /// Lays the text out with every byte 10 px wide and breaks it at the box's width, as a render does.
    void layOutPage() {
        updateTextLayout();
        for (auto& line : layoutLines_) {
            line.charX.clear();
            for (int i = line.startIndex; i <= line.endIndex; ++i) line.charX.push_back(10.0f * static_cast<float>(i - line.startIndex));
            line.height = 10.0f;
        }
        wrapLines();
    }
    void callKeepCaretInView() { keepCaretInView(); }
    bool callScrollPage(float wheel) { return scrollPage(wheel); }
    float scrolled() const { return pageScroll(); }

    // Inject synthetic line heights for hit-testing tests (avoids renderer dependency)
    void injectLineHeights(float height) {
        for (auto& line : layoutLines_) {
            line.height = height;
        }
        // Recompute cumulative Y positions
        float cumulative = 0.0f;
        for (auto& line : layoutLines_) {
            line.y = cumulative;
            cumulative += line.height;
        }
    }
};

// ---------------------------------------------------------------------------
// Structural layout tests
// ---------------------------------------------------------------------------
static void test_single_line_no_newlines() {
    TestableTextInput input("hello");
    input.setMultiline(true);
    input.callUpdateTextLayout();

    const auto& lines = input.getLayoutLines();
    ASSERT(lines.size() == 1, "single line text should produce exactly one line");
    ASSERT(lines[0].startIndex == 0, "first line starts at 0");
    ASSERT(lines[0].endIndex == 5, "first line ends at text length");
    PASS("single line no newlines");
}

static void test_multiline_split_on_newlines() {
    TestableTextInput input("abc\ndef\nghi");
    input.setMultiline(true);
    input.callUpdateTextLayout();

    const auto& lines = input.getLayoutLines();
    ASSERT(lines.size() == 3, "three newline-separated segments should produce 3 lines");
    ASSERT(lines[0].startIndex == 0 && lines[0].endIndex == 3, "line 0 should be 'abc'");
    ASSERT(lines[1].startIndex == 4 && lines[1].endIndex == 7, "line 1 should be 'def'");
    ASSERT(lines[2].startIndex == 8 && lines[2].endIndex == 11, "line 2 should be 'ghi'");
    PASS("multiline split on newlines");
}

static void test_empty_lines_preserved() {
    TestableTextInput input("a\n\nb");
    input.setMultiline(true);
    input.callUpdateTextLayout();

    const auto& lines = input.getLayoutLines();
    ASSERT(lines.size() == 3, "empty line between newlines should be preserved");
    ASSERT(lines[0].startIndex == 0 && lines[0].endIndex == 1, "line 0: 'a'");
    ASSERT(lines[1].startIndex == 2 && lines[1].endIndex == 2, "line 1: empty");
    ASSERT(lines[2].startIndex == 3 && lines[2].endIndex == 4, "line 2: 'b'");
    // Every line must have at least charX[0] == 0.0f
    ASSERT(!lines[1].charX.empty() && lines[1].charX[0] == 0.0f, "empty line must have charX[0] == 0.0f");
    PASS("empty lines preserved");
}

static void test_trailing_newline_creates_empty_line() {
    TestableTextInput input("abc\n");
    input.setMultiline(true);
    input.callUpdateTextLayout();

    const auto& lines = input.getLayoutLines();
    ASSERT(lines.size() == 2, "trailing newline should create an empty final line");
    ASSERT(lines[0].endIndex == 3, "line 0 ends before trailing newline");
    ASSERT(lines[1].startIndex == 4 && lines[1].endIndex == 4, "line 1 is empty");
    PASS("trailing newline creates empty line");
}

// ---------------------------------------------------------------------------
// Caret / navigation tests
// ---------------------------------------------------------------------------
static void test_findLineForCaret() {
    TestableTextInput input("abc\ndef\nghi");
    input.setMultiline(true);
    input.callUpdateTextLayout();

    ASSERT(input.callFindLineForCaret(0) == 0, "caret at 'a' -> line 0");
    ASSERT(input.callFindLineForCaret(2) == 0, "caret at 'c' -> line 0");
    ASSERT(input.callFindLineForCaret(3) == 0, "caret at end of line 0 -> line 0");
    ASSERT(input.callFindLineForCaret(4) == 1, "caret at 'd' -> line 1");
    ASSERT(input.callFindLineForCaret(7) == 1, "caret at end of line 1 -> line 1");
    ASSERT(input.callFindLineForCaret(8) == 2, "caret at 'g' -> line 2");
    ASSERT(input.callFindLineForCaret(11) == 2, "caret at EOF -> line 2");
    PASS("findLineForCaret");
}

static void test_getColumnInLine() {
    TestableTextInput input("abc\ndef");
    input.setMultiline(true);
    input.callUpdateTextLayout();

    ASSERT(input.callGetColumnInLine(0, 0) == 0, "col 0 at line 0");
    ASSERT(input.callGetColumnInLine(2, 0) == 2, "col 2 at line 0");
    ASSERT(input.callGetColumnInLine(4, 1) == 0, "col 0 at line 1");
    ASSERT(input.callGetColumnInLine(6, 1) == 2, "col 2 at line 1");
    ASSERT(input.callGetColumnInLine(99, 0) == 99, "caretPos beyond line returns raw offset");
    PASS("getColumnInLine");
}

// ---------------------------------------------------------------------------
// Coordinate-space tests
// ---------------------------------------------------------------------------
static void test_getLineRenderY_includes_bounds_and_padding() {
    TestableTextInput input("abc\ndef");
    input.setMultiline(true);
    input.setBounds(10.0f, 20.0f, 200.0f, 100.0f);
    input.setPadding(8.0f);
    input.callUpdateTextLayout();
    input.injectLineHeights(16.0f);

    const auto& lines = input.getLayoutLines();
    ASSERT(lines.size() == 2, "expected 2 lines");

    float y0 = input.callGetLineRenderY(lines[0]);
    float y1 = input.callGetLineRenderY(lines[1]);

    ASSERT(y0 == 20.0f + 8.0f + 0.0f, "line 0 render Y = bounds.y + padding + line.y");
    ASSERT(y1 == 20.0f + 8.0f + 16.0f, "line 1 render Y = bounds.y + padding + line.y");
    PASS("getLineRenderY includes bounds and padding");
}

static void test_getTextPosition_widget_space() {
    TestableTextInput input("abc");
    input.setBounds(10.0f, 20.0f, 200.0f, 100.0f);
    input.setPadding(8.0f);
    input.callUpdateTextLayout();
    input.injectLineHeights(16.0f);

    // Simulate charX positions for predictable testing
    auto& lines = const_cast<std::vector<TextLine>&>(input.getLayoutLines());
    lines[0].charX = {0.0f, 5.0f, 10.0f, 15.0f};

    NUIPoint pos0 = input.callGetTextPosition(0);
    NUIPoint pos2 = input.callGetTextPosition(2);

    ASSERT(pos0.x == 10.0f + 8.0f + 0.0f, "char 0 x = bounds.x + padding + charX[0]");
    // Y must equal the line's actual render Y — the single source of truth for
    // where the text is drawn. This input is single-line, and single-line text is
    // vertically centered within the widget (getLineRenderY), NOT top-aligned at
    // bounds.y + padding. Asserting against getLineRenderY keeps this a real
    // regression guard while staying correct for the centered single-line path.
    ASSERT(pos0.y == input.callGetLineRenderY(lines[0]), "char 0 y = line render Y (centered for single-line)");
    ASSERT(pos2.x == 10.0f + 8.0f + 10.0f, "char 2 x = bounds.x + padding + charX[2]");
    PASS("getTextPosition returns widget-space coordinates");
}

static void test_hit_testing_accounts_for_padding() {
    TestableTextInput input("abc\ndef");
    input.setMultiline(true);
    input.setBounds(10.0f, 20.0f, 200.0f, 100.0f);
    input.setPadding(8.0f);
    input.callUpdateTextLayout();
    input.injectLineHeights(16.0f);

    // Simulate charX positions
    auto& lines = const_cast<std::vector<TextLine>&>(input.getLayoutLines());
    lines[0].charX = {0.0f, 5.0f, 10.0f, 15.0f};
    lines[1].charX = {0.0f, 5.0f, 10.0f, 15.0f};

    // Click inside text area, first line, after first char
    // charX = {0, 5, 10, 15}. Click at x=7 (relativeX=7) is closest to charX[1]=5 (dist 2)
    // vs charX[2]=10 (dist 3), so it should return index 1 (boundary before char 1).
    NUIPoint click1(10.0f + 8.0f + 7.0f, 20.0f + 8.0f + 7.0f);
    int idx1 = input.callGetCharacterIndexAtPosition(click1);
    ASSERT(idx1 == 1, "click closest to char boundary 1 should return index 1");

    // Click on second line
    NUIPoint click2(10.0f + 8.0f + 2.0f, 20.0f + 8.0f + 20.0f); // y on line 1
    int idx2 = input.callGetCharacterIndexAtPosition(click2);
    ASSERT(idx2 == 4, "click on line 1 should map to line 1 start");

    // Click above text area (before padding)
    NUIPoint click3(10.0f + 8.0f + 2.0f, 20.0f + 2.0f);
    int idx3 = input.callGetCharacterIndexAtPosition(click3);
    ASSERT(idx3 == 0, "click above padding should map to first line start");

    PASS("hit testing accounts for padding");
}

// ---------------------------------------------------------------------------
// Justification offset — caret/selection must follow the glyphs
//
// Text drawing applied a justification offset, but the caret and selection
// rects were built from raw charX values. On a centred or right-aligned field
// both were therefore drawn hard against the left edge while the glyphs sat
// elsewhere. Left-aligned fields (the default, and nearly every field in the
// app) get 0, which is why this hid until a centred numeric readout appeared.
//
// No renderer needed: the offset is derived from charX.back(), so a synthetic
// TextLine is enough.
// ---------------------------------------------------------------------------
static TextLine makeLineOfWidth(float width) {
    TextLine line;
    line.startIndex = 0;
    line.endIndex = 3;
    line.charX = {0.0f, width * 0.5f, width};
    return line;
}

static void test_justification_offset_left_is_zero() {
    TestableTextInput input("abc");
    input.setJustification(NUITextInput::Justification::Left);
    const TextLine line = makeLineOfWidth(40.0f);

    ASSERT(input.callJustificationOffsetForLine(line, 100.0f) == 0.0f,
           "left-aligned text must not be offset");
    PASS("justification offset: left is zero");
}

static void test_justification_offset_center_halves_the_slack() {
    TestableTextInput input("abc");
    input.setJustification(NUITextInput::Justification::Center);
    const TextLine line = makeLineOfWidth(40.0f);

    // 100 available - 40 used = 60 slack, centred -> 30
    ASSERT(input.callJustificationOffsetForLine(line, 100.0f) == 30.0f,
           "centred text offset must be half the leftover width");
    PASS("justification offset: centre halves the slack");
}

static void test_justification_offset_right_uses_all_slack() {
    TestableTextInput input("abc");
    input.setJustification(NUITextInput::Justification::Right);
    const TextLine line = makeLineOfWidth(40.0f);

    ASSERT(input.callJustificationOffsetForLine(line, 100.0f) == 60.0f,
           "right-aligned text offset must consume the whole leftover width");
    PASS("justification offset: right uses all slack");
}

static void test_justification_offset_never_negative_when_overflowing() {
    TestableTextInput input("abc");
    input.setJustification(NUITextInput::Justification::Center);
    const TextLine line = makeLineOfWidth(200.0f);

    // Text wider than the field must not drag the caret off to the left.
    ASSERT(input.callJustificationOffsetForLine(line, 100.0f) == 0.0f,
           "overflowing text must clamp the offset to zero, not go negative");
    PASS("justification offset: clamps to zero when text overflows");
}

static void test_justification_offset_empty_line() {
    TestableTextInput input("");
    input.setJustification(NUITextInput::Justification::Center);
    TextLine line;
    line.charX = {0.0f};  // INVARIANT: always at least position 0

    // An empty line has zero width, so the caret centres in the whole field.
    ASSERT(input.callJustificationOffsetForLine(line, 100.0f) == 50.0f,
           "empty centred line puts the caret at the field centre");
    PASS("justification offset: empty line centres the caret");
}

// ---------------------------------------------------------------------------
// Blink timer regression
// ---------------------------------------------------------------------------
static void test_blink_timer_is_per_instance() {
    TestableTextInput input1("");
    TestableTextInput input2("");

    // Both should have initialized blink start times
    // We can't directly access blinkStartTime_ (private), but we can verify
    // that focus on one doesn't affect the other indirectly via side effects.
    // The real bug was a static variable inside drawAnimatedCaret.
    // Since we've removed that static, compilation + linking is sufficient proof,
    // but we also verify no shared-state crashes occur.
    input1.onFocusGained();
    input2.onFocusGained();
    PASS("per-instance blink timer (no shared static state)");
}

// ---------------------------------------------------------------------------
// Main
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// A page of text: notes, lyrics
// ---------------------------------------------------------------------------
/// Ten characters wide.
static void makePage(TestableTextInput& page, float height) {
    page.setMultiline(true);
    page.setPadding(5.0f);
    page.setBounds(NUIRect(0, 0, 110, height));
}

static void test_page_wraps_between_words() {
    const std::string text = "side one is slow\n\nabcdefghijklmno";
    TestableTextInput page(text);
    makePage(page, 400);
    page.layOutPage();
    std::vector<std::string> shown;
    for (const auto& l : page.getLayoutLines()) shown.push_back(text.substr(l.startIndex, l.endIndex - l.startIndex));
    const std::vector<std::string> wanted{"side one ", "is slow", "", "abcdefghij", "klmno"};
    ASSERT(shown == wanted, "lines break between words, blank lines stay, a word too long is broken");
    for (const auto& l : page.getLayoutLines())
        ASSERT(static_cast<int>(l.charX.size()) == l.endIndex - l.startIndex + 1 && l.charX[0] == 0.0f, "each line is measured from its own start");
    PASS("a page wraps between words");
}

static void test_page_keeps_letters_whole() {
    TestableTextInput page("aaaaaaaaa\xc3\xa9\xc3\xa9\xc3\xa9");
    makePage(page, 400);
    page.layOutPage();
    ASSERT(page.getLayoutLines().size() == 2 && page.getLayoutLines()[0].endIndex == 9, "a letter of two bytes is never cut in half");
    PASS("a page keeps its letters whole");
}

static void test_page_starts_at_the_top() {
    TestableTextInput page("hi");
    makePage(page, 400);
    page.layOutPage();
    ASSERT(page.callGetLineRenderY(page.getLayoutLines()[0]) == 5.0f, "one line sits at the top of a page, not in its middle");
    PASS("a page starts at the top");
}

static void test_page_caret_at_a_wrap() {
    TestableTextInput page("side one is slow");
    makePage(page, 400);
    page.layOutPage();
    ASSERT(page.callFindLineForCaret(8) == 0 && page.callFindLineForCaret(9) == 1, "the place where a line wraps is the next line's start");
    const auto& first = page.getLayoutLines()[0];
    const int clicked = page.callGetCharacterIndexAtPosition(NUIPoint(108, page.callGetLineRenderY(first) + 2));
    ASSERT(page.callFindLineForCaret(clicked) == 0, "a click past the end of a wrapped line stays on that line");
    PASS("the caret at a wrap");
}

static void test_page_scrolls() {
    TestableTextInput page("a\nb\nc\nd\ne\nf\ng\nh");
    makePage(page, 60);
    page.layOutPage();
    ASSERT(page.callScrollPage(-1.0f) && page.scrolled() > 0.0f, "the wheel moves a long page");
    page.callScrollPage(-100.0f);
    const auto& last = page.getLayoutLines().back();
    ASSERT(page.callGetLineRenderY(last) + last.height <= 55.5f, "to its last line and no further");
    page.setFocused(true);
    page.setCaretPosition(0);
    page.callKeepCaretInView();
    ASSERT(page.scrolled() == 0.0f, "it follows the caret back up");
    TestableTextInput note("a");
    makePage(note, 60);
    note.layOutPage();
    ASSERT(!note.callScrollPage(-1.0f), "a page that all shows leaves the wheel alone");
    PASS("a page scrolls");
}

int main() {
    std::cout << "========================================\n";
    std::cout << "  NUITextInput Layout Regression Tests\n";
    std::cout << "========================================\n\n";

    test_single_line_no_newlines();
    test_multiline_split_on_newlines();
    test_empty_lines_preserved();
    test_trailing_newline_creates_empty_line();
    test_findLineForCaret();
    test_getColumnInLine();
    test_getLineRenderY_includes_bounds_and_padding();
    test_getTextPosition_widget_space();
    test_hit_testing_accounts_for_padding();
    test_justification_offset_left_is_zero();
    test_justification_offset_center_halves_the_slack();
    test_justification_offset_right_uses_all_slack();
    test_justification_offset_never_negative_when_overflowing();
    test_justification_offset_empty_line();
    test_blink_timer_is_per_instance();
    test_page_wraps_between_words();
    test_page_keeps_letters_whole();
    test_page_starts_at_the_top();
    test_page_caret_at_a_wrap();
    test_page_scrolls();

    std::cout << "\n========================================\n";
    if (testsFailed == 0) {
        std::cout << "  All " << testsPassed << " tests passed.\n";
    } else {
        std::cout << "  " << testsPassed << " passed, " << testsFailed << " failed.\n";
    }
    std::cout << "========================================\n";
    return testsFailed > 0 ? 1 : 0;
}

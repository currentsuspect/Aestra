// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// ProjectBrowserDialogTextFitTest: no drawn text escapes its box; long names/paths are shortened (#19).

#include "NUIComponent.h"
#include "NUITextInput.h"
#include "TextFit.h"
#include "ProjectBrowserModel.h"

#include <algorithm>
#include <cstdlib>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#define private public
#include "ProjectBrowserDialog.h"
#undef private

#include "../../Tests/Support/NullRenderer.h"

using namespace Aestra;
using namespace AestraUI;

namespace {

int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << "  " << (ok ? "PASS " : "FAIL ") << what << "\n";
    if (!ok)
        ++g_failures;
}

struct RecordedText {
    std::string text;
    NUIPoint position;
    float fontSize;
};

class RecordingRenderer : public Aestra::Testing::NullRenderer {
public:
    std::vector<RecordedText> texts;
    std::vector<NUIRect> clips;

    void drawText(const std::string& text, const NUIPoint& position, float fontSize, const NUIColor&) override {
        texts.push_back(RecordedText{text, position, fontSize});
    }
    void setClipRect(const NUIRect& rect) override { clips.push_back(rect); }
    void clearClipRect() override {}
};

bool endsWithEllipsis(const std::string& s) {
    return s.size() >= 3 && s.rfind("...") == s.size() - 3;
}

bool isDateRow(const std::string& s) {
    // The new format (13 Dec 2026): "Today 19:40", "Yesterday", "9 Dec", "2 Dec 2025".
    if (s.rfind("Today ", 0) == 0 || s == "Yesterday") return true;
    static const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    const auto space1 = s.find(' ');
    if (space1 == std::string::npos)
        return false;
    const auto space2 = s.find(' ', space1 + 1);
    if (space2 == std::string::npos)
        return false;
    const std::string month = s.substr(space1 + 1, space2 - space1 - 1);
    bool monthOk = false;
    for (const char* m : kMonths)
        monthOk = monthOk || month == m;
    if (!monthOk)
        return false;
    if (space1 == 0 || space2 == s.size() - 1 || s.size() != space2 + 5)
        return false;
    for (std::size_t i = 0; i < space1; ++i)
        if (!std::isdigit(static_cast<unsigned char>(s[i])))
            return false;
    for (std::size_t i = space2 + 1; i < s.size(); ++i)
        if (!std::isdigit(static_cast<unsigned char>(s[i])))
            return false;
    return true;
}

} // namespace

int main() {
    constexpr float kDialogW = 720.0f;
    constexpr float kDialogH = 480.0f;
    constexpr float kBoundsW = 1366.0f;
    constexpr float kBoundsH = 768.0f;

    const auto tmp = std::filesystem::temp_directory_path() / "aestra-project-browser-text-fit";
    std::error_code ec;
    std::filesystem::remove_all(tmp, ec);

    const std::string longName(120, 'N');
    auto deep = tmp;
    for (int i = 0; i < 12; ++i)
        deep /= ("a-very-long-directory-name-" + std::to_string(i));
    std::filesystem::create_directories(deep, ec);

    const auto projectPath = deep / (longName + ".aes");
    {
        std::ofstream out(projectPath, std::ios::binary);
        out << "x";
    }

    ProjectBrowserDialog dialog;
    dialog.setBounds({0.0f, 0.0f, kBoundsW, kBoundsH});
    dialog.show();

    // Folder view containing a 120-character project name in a deep folder.
    dialog.m_view = ProjectBrowserDialog::View::Folder;
    dialog.m_currentFolder = deep;
    dialog.m_lastFolder = deep;
    dialog.m_query.clear();
    if (dialog.m_search)
        dialog.m_search->setText("");
    dialog.rebuild();

    RecordingRenderer renderer;
    dialog.onRender(renderer);

    // The dialog's own rect: copying its width here broke on the 13 Dec redesign.
    const float dialogLeft = dialog.m_dialogRect.x;
    const float dialogRight = dialog.m_dialogRect.right();

    check(!renderer.texts.empty(), "render produced text");

    // Every recorded piece of text stays inside the dialog horizontally.
    for (const auto& rec : renderer.texts) {
        const float measured = renderer.measureText(rec.text, rec.fontSize).width;
        const float right = rec.position.x + measured;
        check(rec.position.x >= dialogLeft - 0.5f, "not past dialog left: \"" + rec.text + "\"");
        check(right <= dialogRight + 0.5f, "not past dialog right: \"" + rec.text + "\"");
    }

    bool sawFullName = false;
    const RecordedText* nameRec = nullptr;
    for (const auto& rec : renderer.texts) {
        if (rec.text == longName)
            sawFullName = true;
        if (endsWithEllipsis(rec.text) && rec.text.rfind("NNN", 0) == 0) { // the project name, not the line under it
            // Project name (ends with "..."); paths shortened in middle contain "..." but not at end.
            nameRec = &rec;
            if (rec.text != longName)
                nameRec = &rec;
        }
    }

    check(!sawFullName, "long project name was shortened");
    check(nameRec != nullptr, "shortened name found");
    check(nameRec && endsWithEllipsis(nameRec->text), "shortened name ends with \"...\"");

    // Row name ends before right-column text starts; right column is right-aligned in reserved space.
    bool nameEndsBeforeRight = false;
    bool rightAlignedDate = false;
    bool dateRightAlignedToRow = false;
    if (nameRec) {
        const float nameEnd = nameRec->position.x + renderer.measureText(nameRec->text, nameRec->fontSize).width;
        const float nameX = nameRec->position.x;

        // Find which rendered row this name is on.
        int renderedRow = -1;
        float rowNameY = nameRec->position.y;
        // Name rendering uses m_rowHeight - fontSizeM - 2; right uses m_rowHeight - fontSizeS - 2,
        // so compare ordering by finding a right-hand date on the nearest preceding/following lines.
        // Simpler robust check: find the shortest matching row rectangle by nameX and nameY proximity.
        std::vector<NUIRect> candidates;
        for (const auto& r : dialog.m_rowRects)
            candidates.push_back(r);
        (void)renderedRow;
        (void)rowNameY;

        // The name begins at r.x + 8; verify nameEnd <= r.right() - reservedRight - 8 when a right value exists.
        for (const auto& r : candidates) {
            if (std::abs(r.x + 12.0f - nameX) > 0.5f)
                continue;
            // Find the rendered date for this row.
            for (const auto& rec : renderer.texts) {
                if (!isDateRow(rec.text))
                    continue;
                if (rec.position.x <= nameEnd + 0.5f)
                    continue;
                const float recEnd = rec.position.x + renderer.measureText(rec.text, rec.fontSize).width;
                if (recEnd <= nameEnd + 0.5f)
                    continue;
                nameEndsBeforeRight = nameEnd <= rec.position.x + 0.5f;
                rightAlignedDate = std::abs(recEnd - (r.right() - 12.0f)) <= 0.5f;
                dateRightAlignedToRow = rightAlignedDate;
                if (nameEndsBeforeRight && rightAlignedDate)
                    break;
            }
            if (nameEndsBeforeRight)
                break;
        }
    }
    check(nameEndsBeforeRight, "row name ends before right-column text starts on same row");
    check(dateRightAlignedToRow, "right-column date is right-aligned");
    check(rightAlignedDate, "right column right-aligned");

    // Long current-folder path is shortened, not printed in full.
    const std::string fullPath = deep.string();
    bool sawFullPath = false;
    bool sawShortenedPath = false;
    for (const auto& rec : renderer.texts) {
        if (rec.text == fullPath)
            sawFullPath = true;
        if (rec.text.find("...") != std::string::npos)
            sawShortenedPath = true;
    }
    check(!sawFullPath, "long folder path was shortened");
    check(sawShortenedPath, "deep path shortened");

    check(!renderer.clips.empty(), "clip rects used");

    // Code-point boundaries in shared truncation + candidate that actually fits.
    {
        RecordingRenderer fitRenderer;
        const std::string prefix(23, 'W');
        const std::string utf8Text = prefix + "\xC3\xA9" + std::string(50, 'x');
        const float fontSize = 12.0f;
        const float maxW = fitRenderer.measureText(prefix + "...", fontSize).width;
        const std::string fitted = ellipsizeEnd(fitRenderer, utf8Text, fontSize, maxW);
        check(fitted == prefix + "...", "ellipsizeEnd truncates at UTF-8 boundary + fits width");
        check(fitRenderer.measureText(fitted, fontSize).width <= maxW + 0.5f, "ellipsizeEnd output fits max width");
        check(ellipsizeEnd(fitRenderer, utf8Text, fontSize, maxW) != utf8Text, "not full input");

        const float narrow = fitRenderer.measureText("...", fontSize).width - 1.0f;
        const std::string narrowOut = ellipsizeEnd(fitRenderer, utf8Text, fontSize, narrow);
        check(narrowOut != utf8Text, "width smaller than ellipsis never returns full input");
        check(fitRenderer.measureText(narrowOut, fontSize).width <= narrow + 0.5f, "narrow output fits");

        const std::string mid =
            ellipsizeMiddle(fitRenderer, utf8Text, fontSize, fitRenderer.measureText(prefix + "...", fontSize).width);
        check(mid != utf8Text, "ellipsizeMiddle shortened");
        const std::size_t leadPos = mid.find(static_cast<char>(0xC3));
        check(leadPos == std::string::npos ||
                  (leadPos + 1 < mid.size() && static_cast<unsigned char>(mid[leadPos + 1]) == 0xA9),
              "no split UTF-8 code point");
    }

    // Mouse scrolling inside list scrolls bounded; outside list does not.
    {
        ProjectBrowserDialog scrollDialog;
        scrollDialog.setBounds({0.0f, 0.0f, kBoundsW, kBoundsH});
        scrollDialog.show();
        scrollDialog.m_view = ProjectBrowserDialog::View::Folder;
        scrollDialog.m_rows.clear();
        for (int i = 0; i < 100; ++i)
            scrollDialog.m_rows.push_back(ProjectBrowserRow{"row" + std::to_string(i), "", false, {}});
        scrollDialog.m_query.clear();
        scrollDialog.m_scroll = 0;
        scrollDialog.calculateLayout();
        scrollDialog.m_rows.clear();
        for (int i = 0; i < 100; ++i)
            scrollDialog.m_rows.push_back(ProjectBrowserRow{"row" + std::to_string(i), "", false, {}});
        scrollDialog.m_visibleRows = 5;

        NUIMouseEvent wheel;
        wheel.type = NUIMouseEventType::Scroll;
        wheel.position = scrollDialog.m_listRect.center();
        wheel.wheelDelta = -1.0f;
        scrollDialog.onMouseEvent(wheel);
        check(scrollDialog.m_scroll == 1, "wheel down scrolls list down one");
        wheel.wheelDelta = 1.0f;
        scrollDialog.onMouseEvent(wheel);
        check(scrollDialog.m_scroll == 0, "wheel up scrolls list up one");

        const int before = scrollDialog.m_scroll;
        wheel.position = {0.0f, 0.0f};
        wheel.wheelDelta = -1.0f;
        scrollDialog.onMouseEvent(wheel);
        check(scrollDialog.m_scroll == before, "wheel outside list does not scroll list");
        scrollDialog.hide();
    }

    // Search finds a project wherever it lives, not only in the place on screen (13 Dec 2026).
    {
        ProjectBrowserDialog searchDialog;
        searchDialog.setBounds({0.0f, 0.0f, kBoundsW, kBoundsH});
        searchDialog.show();
        ProjectPlace elsewhere;
        elsewhere.name = "Elsewhere";
        elsewhere.folder = deep;
        elsewhere.count = 1;
        searchDialog.m_places = {ProjectPlace{"Recent", {}, 0, true}, elsewhere};
        searchDialog.m_view = ProjectBrowserDialog::View::Folder;
        searchDialog.m_currentFolder = tmp; // looking at a folder that does not hold it
        searchDialog.m_search->setText("NNNN");
        bool found = false;
        for (const auto& r : searchDialog.m_rows) if (!r.isFolder && r.path == projectPath.string()) found = true;
        check(found, "search finds a project in another place");
        searchDialog.hide();
    }

    // Printable search + editing route.
    {
        ProjectBrowserDialog keyDialog;
        keyDialog.setBounds({0.0f, 0.0f, kBoundsW, kBoundsH});
        keyDialog.show();
        keyDialog.m_search->setFocused(true);
        keyDialog.m_search->setText("");
        keyDialog.onCharacter(static_cast<unsigned int>('a'));
        check(keyDialog.m_query == "a", "printable character reaches focused search");
        check(keyDialog.m_search->getText() == "a", "search text updated");

        NUIKeyEvent selectAll;
        selectAll.keyCode = NUIKeyCode::A;
        selectAll.pressed = true;
        selectAll.modifiers = NUIModifiers::Ctrl;
        keyDialog.onKeyEvent(selectAll);
        check(keyDialog.m_search->getSelectionLength() == static_cast<int>(keyDialog.m_search->getText().size()),
              "Ctrl+A forwarded to search");
        keyDialog.hide();
    }

    dialog.hide();
    std::filesystem::remove_all(tmp, ec);

    std::cout << (g_failures == 0 ? "ALL PASSED\n" : "FAILURES\n");
    return g_failures == 0 ? 0 : 1;
}

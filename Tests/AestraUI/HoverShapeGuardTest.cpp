// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Guard: a hover or pressed fill follows the shape of what is hovered (owner, 21 Nov 2026: the hovers were plain rectangles over
// rounded pills, chips and panels, so their corners poked out). The rule is one helper, Depth::hoverFill (the component's own
// radius, a capsule stays a capsule), or fillRoundedRect with that radius. This test reads the source tree and fails on a
// fillRect line that names a hover, hot or pressed state, outside the short list of files whose components are sharp by design
// (Design Spec: radius none, or a plain data cell). A rounded component added later cannot slip a rectangle in.
//
// It runs over fixtures first so the rule cannot go quiet, and fails if the scan reaches fewer than 500 files.

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#ifndef AESTRA_SOURCE_DIR
#define AESTRA_SOURCE_DIR "."
#endif

namespace fs = std::filesystem;

namespace {
int g_failures = 0, g_checks = 0;
void check(bool ok, const std::string& what) {
    ++g_checks;
    if (!ok) {
        std::cout << "  FAIL " << what << "\n";
        ++g_failures;
    }
}

// Each fillRect call is read whole (to its closing parenthesis, across line breaks), together with the code before it on its
// own line (an `if (hot)` guarding it). A hover/pressed state in either is a violation, reported at the line of the call.
std::vector<int> offending(const std::string& text) {
    static const std::regex fill("\\bfillRect\\s*\\(");
    static const std::regex state("\\b(\\w*[Hh]over\\w*|\\w*[Hh]ot|\\w*[Pp]ressed\\w*|isHovered)\\b|\"hover\"|\"pressed\"");
    // Comments out, line breaks kept, so offsets still map to lines.
    std::string code;
    code.reserve(text.size());
    std::stringstream ss(text);
    for (std::string l; std::getline(ss, l);) {
        const size_t cut = l.find("//");
        code += (cut == std::string::npos ? l : l.substr(0, cut)) + "\n";
    }
    std::vector<int> lines;
    for (auto it = std::sregex_iterator(code.begin(), code.end(), fill); it != std::sregex_iterator(); ++it) {
        const size_t open = static_cast<size_t>(it->position()) + static_cast<size_t>(it->length()) - 1;
        size_t close = open;
        for (int depth = 0; close < code.size(); ++close) {
            if (code[close] == '(') ++depth;
            else if (code[close] == ')' && --depth == 0) break;
        }
        const size_t lineStart = code.rfind('\n', static_cast<size_t>(it->position()));
        const size_t from = lineStart == std::string::npos ? 0 : lineStart + 1;
        const std::string call = code.substr(from, std::min(close + 1, code.size()) - from);
        if (!std::regex_search(call, state)) continue;
        const int line = 1 + static_cast<int>(std::count(code.begin(), code.begin() + static_cast<std::ptrdiff_t>(from), '\n'));
        if (lines.empty() || lines.back() != line) lines.push_back(line);
    }
    return lines;
}

std::string slurp(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// Components that are sharp by design, so their hover rectangle IS their shape.
const std::map<std::string, std::string>& allowlist() {
    static const std::map<std::string, std::string> list = {
        {"AestraUI/Widgets/FlatSlider.h", "the flat slider thumb is a sharp 6 px bar"},
        {"AestraUI/Widgets/AestraEQEditor.cpp", "EQ band nodes are sharp squares and band tabs are sharp rectangles"},
        {"AestraUI/Base/NUICustomTitleBar.cpp", "the version chip is a sharp filled and stroked rectangle"},
        {"AestraUI/Widgets/NUIStepSequencer.cpp", "step cells are sharp rectangles with a 1 px stroke"},
        {"AestraUI/Widgets/PluginPresetBar.cpp", "2 px dots of the more-menu glyph"},
        {"AestraUI/Widgets/SpanTool.h", "the marker's bar in the ruler is flat and sharp (FD-115, the owner's pick)"},
        {"AestraUI/Widgets/UIInsertRoutePicker.cpp", "sharp trigger and list rows (Design Spec: dropdown lists are radius none)"},
        {"AestraUI/Widgets/UIRoutingMapDraw.cpp", "routing list rows are full-width sharp rows"},
        {"Source/Components/TrackUIComponent.cpp", "a track header is a full-width lane row"},
        {"Source/Panels/AuditionFilesPage.cpp", "the Audition pages draw sharp rectangular buttons and rows"},
        {"Source/Panels/AuditionHub.cpp", "the Audition pages draw sharp rectangular buttons, nav rows and cover art"},
        {"Source/Panels/AuditionHubItem.cpp", "the Audition item page draws a sharp rectangular button"},
        {"Source/Panels/AuditionQueuePage.cpp", "the Audition pages draw sharp rectangular buttons and rows"},
    };
    return list;
}
} // namespace

int main() {
    check(!offending("r.fillRect(chip, hovered ? a : b);").empty(), "a fillRect over a hovered chip is caught");
    check(!offending("if (hot) r.fillRect(row, c);").empty(), "a fillRect under a hot condition is caught");
    check(!offending("r.fillRect(b, m_hoverColor);").empty(), "a hover colour in a fillRect is caught");
    check(!offending("r.fillRect(b, theme.getColor(\"pressed\"));").empty(), "the pressed token in a fillRect is caught");
    check(offending("renderer.fillRect(rect,\n                  hovered ? c.raised : c.body);") == std::vector<int>{1},
          "a fillRect whose hover state is on the next line is caught, at the line of the call");
    check(offending("r.fillRect(bg, card);\nconst bool hovered = true;").empty(), "a hover named after a finished fillRect call is quiet");
    check(offending("Depth::hoverFill(r, chip, 10.0f, c);\nr.fillRoundedRect(chip, 3.0f, hovered ? a : b);\nr.fillRect(bg, card);").empty(),
          "hoverFill, fillRoundedRect and a plain fillRect are quiet");

    const fs::path root = AESTRA_SOURCE_DIR;
    int files = 0;
    std::set<std::string> used;
    for (const char* top : {"AestraUI", "Source"}) {
        if (!fs::exists(root / top)) {
            check(false, std::string("source folder not found: ") + (root / top).string());
            continue;
        }
        for (const auto& e : fs::recursive_directory_iterator(root / top)) {
            if (!e.is_regular_file()) continue;
            const std::string ext = e.path().extension().string();
            if (ext != ".cpp" && ext != ".h" && ext != ".mm") continue;
            const std::string rel = fs::relative(e.path(), root).generic_string();
            if (rel.find("/External/") != std::string::npos) continue;
            ++files;
            const auto lines = offending(slurp(e.path()));
            if (lines.empty()) continue;
            if (allowlist().count(rel)) {
                used.insert(rel);
                continue;
            }
            for (int n : lines) check(false, rel + ":" + std::to_string(n) + " fills a hover/pressed state with fillRect: use Depth::hoverFill with the component's radius");
        }
    }
    check(files > 500, "the scan reached the source tree (" + std::to_string(files) + " files)");
    for (const auto& [file, why] : allowlist()) check(used.count(file) == 1, "allowlist entry is still needed: " + file + " (" + why + ")");

    std::cout << g_checks << " checks, " << g_failures << " failure(s)\n";
    std::cout << (g_failures == 0 ? "ALL PASS\n" : "FAILURES\n");
    return g_failures == 0 ? 0 : 1;
}

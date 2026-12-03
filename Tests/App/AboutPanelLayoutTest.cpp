// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "Settings/JustifiedText.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

using Aestra::JustifiedLine;
using Aestra::wrapJustifiedParagraphs;

namespace {

Aestra::MeasureTextFn monospace(float perChar) {
    return [perChar](const std::string& s) { return perChar * static_cast<float>(s.size()); };
}

void expect(bool cond, const char* msg) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        std::exit(1);
    }
}

} // namespace

int main() {
    const auto measure = monospace(10.0f);

    {
        auto lines = wrapJustifiedParagraphs("one two three four five six", 100.0f, measure);
        expect(lines.size() >= 2, "narrow width wraps to multiple lines");
        expect(!lines.front().lastInParagraph, "first line not last in paragraph");
        expect(lines.back().lastInParagraph, "last line flagged");
        for (const auto& line : lines) {
            if (!line.lastInParagraph) {
                expect(line.naturalWidth <= 100.0f, "wrapped line fits width");
            }
        }
    }

    {
        auto lines = wrapJustifiedParagraphs("alpha beta\n\ngamma", 10000.0f, measure);
        expect(lines.size() == 2, "blank line splits paragraphs");
        expect(lines[0].lastInParagraph, "first paragraph last line");
        expect(lines[1].lastInParagraph, "second paragraph last line");
        expect(lines[0].words.size() == 2, "words split on whitespace");
        expect(lines[1].words[0] == "gamma", "second paragraph content");
    }

    {
        auto lines = wrapJustifiedParagraphs("alpha   \n beta\tgamma", 10000.0f, measure);
        expect(lines.size() == 1, "single line");
        expect(lines[0].words.size() == 3, "inner whitespace collapsed");
        expect(lines[0].words[1] == "beta", "word order kept");
    }

    {
        auto lines = wrapJustifiedParagraphs("supercalifragilistic", 50.0f, measure);
        expect(lines.size() == 1, "overlong word not split");
    }

    {
        auto lines = wrapJustifiedParagraphs("alpha beta", 10000.0f, measure);
        expect(lines.size() == 1, "fits on one line");
        expect(lines[0].naturalWidth == 100.0f, "natural width measured incl space");
    }

    {
        float sp = Aestra::spaceWidth(measure);
        expect(std::fabs(sp - 10.0f) < 0.001f, "space width from kerning-free pair");
    }

    {
        auto lines = wrapJustifiedParagraphs("", 100.0f, measure);
        expect(lines.empty(), "empty text no lines");
        auto lines2 = wrapJustifiedParagraphs("alpha beta", 100.0f, nullptr);
        expect(lines2.empty(), "null measure no lines");
    }

    {
        auto lines = wrapJustifiedParagraphs("a\r\nb", 100.0f, measure);
        expect(lines.size() == 1 && lines[0].words.size() == 2, "CRLF treated as space");
    }

    std::printf("OK\n");
    return 0;
}

// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <algorithm>
#include <cctype>
#include <functional>
#include <string>
#include <vector>

namespace Aestra {

struct JustifiedLine {
    std::vector<std::string> words;
    float naturalWidth = 0.0f;
    bool lastInParagraph = true;
};

using MeasureTextFn = std::function<float(const std::string&)>;

inline float spaceWidth(const MeasureTextFn& measure) {
    if (!measure)
        return 0.0f;
    const float pair = measure("a a");
    const float solo = measure("a");
    return std::max(0.0f, pair - solo * 2.0f);
}

inline std::vector<std::string> splitJustifiedWords(const std::string& text) {
    std::vector<std::string> words;
    std::string word;
    for (unsigned char c : text) {
        if (std::isspace(c)) {
            if (!word.empty()) {
                words.push_back(word);
                word.clear();
            }
        } else {
            word.push_back(static_cast<char>(c));
        }
    }
    if (!word.empty())
        words.push_back(word);
    return words;
}

inline std::string joinJustifiedParagraph(const std::string& paragraph) {
    std::string out;
    bool pendingSpace = false;
    bool wrote = false;
    for (unsigned char c : paragraph) {
        if (std::isspace(c)) {
            pendingSpace = wrote;
            continue;
        }
        if (pendingSpace) {
            out.push_back(' ');
            pendingSpace = false;
        }
        out.push_back(static_cast<char>(c));
        wrote = true;
    }
    return out;
}

inline std::vector<JustifiedLine> wrapJustifiedParagraphs(const std::string& text, float maxWidth,
                                                          const MeasureTextFn& measure) {
    std::vector<JustifiedLine> lines;
    if (!measure)
        return lines;
    const float width = std::max(1.0f, maxWidth);
    const float sp = spaceWidth(measure);

    std::vector<std::string> paragraphs;
    {
        std::string rest = text;
        size_t pos;
        while ((pos = rest.find("\n\n")) != std::string::npos) {
            paragraphs.push_back(rest.substr(0, pos));
            rest.erase(0, pos + 2);
        }
        paragraphs.push_back(rest);
    }

    for (const std::string& rawParagraph : paragraphs) {
        const std::string paragraph = joinJustifiedParagraph(rawParagraph);
        if (paragraph.empty())
            continue;

        const std::vector<std::string> words = splitJustifiedWords(paragraph);
        std::vector<std::vector<std::string>> wrapped;
        std::vector<std::string> current;
        float currentWidth = 0.0f;

        for (const std::string& word : words) {
            const float wordWidth = measure(word);
            if (!current.empty() && currentWidth + sp + wordWidth > width) {
                wrapped.push_back(current);
                current.clear();
                currentWidth = 0.0f;
            }
            if (!current.empty())
                currentWidth += sp;
            current.push_back(word);
            currentWidth += wordWidth;
        }
        if (!current.empty())
            wrapped.push_back(current);

        for (size_t i = 0; i < wrapped.size(); ++i) {
            JustifiedLine line;
            line.words = wrapped[i];
            line.naturalWidth = 0.0f;
            for (const std::string& word : line.words)
                line.naturalWidth += measure(word);
            if (line.words.size() > 1)
                line.naturalWidth += sp * static_cast<float>(line.words.size() - 1);
            line.lastInParagraph = (i + 1 == wrapped.size());
            lines.push_back(line);
        }
    }
    return lines;
}

} // namespace Aestra

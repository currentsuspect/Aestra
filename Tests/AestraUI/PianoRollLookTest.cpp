// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// The piano roll reads in every theme (owner, 22 Dec 2026: "very washed out"). On light themes notes stood 1.9:1 off the
// grid, the black and white keys 1.3:1 apart and neighbouring rows 1.07:1. These floors keep them apart.

#include "PianoRollLook.h"

#include <algorithm>
#include <iostream>
#include <string>

using namespace AestraUI;

namespace {
int gFailures = 0;

void check(bool ok, const std::string& label) {
    if (ok) return;
    std::cout << "[FAIL] " << label << '\n';
    ++gFailures;
}

float contrast(const NUIColor& a, const NUIColor& b) {
    const float x = clipRelativeLuminance(a), y = clipRelativeLuminance(b);
    return (std::max(x, y) + 0.05f) / (std::min(x, y) + 0.05f);
}
} // namespace

int main() {
    auto& themes = NUIThemeManager::getInstance();
    constexpr int kC = 60, kCSharp = 61, kD = 62;
    for (const auto& kit : NUIThemePresets::kitThemes()) {
        const std::string key = kit.key;
        themes.setActiveTheme(key);
        const auto natural = PianoRollLook::rowFill(kD, 0, ScaleType::Chromatic);
        const auto accidental = PianoRollLook::rowFill(kCSharp, 0, ScaleType::Chromatic);
        const auto root = PianoRollLook::rowFill(kC, 0, ScaleType::Major);
        check(contrast(natural, accidental) >= 1.15f, key + ": natural and accidental rows are told apart");
        check(contrast(root, PianoRollLook::rowFill(kD, 0, ScaleType::Major)) >= 1.1f, key + ": the root's row stands out");
        check(contrast(PianoRollLook::naturalKey(), PianoRollLook::accidentalKey()) >= 1.8f, key + ": the keys read as a keyboard");
        for (int i = 0; i < PALETTE_SIZE; ++i) {
            const auto unit = NUIColor::fromARGB(TRACK_PALETTE[i]);
            const std::string at = key + ", colour " + std::to_string(i);
            const auto loud = PianoRollLook::velocityFill(unit, 1.0f), soft = PianoRollLook::velocityFill(unit, 0.2f);
            for (const auto& row : {natural, accidental, root})
                check(contrast(loud, row) >= 3.0f, at + ": a full-velocity note reads on every row");
            check(contrast(soft, natural) < contrast(loud, natural), at + ": a soft note is quieter than a loud one");
            PianoRollLook::NoteState selected;
            selected.selected = true;
            check(contrast(PianoRollLook::noteFill(loud, selected), natural) > contrast(loud, natural), at + ": selecting a note makes it stand out more");
            check(contrast(PianoRollLook::noteLabelColor(loud), loud) >= 3.0f, at + ": the tag reads on its note");
        }
    }
    // The status line (22 Dec): in a narrow piano roll the hints were printed over the bar and key on the left.
    const auto width = [](const std::string& text) { return static_cast<float>(text.size()) * 6.0f; };
    const std::string all = PianoRollLook::hintsThatFit(5000.0f, width);
    check(all.find("Drag places") == 0 && all.find("Ctrl+D duplicates") != std::string::npos, "a wide status line shows every hint");
    for (float room = -40.0f; room < 700.0f; room += 7.0f) {
        const std::string hints = PianoRollLook::hintsThatFit(room, width);
        check(hints.empty() || width(hints) <= room, "the hints stay inside the room they have");
        check(all.compare(0, hints.size(), hints) == 0, "and the first ones are the ones kept");
    }
    std::cout << (gFailures ? "PianoRollLookTest FAILED\n" : "PianoRollLookTest passed\n");
    return gFailures ? 1 : 0;
}

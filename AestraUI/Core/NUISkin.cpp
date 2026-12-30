// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "NUISkin.h"

#include "NUIThemeSystem.h"
#include <cmath>
#include <algorithm>
#include <cctype>
#include <iterator>

namespace AestraUI {
namespace Skin {

bool dark() { return on() && NUIThemeManager::getInstance().getCurrentTheme().mode == 0; }
void store(NUISkin skin) { Detail::g_current = skin; }

NUISkin fromName(const std::string& name) {
    if (name == "flat") return NUISkin::Flat;
    if (name == "tactile") return NUISkin::Tactile;
    return NUISkin::Classic;
}

void apply(NUIThemeProperties& t) {
    if (!on()) return;
    const bool deep = tactile();
    const auto hex = [](uint32_t rgb) { return NUIColor::fromHex(rgb); };
    // Judged on the owner's TV, 29 Dec 2026. Greys stay within 2 of neutral (red minus blue), every surface is one solid
    // colour, and a well is at least ten steps darker than what it is cut into.
    t.backgroundPrimary = hex(0x090909);
    t.backgroundSecondary = hex(0x151514);
    t.surfaceTertiary = hex(deep ? 0x242322 : 0x272625);
    t.surfaceRaised = hex(deep ? 0x3b3a39 : 0x3b3a39);
    t.timelineBed = hex(deep ? 0x050505 : 0x070707);
    t.mixerStripBg = t.surfaceTertiary;
    t.editorCard = t.backgroundSecondary;
    t.editorWell = t.timelineBed;
    t.editorControl = hex(0x0c0b0a);
    t.meterBackground = t.timelineBed;
    t.inputBgDefault = t.timelineBed;
    t.inputBgHover = t.timelineBed;

    t.textPrimary = hex(0xebe7e3);
    t.textSecondary = hex(0xb3b0ad);
    t.textMuted = hex(0x8f8c89);
    t.textDisabled = hex(0x565453);
    t.borderSubtle = hex(0x2b2a29);
    t.border = t.borderSubtle;
    t.borderStrong = hex(0x474645);
    t.divider = t.surfaceTertiary;
    t.controlEdge = hex(0x3b3a39);
    t.controlSelected = hex(deep ? 0x302f2e : 0x333231);
    t.controlGuide = hex(0x767371);

    t.primary = hex(0xd1ceca);
    t.primaryHover = hex(0xe3dfdb);
    t.primaryPressed = hex(0xb5b2af);
    t.secondary = hex(0xc2bfbb);
    t.meterSafe = t.primary;
    t.accentCyan = t.primary;
    t.accentMagenta = hex(0xbab7b4);
    t.accentLime = hex(0x908e8b);
    t.selectedText = t.textPrimary;
    t.selectionFill = t.controlSelected;
    t.selectionTint = hex(0x1f1e1d);
    t.selectionEdge = t.primary;
    t.hoverSelected = t.primaryHover;
    t.accentText = t.primary;
    t.playhead = t.textPrimary;

    t.buttonBgDefault = t.surfaceTertiary;
    t.buttonBgHover = t.controlSelected;
    t.toggleDefault = t.surfaceTertiary;
    t.toggleHover = t.controlSelected;
    t.neuHi = NUIColor::white().withAlpha(0.15f);
    t.neuLo = NUIColor::black().withAlpha(0.85f);
}

std::string label(const std::string& text) {
    std::string out = text;
    if (!on()) {
        for (auto& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        return out;
    }
    // Already written in sentence case: leave it, so "Aestra EQ" keeps its capitals.
    const bool shouted = std::none_of(out.begin(), out.end(), [](unsigned char c) { return std::islower(c) != 0; });
    if (!shouted) return out;
    // Letters that stand for something keep their capitals: "EQ", "HP", "Input LUFS".
    static constexpr const char* kInitials[] = {"EQ", "HP", "LP", "BP", "LS", "HS", "LR", "SC", "DSP", "LUFS", "RMS", "LFO", "FX", "MIDI", "BPM", "CPU", "UI"};
    bool first = true;
    for (size_t i = 0; i < out.size();) {
        if (std::isalpha(static_cast<unsigned char>(out[i])) == 0) { ++i; continue; }
        size_t end = i;
        while (end < out.size() && std::isalpha(static_cast<unsigned char>(out[end])) != 0) ++end;
        const std::string word = out.substr(i, end - i);
        const bool initials = std::any_of(std::begin(kInitials), std::end(kInitials), [&](const char* k) { return word == k; });
        for (size_t c = i + (first ? 1 : 0); !initials && c < end; ++c) out[c] = static_cast<char>(std::tolower(static_cast<unsigned char>(out[c])));
        first = false;
        i = end;
    }
    return out;
}

} // namespace Skin
// The theme manager's side of the skin lives here, next to what it applies.
NUIThemeProperties& NUIThemeManager::getCurrentThemeMutable() {
    if (skinnedActive_) return skinned_;
    return themes_[activeTheme_];
}

void NUIThemeManager::setSkin(NUISkin skin) {
    if (Skin::current() == skin) return;
    Skin::store(skin);
    notifyThemeChanged();
}

void NUIThemeManager::setTrackHeaderWidth(float width) {
    Skin::Detail::g_headerWidth = std::isfinite(width) ? std::clamp(std::round(width), Skin::kHeaderMinWidth, Skin::kHeaderMaxWidth) : Skin::kHeaderMinWidth;
    skinned_.layout.trackControlsWidth = Skin::headerWidth(); // read every frame; no theme change, nothing else moves
}

void NUIThemeManager::refreshSkin() {
    // The greys were chosen for dark Monolith. Any other theme keeps its colours and takes only the shapes.
    const auto it = themes_.find(activeTheme_);
    skinnedActive_ = Skin::on() && it != themes_.end() && it->second.mode == 0;
    if (!skinnedActive_) return;
    skinned_ = it->second;
    skinned_.layout.trackControlsWidth = Skin::headerWidth();
    if (activeTheme_ == "monolith-dark") Skin::apply(skinned_);
}

} // namespace AestraUI

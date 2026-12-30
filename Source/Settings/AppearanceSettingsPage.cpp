// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AppearanceSettingsPage.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../Core/Preferences.h"

#include <algorithm>
#include <string>
#include <vector>

namespace Aestra {

namespace {
/// The fifteen Aestra Kit variants (FD-79), in the kit's order: Ink first, then Ember. Monolith is the default.
const std::vector<AestraUI::NUIThemePresets::KitTheme>& themeList() { return AestraUI::NUIThemePresets::kitThemes(); }

/// Older preference values name Ink, the default until 29 Dec 2026, by its earlier keys (Ink since 21 Nov 2026; Ember has its own keys).
std::string canonicalTheme(const std::string& name) {
    if (name == "Aestra-dark" || name == "aestra-dark") return "ink-dark";
    if (name == "Aestra-light") return "ink-light";
    if (name == "high-contrast-dark") return "ink-hc";
    return name;
}

struct Surface { AestraUI::NUISkin skin; const char* label; const char* key; const char* note; };
constexpr Surface kSurfaces[] = {{AestraUI::NUISkin::Tactile, "Neo-tactile", "tactile", "Raised and sunken"},
                                 {AestraUI::NUISkin::Flat, "Flat", "flat", "Lightest to draw"},
                                 {AestraUI::NUISkin::Classic, "Classic", "classic", "As it was"}};
int indexForSkin(AestraUI::NUISkin skin) {
    for (int i = 0; i < 3; ++i) if (kSurfaces[i].skin == skin) return i;
    return 0;
}

const AestraUI::NUIThemePresets::KitTheme* kitFor(const std::string& themeName) {
    const std::string key = canonicalTheme(themeName);
    for (const auto& kit : themeList()) if (key == kit.key) return &kit;
    return nullptr;
}

/// The palettes, each once, in the kit's order.
const std::vector<std::string>& families() {
    static const std::vector<std::string> names = [] {
        std::vector<std::string> out;
        for (const auto& kit : themeList())
            if (std::find(out.begin(), out.end(), kit.name) == out.end()) out.emplace_back(kit.name);
        return out;
    }();
    return names;
}

/// A palette in one of its shades (0 dark, 1 light, 2 high contrast); empty when it has none.
std::string themeKey(const std::string& family, int mode) {
    for (const auto& kit : themeList()) if (family == kit.name && kit.mode == mode) return kit.key;
    return {};
}
}

AppearanceSettingsPage::AppearanceSettingsPage() {
    createUI();
}

void AppearanceSettingsPage::createUI() {
    // Surface: how things are shaped. Apart from the colours (owner, 29 Dec 2026), and shown at once like them.
    std::vector<LookCards::Card> surfaces;
    for (const auto& surface : kSurfaces) surfaces.push_back({surface.label, surface.note, surface.skin, {}});
    m_surfaceCards = std::make_shared<LookCards>(std::move(surfaces), 328.0f);
    m_surfaceCards->onPicked = [this](int index) { selectSkin(kSurfaces[index].skin); };
    addChild(m_surfaceCards);

    std::vector<LookCards::Card> palettes;
    for (const auto& family : families()) {
        const auto look = AestraUI::NUIThemePresets::createKitTheme(themeKey(family, 0));
        palettes.push_back({family, {}, AestraUI::NUISkin::Classic,
                            {look.backgroundPrimary, look.surfaceTertiary, look.surfaceRaised, look.primary}});
    }
    m_paletteCards = std::make_shared<LookCards>(std::move(palettes), 112.0f);
    m_paletteCards->onPicked = [this](int index) {
        const auto* now = kitFor(m_pendingTheme);
        const std::string& family = families()[static_cast<size_t>(index)];
        const std::string same = themeKey(family, now ? now->mode : 0); // keep the shade when the palette has it
        selectTheme(same.empty() ? themeKey(family, 0) : same);
    };
    addChild(m_paletteCards);

    m_shadeDropdown = std::make_shared<AestraUI::NUIDropdown>();
    for (const auto* label : {"Dark", "Light", "High contrast"}) m_shadeDropdown->addItem(label, static_cast<int>(m_shadeDropdown->getItemCount()));
    m_shadeDropdown->setOnSelectionChanged([this](int index) {
        const auto* now = kitFor(m_pendingTheme);
        if (m_syncingSelection || !now) return;
        const std::string key = themeKey(now->name, index);
        if (key.empty()) showCurrent(); // this palette has no such shade
        else selectTheme(key);
    });
    addChild(m_shadeDropdown);

    onShow();
}

void AppearanceSettingsPage::onShow() {
    auto& manager = AestraUI::NUIThemeManager::getInstance();
    m_originalTheme = manager.getActiveTheme();
    m_originalSkin = AestraUI::Skin::current();
    m_pendingTheme = m_originalTheme;
    m_dirty = false;
    showCurrent();
}

void AppearanceSettingsPage::selectTheme(const std::string& themeName) {
    auto& manager = AestraUI::NUIThemeManager::getInstance();
    if (!manager.setActiveTheme(themeName))
        return;
    m_pendingTheme = themeName;
    showCurrent();
    m_dirty = m_pendingTheme != m_originalTheme || AestraUI::Skin::current() != m_originalSkin;
}

void AppearanceSettingsPage::selectSkin(AestraUI::NUISkin skin) {
    AestraUI::NUIThemeManager::getInstance().setSkin(skin);
    showCurrent();
    m_dirty = m_pendingTheme != m_originalTheme || skin != m_originalSkin;
}

void AppearanceSettingsPage::applyChanges() {
    auto& preferences = Preferences::instance();
    preferences.theme = m_pendingTheme;
    preferences.skin = kSurfaces[indexForSkin(AestraUI::Skin::current())].key;
    m_originalSkin = AestraUI::Skin::current();
    preferences.save();
    m_originalTheme = m_pendingTheme;
    m_dirty = false;
}

void AppearanceSettingsPage::cancelChanges() {
    AestraUI::NUIThemeManager::getInstance().setActiveTheme(m_originalTheme);
    AestraUI::NUIThemeManager::getInstance().setSkin(m_originalSkin);
    m_pendingTheme = m_originalTheme;
    showCurrent();
    m_dirty = false;
}

void AppearanceSettingsPage::showCurrent() {
    m_surfaceCards->setChosen(indexForSkin(AestraUI::Skin::current()));
    const auto* now = kitFor(m_pendingTheme);
    const auto& names = families();
    const auto it = std::find(names.begin(), names.end(), now ? now->name : "");
    m_paletteCards->setChosen(it == names.end() ? -1 : static_cast<int>(it - names.begin()));
    m_syncingSelection = true;
    m_shadeDropdown->syncSelectedIndex(now ? now->mode : 0);
    m_syncingSelection = false;
}

void AppearanceSettingsPage::onRender(AestraUI::NUIRenderer& renderer) {
    m_form.paint(renderer);
    // An open dropdown list draws in the root popup overlay pass, above
    // everything and outside this page's clip — no local re-draw needed.
    renderChildren(renderer);
}

void AppearanceSettingsPage::onResize(int width, int height) {
    AestraUI::NUIComponent::onResize(width, height);
    layoutComponents();
}

void AppearanceSettingsPage::layoutComponents() {
    m_form.clear();
    m_form.section("SURFACE");
    m_form.block(m_surfaceCards, 162.0f);
    m_form.section("COLOURS");
    m_form.block(m_paletteCards, 108.0f);
    m_form.row("Shade", m_shadeDropdown);
    m_form.layout(getBounds());
}

} // namespace Aestra

// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "NUIThemeSystem.h"
#include "NUITheme.h"
#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <vector>

namespace AestraUI {

namespace {

void applyJSONThemeOverrides(const NUITheme& source, NUIThemeProperties& target) {
    const auto color = [&](const char* name, NUIColor& value) {
        if (source.hasColorOverride(name))
            value = source.getColor(name, value);
    };

    color("appBackground", target.backgroundPrimary);
    color("workspaceBackground", target.backgroundPrimary);
    color("backgroundPrimary", target.backgroundPrimary);
    color("recessedPanel", target.backgroundSecondary);
    color("backgroundSecondary", target.backgroundSecondary);
    color("elevatedPanel", target.surfaceTertiary);
    color("surfaceTertiary", target.surfaceTertiary);
    color("surfaceRaised", target.surfaceRaised);
    color("background", target.background);
    color("surface", target.surface);
    color("surfaceVariant", target.surfaceVariant);

    color("accent", target.primary);
    color("primary", target.primary);
    color("accentHover", target.primaryHover);
    color("primaryHover", target.primaryHover);
    color("accentPressed", target.primaryPressed);
    color("primaryPressed", target.primaryPressed);
    color("secondary", target.secondary);
    color("accentCyan", target.accentCyan);
    color("accentMagenta", target.accentMagenta);
    color("accentLime", target.accentLime);
    color("accentPrimary", target.accentPrimary);
    color("accentSecondary", target.accentSecondary);

    color("success", target.success);
    color("warning", target.warning);
    color("error", target.error);
    color("info", target.info);
    color("text", target.textPrimary);
    color("textPrimary", target.textPrimary);
    color("textSecondary", target.textSecondary);
    color("textMuted", target.textMuted);
    color("textDisabled", target.textDisabled);
    color("textLink", target.textLink);
    color("textCritical", target.textCritical);
    color("textOnPrimary", target.textOnPrimary);
    color("textOnSecondary", target.textOnSecondary);

    color("border", target.border);
    color("borderSubtle", target.borderSubtle);
    color("borderStrong", target.borderStrong);
    color("borderActive", target.borderActive);
    color("divider", target.divider);
    // Alias precedence (answering the owner's note here): where a file may name a property by two keys, the canonical key (the
    // property's own name) always wins. Each alias is applied BEFORE its canonical key, so a file that supplies both gets the
    // canonical one. It was inconsistent: backgroundPrimary/surfaceTertiary/selected/... did this, but accent, accentHover and
    // accentPressed were applied after primary, primaryHover and primaryPressed, so the alias won. NUIThemeJSONTest pins it.
    color("selection", target.selected);
    color("selected", target.selected);
    color("hover", target.hover);
    color("pressed", target.pressed);
    color("focused", target.focused);
    color("disabled", target.disabled);
    color("focusRing", target.focusRing);
    color("armed", target.armed);
    color("recording", target.recording);
    color("muted", target.muted);
    color("soloed", target.soloed);
    color("bypassed", target.bypassed);
    color("dragTarget", target.dragTarget);
    color("selectedText", target.selectedText);
    color("selectionFill", target.selectionFill);
    color("selectionTint", target.selectionTint);
    color("selectionEdge", target.selectionEdge);
    color("hoverSelected", target.hoverSelected);
    color("accentText", target.accentText);
    color("playhead", target.playhead);

    color("controlBackground", target.buttonBgDefault);
    color("buttonBgDefault", target.buttonBgDefault);
    color("controlHover", target.buttonBgHover);
    color("buttonBgHover", target.buttonBgHover);
    color("controlPressed", target.buttonBgActive);
    color("buttonBgActive", target.buttonBgActive);
    color("buttonTextDefault", target.buttonTextDefault);
    color("buttonTextActive", target.buttonTextActive);
    color("toggleDefault", target.toggleDefault);
    color("toggleHover", target.toggleHover);
    color("toggleActive", target.toggleActive);
    color("inputBackground", target.inputBgDefault);
    color("inputBgDefault", target.inputBgDefault);
    color("inputBgHover", target.inputBgHover);
    color("inputBorderFocus", target.inputBorderFocus);
    color("sliderTrack", target.sliderTrack);
    color("sliderHandle", target.sliderHandle);
    color("sliderHandleHover", target.sliderHandleHover);
    color("sliderHandlePressed", target.sliderHandlePressed);

    color("shadow", target.shadow);
    color("overlay", target.overlay);
    color("backdrop", target.backdrop);
    color("meterSafe", target.meterSafe);
    color("meterWarn", target.meterWarn);
    color("meterCrit", target.meterCrit);
    color("meterBackground", target.meterBackground);
    color("meterActive", target.meterActive);
    color("gridMajor", target.gridMajor);
    color("gridMinor", target.gridMinor);
    color("mixerStripBg", target.mixerStripBg);
    color("mixerMasterBorder", target.mixerMasterBorder);
    // The kit's surface tokens, so a preview can move a whole layer (theme_preview.sh --set timelineBed=#000000).
    color("timelineBed", target.timelineBed);
    color("editorCard", target.editorCard);
    color("editorWell", target.editorWell);
    color("editorControl", target.editorControl);
    color("controlEdge", target.controlEdge);
    color("controlSelected", target.controlSelected);
    color("controlGuide", target.controlGuide);

    const auto hasColor = [&](const char* primaryName, const char* alias = nullptr) {
        return source.hasColorOverride(primaryName) || (alias && source.hasColorOverride(alias));
    };
    if (hasColor("primary", "accent")) {
        if (!hasColor("primaryHover", "accentHover"))
            target.primaryHover = target.primary.lightened(0.10f);
        if (!hasColor("primaryPressed", "accentPressed"))
            target.primaryPressed = target.primary.darkened(0.10f);
        if (!hasColor("accentPrimary")) target.accentPrimary = target.primary;
        if (!hasColor("borderActive")) target.borderActive = target.primary;
        if (!hasColor("focusRing")) target.focusRing = target.primary.withAlpha(0.86f);
        if (!hasColor("selection", "selected")) target.selected = target.primary.withAlpha(0.18f);
        if (!hasColor("dragTarget")) target.dragTarget = target.primary.withAlpha(0.28f);
        if (!hasColor("textLink")) target.textLink = target.primary;
        if (!hasColor("toggleActive")) target.toggleActive = target.primary.withAlpha(0.85f);
        if (!hasColor("inputBorderFocus")) target.inputBorderFocus = target.focusRing;
        if (!hasColor("sliderHandle")) target.sliderHandle = target.primary;
        if (!hasColor("sliderHandleHover")) target.sliderHandleHover = target.primaryHover;
        if (!hasColor("sliderHandlePressed")) target.sliderHandlePressed = target.primaryPressed;
    }
    // The selection family follows whatever the file changed in the colours it is derived from, unless it names the
    // token itself.
    if (hasColor("primary", "accent") || hasColor("selected", "selection") || hasColor("textOnPrimary") ||
        hasColor("secondary") || hasColor("backgroundSecondary") || hasColor("primaryHover", "accentHover")) {
        NUIThemeProperties derived = target;
        NUIThemePresets::deriveSelectionFamily(derived);
        if (!hasColor("selectedText")) target.selectedText = derived.selectedText;
        if (!hasColor("selectionFill")) target.selectionFill = derived.selectionFill;
        if (!hasColor("selectionTint")) target.selectionTint = derived.selectionTint;
        if (!hasColor("selectionEdge")) target.selectionEdge = derived.selectionEdge;
        if (!hasColor("hoverSelected")) target.hoverSelected = derived.hoverSelected;
        if (!hasColor("accentText")) target.accentText = derived.accentText;
        if (!hasColor("playhead")) target.playhead = derived.playhead;
    }
    if (hasColor("warning")) {
        if (!hasColor("muted")) target.muted = target.warning;
        if (!hasColor("meterWarn")) target.meterWarn = target.warning;
    }
    if (hasColor("error")) {
        if (!hasColor("armed")) target.armed = target.error;
        if (!hasColor("meterCrit")) target.meterCrit = target.error;
        if (!hasColor("textCritical")) target.textCritical = target.error;
    }
    if (hasColor("info") && !hasColor("soloed"))
        target.soloed = target.info;
    // Recording follows whatever armed ended up as when the file moves armed (or error) without stating recording;
    // otherwise the base theme's own recording stands.
    if (!hasColor("recording") && (hasColor("armed") || hasColor("error")))
        target.recording = target.armed;

    const auto dimension = [&](const char* name, float& value) {
        if (source.hasDimensionOverride(name))
            value = source.getDimension(name, value);
    };
    dimension("spacingXS", target.spacingXS);
    dimension("spacingS", target.spacingS);
    dimension("spacingM", target.spacingM);
    dimension("spacingL", target.spacingL);
    dimension("spacingXL", target.spacingXL);
    dimension("spacingXXL", target.spacingXXL);
    dimension("borderRadiusSmall", target.radiusS);
    dimension("borderRadius", target.radiusM);
    dimension("borderRadiusLarge", target.radiusL);
    dimension("compactControlHeight", target.layout.compactControlHeight);
    dimension("standardControlHeight", target.layout.standardControlHeight);
    dimension("dialogActionHeight", target.layout.dialogActionHeight);
    dimension("standardRowHeight", target.layout.standardRowHeight);
    dimension("compactMenuRowHeight", target.layout.compactMenuRowHeight);
    dimension("standardMenuRowHeight", target.layout.standardMenuRowHeight);
    dimension("panelHeaderHeight", target.layout.panelHeaderHeight);
    dimension("sectionHeaderHeight", target.layout.sectionHeaderHeight);
    dimension("standardIconSize", target.layout.standardIconSize);
    dimension("minimumHitArea", target.layout.minimumHitArea);
    dimension("dividerWidth", target.layout.dividerWidth);
    dimension("panelPadding", target.layout.panelPadding);
    dimension("dialogPadding", target.layout.dialogPadding);
    dimension("fileBrowserWidth", target.layout.fileBrowserWidth);
    dimension("trackControlsWidth", target.layout.trackControlsWidth);
    dimension("trackHeight", target.layout.trackHeight);
    dimension("transportBarHeight", target.layout.transportBarHeight);
    dimension("titleBarHeight", target.layout.titleBarHeight);
    dimension("viewToggleWidth", target.layout.viewToggleWidth);
    dimension("viewToggleHeight", target.layout.viewToggleHeight);

    const auto fontSize = [&](const char* name, float& value) {
        if (source.hasFontSizeOverride(name))
            value = source.getFontSize(name, value);
    };
    fontSize("micro", target.fontSizeMicro);
    fontSize("xs", target.fontSizeXS);
    fontSize("small", target.fontSizeS);
    fontSize("s", target.fontSizeS);
    fontSize("normal", target.fontSizeM);
    fontSize("m", target.fontSizeM);
    fontSize("large", target.fontSizeL);
    fontSize("l", target.fontSizeL);
    fontSize("xl", target.fontSizeXL);
    fontSize("display-s", target.fontSizeDisplayS);
    fontSize("display-l", target.fontSizeDisplayL);
}

} // namespace

NUIResolvedControlColors resolveControlColors(const NUIThemeProperties& theme,
                                              const NUIControlVisualState& state) {
    NUIResolvedControlColors colors{theme.buttonBgDefault, theme.borderSubtle, theme.buttonTextDefault, 1.0f};

    if (!state.enabled) {
        colors.background = theme.buttonBgDefault.withAlpha(0.55f);
        colors.border = theme.borderSubtle.withAlpha(0.45f);
        colors.text = theme.textDisabled;
    } else if (state.pressed) {
        colors.background = theme.buttonBgActive;
        colors.border = theme.borderActive.withAlpha(0.82f);
        colors.text = theme.buttonTextActive;
    } else if (state.selected) {
        colors.background = theme.selected;
        colors.border = theme.borderActive.withAlpha(0.64f);
        colors.text = theme.selected.a >= 0.9f ? theme.textOnPrimary : theme.buttonTextActive; // solid selection: ink on the lit fill
    } else if (state.hovered) {
        colors.background = theme.buttonBgHover;
        colors.border = theme.borderStrong;
        colors.text = theme.buttonTextDefault;
    }

    if (state.enabled && state.focused) {
        colors.border = theme.focusRing;
        colors.borderWidth = 1.5f;
    }
    return colors;
}

// NUIThemeManager Implementation
NUIThemeManager& NUIThemeManager::getInstance() {
    static NUIThemeManager instance;
    return instance;
}

NUIThemeManager::NUIThemeManager() 
    : currentVariant_(NUIThemeVariant::Dark)
    , activeTheme_("Aestra-dark")
    , isTransitioning_(false) {
    initializeDefaultThemes();
}

void NUIThemeManager::initializeDefaultThemes() {
    // The fifteen Aestra Kit variants (FD-79; Ink added 21 Nov 2026). Ink is the default: the older names are kept as
    // aliases so saved preferences still load: "Aestra-dark" is Ink dark, "Aestra-light" Ink light,
    // "high-contrast-dark" Ink high contrast. Ember stays in the menu under its own keys.
    for (const auto& kit : NUIThemePresets::kitThemes())
        themes_[kit.key] = NUIThemePresets::createKitTheme(kit.key);
    themes_["Aestra-dark"] = themes_["ink-dark"];
    themes_["aestra-dark"] = themes_["ink-dark"];  // Alias for lowercase preference key
    themes_["Aestra-light"] = themes_["ink-light"];
    
    // Material Themes
    themes_["material-light"] = NUIThemePresets::createMaterialLight();
    themes_["material-dark"] = NUIThemePresets::createMaterialDark();
    
    // Fluent Themes
    themes_["fluent-light"] = NUIThemePresets::createFluentLight();
    themes_["fluent-dark"] = NUIThemePresets::createFluentDark();
    
    // Cupertino Themes
    themes_["cupertino-light"] = NUIThemePresets::createCupertinoLight();
    themes_["cupertino-dark"] = NUIThemePresets::createCupertinoDark();
    
    // High Contrast Themes
    themes_["high-contrast-light"] = NUIThemePresets::createHighContrastLight();
    themes_["high-contrast-dark"] = themes_["ink-hc"];
}

void NUIThemeManager::setThemeVariant(NUIThemeVariant variant) {
    currentVariant_ = variant;
    updateSystemTheme();
}

void NUIThemeManager::setCustomTheme(const std::string& name, const NUIThemeProperties& properties) {
    themes_[name] = properties;
    if (activeTheme_ == name)
        notifyThemeChanged();
}

bool NUIThemeManager::loadThemeFromFile(const std::string& name, const std::string& filepath,
                                        const std::string& baseTheme) {
    const auto base = themes_.find(baseTheme);
    if (name.empty() || base == themes_.end())
        return false;

    auto loaded = NUITheme::loadFromFile(filepath);
    if (!loaded || !loaded->loadedSuccessfully())
        return false;

    NUIThemeProperties properties = base->second;
    applyJSONThemeOverrides(*loaded, properties);
    setCustomTheme(name, properties);
    return true;
}

bool NUIThemeManager::setActiveTheme(const std::string& name) {
    if (!hasTheme(name))
        return false;
    if (activeTheme_ == name)
        return true;

    activeTheme_ = name;
    notifyThemeChanged();
    return true;
}

bool NUIThemeManager::hasTheme(const std::string& name) const {
    return themes_.find(name) != themes_.end();
}

const NUIThemeProperties& NUIThemeManager::getCurrentTheme() const {
    if (skinnedActive_) return skinned_;
    auto it = themes_.find(activeTheme_);
    if (it != themes_.end()) {
        return it->second;
    }
    return themes_.at("Aestra-dark");
}

void NUIThemeManager::switchTheme(const std::string& name, float durationMs) {
    (void)durationMs;
    // A partial interpolated theme is visually and semantically unsafe. Theme
    // activation stays atomic until every semantic property has a defined
    // transition rule.
    setActiveTheme(name);
}

void NUIThemeManager::switchThemeVariant(NUIThemeVariant variant, float durationMs) {
    std::string targetTheme;
    switch (variant) {
        case NUIThemeVariant::Light:
            targetTheme = "Aestra-light";
            break;
        case NUIThemeVariant::Dark:
            targetTheme = "Aestra-dark";
            break;
        case NUIThemeVariant::Auto:
            // TODO: Detect system preference
            targetTheme = "Aestra-dark";
            break;
    }
    
    switchTheme(targetTheme, durationMs);
}

void NUIThemeManager::setOnThemeChanged(std::function<void(const NUIThemeProperties&)> callback) {
    onThemeChanged_ = callback;
}

NUIThemeManager::ThemeSubscriptionId NUIThemeManager::subscribeToThemeChanges(
    std::function<void(const NUIThemeProperties&)> callback) {
    if (!callback)
        return 0;
    const ThemeSubscriptionId id = nextSubscriptionId_++;
    themeSubscribers_.emplace(id, std::move(callback));
    return id;
}

void NUIThemeManager::unsubscribeFromThemeChanges(ThemeSubscriptionId subscriptionId) {
    if (subscriptionId != 0)
        themeSubscribers_.erase(subscriptionId);
}

void NUIThemeManager::notifyThemeChanged() {
    refreshSkin();
    ++themeGeneration_; // before any subscriber runs, so they see the new generation
    const auto& theme = getCurrentTheme();
    if (onThemeChanged_)
        onThemeChanged_(theme);

    // Listeners may unsubscribe while handling a change. Copying callbacks is
    // bounded, user-driven UI work and keeps notification lifetime-safe.
    std::vector<std::function<void(const NUIThemeProperties&)>> callbacks;
    callbacks.reserve(themeSubscribers_.size());
    for (const auto& [id, callback] : themeSubscribers_) {
        (void)id;
        callbacks.push_back(callback);
    }
    for (const auto& callback : callbacks)
        callback(theme);
}

NUIColor NUIThemeManager::getColor(const std::string& colorName) const {
    const auto& theme = getCurrentTheme();
    
    // Core Structure
    if (colorName == "backgroundPrimary" || colorName == "appBackground" || colorName == "workspaceBackground")
        return theme.backgroundPrimary;
    if (colorName == "backgroundSecondary" || colorName == "recessedPanel") return theme.backgroundSecondary;
    if (colorName == "backgroundTertiary" || colorName == "surfaceTertiary" || colorName == "elevatedPanel")
        return theme.surfaceTertiary;
    if (colorName == "surfaceRaised" || colorName == "surfaceSecondary") return theme.surfaceRaised;
    
    // Legacy compatibility
    if (colorName == "background") return theme.background;
    if (colorName == "surface") return theme.surface;
    if (colorName == "surfaceVariant") return theme.surfaceVariant;
    
    // Accent & Branding
    if (colorName == "primary") return theme.primary;
    if (colorName == "primaryHover") return theme.primaryHover;
    if (colorName == "primaryPressed") return theme.primaryPressed;
    if (colorName == "accent") return theme.primary;
    if (colorName == "secondary") return theme.secondary;
    
    // Functional Colors
    if (colorName == "success") return theme.success;
    if (colorName == "warning") return theme.warning;
    if (colorName == "error") return theme.error;
    if (colorName == "info") return theme.info;
    
    // Liminal Dark v2.0 Accent Colors
    if (colorName == "accentCyan") return theme.accentCyan;
    if (colorName == "accentMagenta") return theme.accentMagenta;
    if (colorName == "accentLime") return theme.accentLime;
    if (colorName == "accentAmber") return theme.warning;
    if (colorName == "accentPrimary") return theme.accentPrimary;
    if (colorName == "accentSecondary") return theme.accentSecondary;
    
    // Text
    if (colorName == "text") return theme.textPrimary;
    if (colorName == "textPrimary") return theme.textPrimary;
    if (colorName == "textSecondary") return theme.textSecondary;
    if (colorName == "textMuted" || colorName == "textTertiary") return theme.textMuted;
    if (colorName == "textDisabled") return theme.textDisabled;
    if (colorName == "textInfo") return theme.info;
    if (colorName == "textOnAccent" || colorName == "textOnPrimary") return theme.textOnPrimary;
    if (colorName == "textOnSecondary") return theme.textOnSecondary;
    if (colorName == "textLink") return theme.textLink;
    if (colorName == "textCritical") return theme.textCritical;
    
    // Borders
    if (colorName == "border") return theme.border;
    if (colorName == "borderSubtle" || colorName == "borderSecondary") return theme.borderSubtle;
    if (colorName == "borderStrong" || colorName == "borderPrimary") return theme.borderStrong;
    if (colorName == "borderActive") return theme.borderActive;
    if (colorName == "divider") return theme.divider;
    if (colorName == "separator") return theme.divider; // Alias

    // Window & Panel (Settings Dialog)
    if (colorName == "window.background") return theme.backgroundPrimary;
    if (colorName == "window.border") return theme.borderSubtle;
    if (colorName == "panel.background") return theme.backgroundSecondary;
    if (colorName == "list.hover") return theme.hover;
    if (colorName == "textSelect") return theme.textPrimary;
    
    // Generic interaction states
    if (colorName == "hover") return theme.hover;
    if (colorName == "pressed") return theme.pressed;
    if (colorName == "focused") return theme.focused;
    if (colorName == "focusRing") return theme.focusRing;
    if (colorName == "dragTarget") return theme.dragTarget;

    // Domain and control states
    if (colorName == "armed") return theme.armed;
    if (colorName == "recording") return theme.recording;
    if (colorName == "muted") return theme.muted;
    if (colorName == "soloed") return theme.soloed;
    if (colorName == "bypassed") return theme.bypassed;
    
    // Dropdown theme tokens
    if (colorName == "dropdown.background") return theme.surfaceTertiary.withAlpha(0.97f);
    if (colorName == "dropdown.border") return theme.borderSubtle.withAlpha(0.95f);
    if (colorName == "dropdown.hover") return theme.primary.withAlpha(0.18f);
    if (colorName == "dropdown.focus") return theme.primary.withAlpha(0.8f);
    if (colorName == "dropdown.text") return theme.textPrimary;
    if (colorName == "dropdown.arrow") return theme.textSecondary;
    
    // Dropdown list container
    if (colorName == "dropdown.list.background") return theme.surfaceTertiary.withAlpha(0.99f);
    if (colorName == "dropdown.list.border") return theme.borderSubtle.withAlpha(0.98f);
    if (colorName == "dropdown.item.divider") return theme.divider.withAlpha(0.85f);
    
    // Dropdown items - normal text by default, purple only for selected
    if (colorName == "dropdown.item.background") return NUIColor(0, 0, 0, 0); // Transparent by default
    if (colorName == "dropdown.item.text") return theme.textPrimary; // Normal text color by default
    if (colorName == "dropdown.item.hover") return theme.primary.withAlpha(0.20f); // Purple strip on hover
    if (colorName == "dropdown.item.hoverText") return theme.textPrimary; // Normal text on hover
    if (colorName == "dropdown.item.selectedText") return theme.primary; // Purple text for selected only
    if (colorName == "dropdown.item.disabled") return theme.textDisabled;
    
    if (colorName == "selected" || colorName == "selection") return theme.selected;
    
    // Interactive Elements
    if (colorName == "buttonBgDefault" || colorName == "controlBackground") return theme.buttonBgDefault;
    if (colorName == "buttonBgHover" || colorName == "controlHover") return theme.buttonBgHover;
    if (colorName == "buttonBgActive" || colorName == "controlPressed") return theme.buttonBgActive;
    if (colorName == "buttonTextDefault") return theme.buttonTextDefault;
    if (colorName == "buttonTextActive") return theme.buttonTextActive;
    if (colorName == "controlDisabled") return theme.disabled;
    
    if (colorName == "toggleDefault") return theme.toggleDefault;
    if (colorName == "toggleHover") return theme.toggleHover;
    if (colorName == "toggleActive") return theme.toggleActive;
    
    if (colorName == "inputBgDefault" || colorName == "inputBackground") return theme.inputBgDefault;
    if (colorName == "inputBgHover") return theme.inputBgHover;
    if (colorName == "inputBorderFocus") return theme.inputBorderFocus;
    
    if (colorName == "sliderTrack") return theme.sliderTrack;
    if (colorName == "sliderHandle") return theme.sliderHandle;
    if (colorName == "sliderHandleHover") return theme.sliderHandleHover;
    if (colorName == "sliderHandlePressed") return theme.sliderHandlePressed;
    
    if (colorName == "highlightGlow") return theme.highlightGlow;
    if (colorName == "shadow") return theme.shadow;
    if (colorName == "overlay") return theme.overlay;
    if (colorName == "backdrop") return theme.backdrop;
    
    // Meter tokens
    if (colorName == "meterSafe") return theme.meterSafe;
    if (colorName == "meterWarn") return theme.meterWarn;
    if (colorName == "meterCrit") return theme.meterCrit;
    if (colorName == "meterBackground") return theme.meterBackground;
    if (colorName == "meterActive") return theme.meterActive;
    
    // Glass Aesthetic tokens
    if (colorName == "glassHover") return theme.glassHover;
    if (colorName == "glassBorder") return theme.glassBorder;
    if (colorName == "glassActive") return theme.glassActive;
    
    // Mixer tokens
    if (colorName == "mixerStripBg") return theme.mixerStripBg;
    if (colorName == "mixerMasterBorder") return theme.mixerMasterBorder;
    
    // === Arsenal / Step Sequencer Tokens ===
    // Timeline work bed + track chrome: derived per theme polarity. Dark
    // themes keep the owner-directed pure-black grid and near-black chrome;
    // light themes get a recessed light bed and clean white chrome instead.
    // Timeline bed and track chrome. The bed is pure black on every dark theme by owner direction; each theme
    // states it (kit themes) or has it derived from its polarity (finishDerivedTokens).
    if (colorName == "timelineBed") return theme.timelineBed;
    if (colorName == "trackChrome") return theme.mode == 1 ? theme.backgroundSecondary : theme.backgroundPrimary;
    // Plugin-editor internals: cards, display wells and control fills.
    if (colorName == "editorCard") return theme.editorCard;
    if (colorName == "editorWell") return theme.editorWell;
    if (colorName == "editorControl") return theme.editorControl;
    // controlEdge is a legacy outline colour (Design Spec rule 3): high contrast only, never a control at rest.
    if (colorName == "controlEdge") return theme.controlEdge;
    if (colorName == "controlSelected") return theme.controlSelected;
    if (colorName == "controlGuide") return theme.controlGuide;
    // Selection family: opaque, semantic. See NUIThemeProperties.
    if (colorName == "selectedText") return theme.selectedText;
    if (colorName == "selectionFill") return theme.selectionFill;
    if (colorName == "selectionTint") return theme.selectionTint;
    if (colorName == "selectionEdge") return theme.selectionEdge;
    if (colorName == "hoverSelected") return theme.hoverSelected;
    if (colorName == "accentText") return theme.accentText;
    if (colorName == "playhead") return theme.playhead;
    if (colorName == "textOnStatus") return theme.textOnStatus;
    // Depth and glass (Design Spec rules 1 and 6).
    if (colorName == "neuHi") return theme.neuHi;
    if (colorName == "neuLo") return theme.neuLo;
    if (colorName == "neuEdge") return theme.neuEdge;
    if (colorName == "glassHi") return theme.glassHi;
    if (colorName == "glassEdge") return theme.glassEdge;
    if (colorName == "glassShade") return theme.glassShade;

    // Step Grid Colors
    if (colorName == "stepActive") return theme.primary;                            // Active step (on)
    if (colorName == "stepInactive") return theme.surfaceRaised;                      // Inactive step (off)
    if (colorName == "stepHover") return theme.hover;                                 // Step hover state
    if (colorName == "stepTriggerGlow") return theme.primary.withAlpha(0.6f);         // Glow on pad hit
    if (colorName == "stepBeatMarker") return theme.borderSubtle.lightened(0.1f);     // Beat 1/4 markers
    if (colorName == "stepBarMarker") return theme.borderActive;                       // Bar markers
    
    // Arsenal Panel Colors
    if (colorName == "arsenalBackground") return theme.backgroundSecondary;            // Arsenal panel bg
    if (colorName == "arsenalRowEven") return theme.surfaceRaised;                     // Even row
    if (colorName == "arsenalRowOdd") return theme.surfaceRaised.darkened(0.02f);      // Odd row (subtle zebra)
    if (colorName == "arsenalAccent") return theme.accentCyan;                         // Accent for highlights
    
    // Grid Tokens (for TrackManagerUI/TrackUIComponent)
    if (colorName == "gridMajor") return theme.gridMajor;
    if (colorName == "gridMinor") return theme.gridMinor;
    if (colorName == "gridBar") return theme.gridMajor;
    if (colorName == "gridBeat") return theme.gridMinor;
    if (colorName == "gridSubdivision") return theme.gridMinor.withAlpha(theme.gridMinor.a * 0.58f);
    
    // Waveform Preview Tokens
    if (colorName == "waveformFill") return theme.accentCyan.withAlpha(0.7f);          // Waveform fill color
    if (colorName == "waveformLine") return theme.accentCyan;                          // Waveform outline
    if (colorName == "waveformBackground") return theme.backgroundPrimary;             // Preview background

    // Red Accent (for Record, Arm states)
    if (colorName == "accentRed") return theme.error;
    
    return theme.primary; // Default fallback
}

float NUIThemeManager::getSpacing(const std::string& spacingName) const {
    const auto& theme = getCurrentTheme();
    
    // The kit's own names, plus the short ones the legacy scale never had (xxs).
    static const std::unordered_map<std::string, int> kitSteps = {
        {"space-xxs", NUIKitMetrics::XXS}, {"space-xs", NUIKitMetrics::XS}, {"space-s", NUIKitMetrics::S},
        {"space-m", NUIKitMetrics::M},     {"space-l", NUIKitMetrics::L},   {"space-xl", NUIKitMetrics::XL},
        {"space-xxl", NUIKitMetrics::XXL}, {"xxs", NUIKitMetrics::XXS}};
    if (const auto it = kitSteps.find(spacingName); it != kitSteps.end())
        return theme.kitSpacing[static_cast<size_t>(it->second)];

    if (spacingName == "xs") return theme.spacingXS;
    if (spacingName == "s") return theme.spacingS;
    if (spacingName == "m") return theme.spacingM;
    if (spacingName == "l") return theme.spacingL;
    if (spacingName == "xl") return theme.spacingXL;
    if (spacingName == "xxl") return theme.spacingXXL;
    
    return theme.spacingM; // Default fallback
}

float NUIThemeManager::getRadius(const std::string& radiusName) const {
    const auto& theme = getCurrentTheme();
    
    if (radiusName == "xs") return theme.radiusXS;
    if (radiusName == "s") return theme.radiusS;
    if (radiusName == "m") return theme.radiusM;
    if (radiusName == "l") return theme.radiusL;
    if (radiusName == "xl") return theme.radiusXL;
    if (radiusName == "xxl") return theme.radiusXXL;
    
    return theme.radiusM; // Default fallback
}

float NUIThemeManager::getFontSize(const std::string& fontSizeName) const {
    const auto& theme = getCurrentTheme();
    
    if (fontSizeName == "micro") return theme.fontSizeMicro;
    if (fontSizeName == "xs") return theme.fontSizeXS;
    if (fontSizeName == "s") return theme.fontSizeS;
    if (fontSizeName == "m") return theme.fontSizeM;
    if (fontSizeName == "l") return theme.fontSizeL;
    if (fontSizeName == "xl") return theme.fontSizeXL;
    if (fontSizeName == "display-s") return theme.fontSizeDisplayS;
    if (fontSizeName == "display-l") return theme.fontSizeDisplayL;
    if (fontSizeName == "xxl") return theme.fontSizeXXL;
    if (fontSizeName == "h1") return theme.fontSizeH1;
    if (fontSizeName == "h2") return theme.fontSizeH2;
    if (fontSizeName == "h3") return theme.fontSizeH3;

    return theme.fontSizeM; // Default fallback
}

NUIThemeProperties::Shadow NUIThemeManager::getShadow(const std::string& shadowName) const {
    const auto& theme = getCurrentTheme();

    if (shadowName == "xs") return theme.shadowXS;
    if (shadowName == "s") return theme.shadowS;
    if (shadowName == "m") return theme.shadowM;
    if (shadowName == "l") return theme.shadowL;
    if (shadowName == "xl") return theme.shadowXL;

    return theme.shadowM; // Default fallback
}

float NUIThemeManager::getLayoutDimension(const std::string& dimensionName) const {
    const auto& theme = getCurrentTheme();
    const auto& layout = theme.layout;

    // Panel dimensions
    if (dimensionName == "fileBrowserWidth") return layout.fileBrowserWidth;
    if (dimensionName == "trackControlsWidth") return layout.trackControlsWidth;
    if (dimensionName == "timelineAreaWidth") return layout.timelineAreaWidth;

    // Track dimensions
    if (dimensionName == "trackHeight") return layout.trackHeight;
    if (dimensionName == "trackSpacing") return layout.trackSpacing;
    if (dimensionName == "trackLabelHeight") return layout.trackLabelHeight;

    // Transport bar dimensions
    if (dimensionName == "transportBarHeight") return layout.transportBarHeight;
    if (dimensionName == "transportButtonSize") return layout.transportButtonSize;
    if (dimensionName == "transportButtonSpacing") return layout.transportButtonSpacing;

    // Application chrome dimensions
    if (dimensionName == "titleBarHeight") return layout.titleBarHeight;
    if (dimensionName == "viewToggleWidth") return layout.viewToggleWidth;
    if (dimensionName == "viewToggleHeight") return layout.viewToggleHeight;

    // Control dimensions
    if (dimensionName == "controlButtonWidth") return layout.controlButtonWidth;
    if (dimensionName == "controlButtonHeight") return layout.controlButtonHeight;
    if (dimensionName == "controlButtonSpacing") return layout.controlButtonSpacing;
    if (dimensionName == "controlButtonStartX") return layout.controlButtonStartX;

    // Grid and timeline
    if (dimensionName == "gridLineSpacing") return layout.gridLineSpacing;
    if (dimensionName == "timelineHeight") return layout.timelineHeight;

    // Margins and padding
    if (dimensionName == "panelMargin") return layout.panelMargin;
    if (dimensionName == "componentPadding") return layout.componentPadding;
    if (dimensionName == "buttonPadding") return layout.buttonPadding;
    if (dimensionName == "compactControlHeight") return layout.compactControlHeight;
    if (dimensionName == "standardControlHeight") return layout.standardControlHeight;
    if (dimensionName == "dialogActionHeight") return layout.dialogActionHeight;
    if (dimensionName == "standardRowHeight") return layout.standardRowHeight;
    if (dimensionName == "compactMenuRowHeight") return layout.compactMenuRowHeight;
    if (dimensionName == "standardMenuRowHeight") return layout.standardMenuRowHeight;
    if (dimensionName == "panelHeaderHeight") return layout.panelHeaderHeight;
    if (dimensionName == "sectionHeaderHeight") return layout.sectionHeaderHeight;
    if (dimensionName == "standardIconSize") return layout.standardIconSize;
    if (dimensionName == "minimumHitArea") return layout.minimumHitArea;
    if (dimensionName == "dividerWidth") return layout.dividerWidth;
    if (dimensionName == "panelPadding") return layout.panelPadding;
    if (dimensionName == "dialogPadding") return layout.dialogPadding;

    // Window dimensions
    if (dimensionName == "minWindowWidth") return layout.minWindowWidth;
    if (dimensionName == "minWindowHeight") return layout.minWindowHeight;
    if (dimensionName == "defaultWindowWidth") return layout.defaultWindowWidth;
    if (dimensionName == "defaultWindowHeight") return layout.defaultWindowHeight;

    return 0.0f; // Default fallback
}

const NUIThemeProperties::LayoutDimensions& NUIThemeManager::getLayoutDimensions() const {
    return getCurrentTheme().layout;
}

float NUIThemeManager::getComponentDimension(const std::string& componentName, const std::string& dimensionName) const {
    const auto& theme = getCurrentTheme();

    // File Browser dimensions
    if (componentName == "fileBrowser") {
        if (dimensionName == "itemHeight") return 36.0f; // Slightly taller rows for larger text
        if (dimensionName == "iconSize") return 24.0f;
        if (dimensionName == "indentSize") return 16.0f;
        if (dimensionName == "hoverOpacity") return 0.1f;
        if (dimensionName == "scrollbarWidth") return 8.0f;
        if (dimensionName == "headerHeight") return 60.0f;
    }

    // Track Controls dimensions
    if (componentName == "trackControls") {
        if (dimensionName == "muteButtonSize") return 25.0f; // Width
        if (dimensionName == "soloButtonSize") return 25.0f; // Width
        if (dimensionName == "recordButtonSize") return 25.0f; // Width
        if (dimensionName == "buttonSpacing") return 5.0f;
        if (dimensionName == "buttonStartX") return 100.0f;
    }

    // Transport Bar dimensions
    if (componentName == "transportBar") {
        if (dimensionName == "playButtonSize") return 40.0f;
        if (dimensionName == "stopButtonSize") return 40.0f;
        if (dimensionName == "recordButtonSize") return 40.0f;
        if (dimensionName == "buttonSpacing") return 8.0f;
        if (dimensionName == "labelHeight") return 30.0f;
    }

    return 0.0f; // Default fallback
}

NUIColor NUIThemeManager::getContrastColor(const NUIColor& backgroundColor) const {
    return backgroundColor.textColor();
}

NUIColor NUIThemeManager::getHoverColor(const NUIColor& baseColor) const {
    return baseColor.withLightness(std::min(1.0f, baseColor.toHSL().l + 0.1f));
}

NUIColor NUIThemeManager::getPressedColor(const NUIColor& baseColor) const {
    return baseColor.withLightness(std::max(0.0f, baseColor.toHSL().l - 0.1f));
}

NUIColor NUIThemeManager::getDisabledColor(const NUIColor& baseColor) const {
    return baseColor.withAlpha(0.38f);
}

std::shared_ptr<NUIAnimation> NUIThemeManager::createColorTransition(
    const NUIColor& from, const NUIColor& to, float durationMs) const {
    
    if (durationMs < 0.0f) {
        durationMs = getCurrentTheme().durationNormal;
    }
    
    auto animation = std::make_shared<NUIAnimation>();
    animation->setDuration(durationMs);
    animation->setEasing(getCurrentTheme().easingStandard);
    animation->setStartValue(0.0f);
    animation->setEndValue(1.0f);
    
    return animation;
}

void NUIThemeManager::updateSystemTheme() {
    // TODO: Implement system theme detection
    // For now, just switch to appropriate theme
    if (currentVariant_ == NUIThemeVariant::Light) {
        setActiveTheme("Aestra-light");
    } else {
        setActiveTheme("Aestra-dark");
    }
}

// NUIThemedComponent Implementation
NUIThemedComponent::~NUIThemedComponent() {
    unregisterFromThemeUpdates();
}

void NUIThemedComponent::registerForThemeUpdates() {
    if (!isThemeRegistered_) {
        themeSubscriptionId_ = NUIThemeManager::getInstance().subscribeToThemeChanges(
            [this](const NUIThemeProperties& theme) {
                applyTheme(theme);
                onThemeChanged(theme);
            });
        isThemeRegistered_ = true;
    }
}

void NUIThemedComponent::unregisterFromThemeUpdates() {
    if (isThemeRegistered_) {
        NUIThemeManager::getInstance().unsubscribeFromThemeChanges(themeSubscriptionId_);
        themeSubscriptionId_ = 0;
        isThemeRegistered_ = false;
    }
}

NUIColor NUIThemedComponent::getThemeColor(const std::string& colorName) const {
    return NUIThemeManager::getInstance().getColor(colorName);
}

float NUIThemedComponent::getThemeSpacing(const std::string& spacingName) const {
    return NUIThemeManager::getInstance().getSpacing(spacingName);
}

float NUIThemedComponent::getThemeRadius(const std::string& radiusName) const {
    return NUIThemeManager::getInstance().getRadius(radiusName);
}

float NUIThemedComponent::getThemeFontSize(const std::string& fontSizeName) const {
    return NUIThemeManager::getInstance().getFontSize(fontSizeName);
}

float NUIThemedComponent::getThemeLayoutDimension(const std::string& dimensionName) const {
    return NUIThemeManager::getInstance().getLayoutDimension(dimensionName);
}

float NUIThemedComponent::getThemeComponentDimension(const std::string& componentName, const std::string& dimensionName) const {
    return NUIThemeManager::getInstance().getComponentDimension(componentName, dimensionName);
}

// NUIThemePresets Implementation
static NUIThemeProperties legacyAestraDark() {
    NUIThemeProperties theme;

    // ========================================================================
    // Aestra Design System — Color Palette v1
    // ========================================================================

    // --- Surface Hierarchy ---
    // Neutrals carry a slight blue-violet bias toward the brand accent, so the
    // greys read as chosen rather than inherited. The ladder is even in
    // contrast steps (~1.05, 1.08, 1.09) so raised surfaces separate without
    // needing borders to do it.
    theme.backgroundPrimary   = NUIColor::fromHex(0x0c0b0a);  // Deepest — timeline bed (Ember: warm black)
    theme.backgroundSecondary = NUIColor::fromHex(0x141210);  // Panels
    theme.surfaceTertiary     = NUIColor::fromHex(0x1c1a17);  // Controls
    theme.surfaceRaised       = NUIColor::fromHex(0x25221f);  // Raised / hovered

    // Legacy aliases
    theme.background    = theme.backgroundPrimary;
    theme.surface       = theme.backgroundSecondary;
    theme.surfaceVariant = theme.surfaceTertiary;

    // --- Accent & Branding ---
    theme.primary          = NUIColor::fromHex(0x7c3aed);
    theme.primaryHover     = NUIColor::fromHex(0x9257ff);
    theme.primaryPressed   = NUIColor::fromHex(0x6d28d9);
    theme.primaryVariant   = theme.primaryPressed;

    theme.secondary        = NUIColor::fromHex(0xa88dfb);  // violet readable as text on warm black
    theme.secondaryVariant = theme.primary;

    // accentCyan was fully saturated (S=100) — the hottest thing on screen and
    // unrelated to anything else in the palette. accentMagenta was byte-identical
    // to `error`, so any widget using it as a neutral accent was painting in the
    // danger colour; the master meter's right channel did exactly that.
    theme.accentCyan       = NUIColor::fromHex(0x3fd6ad);  // meters: full-chroma teal
    theme.accentMagenta    = NUIColor::fromHex(0xc86cd0);  // actually magenta now
    theme.accentLime       = NUIColor::fromHex(0x5cc98a);
    theme.accentPrimary    = theme.primary;
    theme.accentSecondary  = theme.secondary;

    // --- Functional Colors ---
    // State colours keep their conventional hues, with saturation brought into
    // the same range as the rest of the palette. `error` stays the hottest
    // value in the theme on purpose — it is the one colour that must outrank
    // everything else when it appears.
    theme.success = NUIColor::fromHex(0x5cc98a);
    theme.warning = NUIColor::fromHex(0xf3a93b);
    theme.error   = NUIColor::fromHex(0xff6b4f);
    theme.info    = theme.secondary;

    // --- Text ---
    // SEMANTIC TEXT TIERS ARE COLOURS, NOT ALPHA.
    //
    // These were white at 0.90/0.50/0.38/0.25 — same RGB, different alpha.
    // NUIColor::withAlpha replaces alpha, it does not multiply it, so a call
    // site that reasonably writes textSecondary.withAlpha(0.72) does not land
    // at some intermediate value between 0.50 and 0.72 — it lands at exactly
    // 0.72, identical to what textPrimary.withAlpha(0.72) would produce. Since
    // every tier shared the same RGB, a shared call-site alpha erased the tier
    // distinction outright rather than merely weakening it. Encoding as alpha
    // is also theme-dependent — the same alpha reads as one weight on a dark
    // ground and another on a light one, so no single tier definition could
    // serve both.
    //
    // As opaque values the tier means the same thing wherever it is drawn, and
    // alpha goes back to meaning transparency. Each is chosen for a measured
    // contrast against backgroundPrimary, not picked by eye:
    theme.textPrimary   = NUIColor::fromHex(0xeee9e1);  // 15.5:1  — titles, values, names
    theme.textSecondary = NUIColor::fromHex(0xaca397);  //  7.5:1  — labels, supporting copy
    theme.textMuted     = NUIColor::fromHex(0x857d72);  //  4.6:1  — metadata, at the WCAG floor
    theme.textDisabled  = NUIColor::fromHex(0x57514a);  //  2.4:1  — deliberately below it
    theme.textLink      = theme.secondary;  // violet — the brand accent, not cyan
    theme.textCritical  = theme.error;
    theme.textOnPrimary = NUIColor::white();
    theme.textOnSecondary = NUIColor::white();
    theme.onBackground = theme.textPrimary;
    theme.onSurface = theme.textPrimary;
    theme.onPrimary = theme.textOnPrimary;
    theme.onSecondary = theme.textOnSecondary;
    theme.onError = NUIColor::white();
    theme.onWarning = NUIColor::fromHex(0x12100e);
    theme.onSuccess = NUIColor::fromHex(0x12100e);
    theme.onInfo = NUIColor::fromHex(0x12100e);

    // --- Borders & Dividers ---
    theme.borderSubtle   = NUIColor::fromHex(0x2e2a26, 0.90f);  // Brighter for visible row dividers
    theme.borderStrong   = NUIColor::fromHex(0x3d3833, 0.95f);
    theme.border         = NUIColor::fromHex(0x2e2a26);          // Structural separator edge
    theme.borderActive   = theme.primary;
    theme.divider        = NUIColor::fromHex(0x27231f, 0.95f);
    theme.outline        = NUIColor::fromHex(0x36312c);
    theme.outlineVariant = NUIColor::fromHex(0x27231f, 0.80f);

    // --- Glass Aesthetic ---
    theme.glassHover  = NUIColor::white().withAlpha(0.040f);
    theme.glassBorder = NUIColor::white().withAlpha(0.105f);  // Brighter glass edge
    theme.glassActive = theme.primary.withAlpha(0.16f);

    // --- Buttons (backlit key gradient feel) ---
    theme.buttonBgDefault  = NUIColor::fromHex(0x141210);
    theme.buttonBgHover    = NUIColor::fromHex(0x1a1815);
    theme.buttonBgActive   = NUIColor::fromHex(0x7c5cbf, 0.30f);
    theme.buttonTextDefault = theme.textPrimary;
    theme.buttonTextActive  = theme.textPrimary;

    // --- Toggle ---
    theme.toggleDefault = NUIColor::fromHex(0x141210);
    theme.toggleHover   = NUIColor::fromHex(0x1a1815);
    theme.toggleActive  = theme.primary.withAlpha(0.85f);

    // --- Sliders ---
    theme.sliderTrack         = NUIColor::fromHex(0x26221e);
    theme.sliderHandle        = theme.primary;
    theme.sliderHandleHover   = theme.primaryHover;
    theme.sliderHandlePressed = theme.primaryPressed;
    theme.inputBgDefault      = theme.backgroundSecondary;
    theme.inputBgHover        = theme.surfaceTertiary;
    theme.inputBorderFocus    = theme.primary;

    // --- Interactive States ---
    theme.hover    = NUIColor::white().withAlpha(0.060f);
    theme.pressed  = NUIColor::white().withAlpha(0.095f);
    theme.focused  = theme.primary.withAlpha(0.22f);
    theme.selected = theme.primary.withAlpha(0.18f);
    theme.disabled = NUIColor(0.5f, 0.5f, 0.5f, 0.38f);
    theme.focusRing = theme.primary.withAlpha(0.86f);
    theme.armed = theme.error;
    theme.recording = theme.armed;
    theme.muted = theme.warning;
    theme.soloed = theme.info;
    theme.bypassed = theme.textDisabled;
    theme.dragTarget = theme.primary.withAlpha(0.28f);

    // --- Glow ---
    theme.highlightGlow = theme.primary.withAlpha(0.20f);

    // --- Meters (semantic audio palette) ---
    theme.meterSafe = theme.accentCyan;
    theme.meterWarn = theme.warning;
    theme.meterCrit = theme.error;
    theme.meterBackground = NUIColor::fromHex(0x090807, 0.92f);
    theme.meterActive = theme.meterSafe;
    theme.gridMajor = NUIColor::white().withAlpha(0.10f);
    theme.gridMinor = NUIColor::white().withAlpha(0.06f);

    // Floating surfaces and modal scrims. These must be initialized explicitly:
    // NUIColor's default is opaque black, which would hide the app under a modal.
    theme.shadow = NUIColor::black().withAlpha(0.42f);
    theme.overlay = NUIColor::black().withAlpha(0.55f);
    theme.backdrop = NUIColor::black().withAlpha(0.35f);

    // --- Shadows (minimal, ambient only for floating modals) ---
    theme.shadowXS = NUIThemeProperties::Shadow(0, 1, 2,  0, NUIColor::black(), 0.10f);
    theme.shadowS  = NUIThemeProperties::Shadow(0, 2, 4,  0, NUIColor::black(), 0.15f);
    theme.shadowM  = NUIThemeProperties::Shadow(0, 4, 8,  0, NUIColor::black(), 0.20f);
    theme.shadowL  = NUIThemeProperties::Shadow(0, 8, 16, 0, NUIColor::black(), 0.25f);
    theme.shadowXL = NUIThemeProperties::Shadow(0, 16, 32, 0, NUIColor::black(), 0.30f);

    // --- Mixer ---
    theme.mixerStripBg      = NUIColor::fromHex(0x161412);
    theme.mixerMasterBorder = theme.primary.withAlpha(0.34f);

    NUIThemePresets::finishDerivedTokens(theme);
    return theme;
}

static NUIThemeProperties legacyAestraLight() {
    NUIThemeProperties theme;
    theme.mode = 1;

    // The light theme is the same product as the dark one: the same brand violet (a step deeper,
    // for contrast on white), the same tuned accent hues, and neutrals with the same slight
    // violet bias. It used to be a stock Material palette: a blue primary, so buttons, notes and
    // clips turned blue in light mode, and a hover surface LIGHTER than the controls it hovers.
    theme.backgroundPrimary = NUIColor::fromHex(0xf4f4f7);   // app ground
    theme.backgroundSecondary = NUIColor::fromHex(0xffffff); // panels
    theme.surfaceTertiary = NUIColor::fromHex(0xececf1);     // controls
    theme.surfaceRaised = NUIColor::fromHex(0xe2e2ea);       // raised / hovered: a step DARKER on light
    theme.background = theme.backgroundPrimary;
    theme.surface = theme.backgroundSecondary;
    theme.surfaceVariant = theme.surfaceTertiary;

    theme.primary = NUIColor::fromHex(0x6d28d9);        // brand violet, ~7:1 on white
    theme.primaryHover = NUIColor::fromHex(0x7c3aed);   // the dark theme's primary
    theme.primaryPressed = NUIColor::fromHex(0x5b21b6);
    theme.primaryVariant = theme.primaryPressed;
    theme.secondary = NUIColor::fromHex(0x7c3aed);
    theme.secondaryVariant = theme.primary;
    theme.success = NUIColor::fromHex(0x2f9a64);
    theme.warning = NUIColor::fromHex(0xc98a1e);
    theme.error = NUIColor::fromHex(0xd64545);
    theme.info = theme.secondary; // violet, as in the dark theme
    theme.accentCyan = NUIColor::fromHex(0x2b9a8c);
    theme.accentMagenta = NUIColor::fromHex(0xa94fb3);
    theme.accentLime = theme.success;
    theme.accentPrimary = theme.primary;
    theme.accentSecondary = theme.secondary;
    
    // Text colors
    // Soft charcoals, not near-black: 0.08 grey read as stamped-on ("too harsh, out of place")
    // against the soft violet-grey surfaces. Same slight violet bias as the neutrals; every tier
    // stays above its contrast floor on white (primary ~14:1, muted >= 4.5:1).
    theme.textPrimary = NUIColor::fromHex(0x282833);
    theme.textSecondary = NUIColor::fromHex(0x4a4a57);
    theme.textMuted = NUIColor::fromHex(0x686875);
    theme.textDisabled = NUIColor::fromHex(0x9a9aa6);
    theme.textLink = theme.primary;
    theme.textCritical = theme.error;
    theme.textOnPrimary = NUIColor::white();
    theme.textOnSecondary = NUIColor::white();
    theme.onBackground = theme.textPrimary;
    theme.onSurface = theme.textPrimary;
    theme.onPrimary = theme.textOnPrimary;
    theme.onSecondary = theme.textOnSecondary;
    theme.onError = NUIColor::white();
    theme.onWarning = NUIColor::fromHex(0x161616);
    theme.onSuccess = NUIColor::fromHex(0x161616);
    theme.onInfo = NUIColor::fromHex(0x161616);
    
    // Interactive states
    theme.hover = NUIColor(0.0f, 0.0f, 0.0f, 0.04f);
    theme.pressed = NUIColor(0.0f, 0.0f, 0.0f, 0.08f);
    theme.focused = theme.primary.withAlpha(0.14f);
    theme.selected = theme.primary.withAlpha(0.12f);
    theme.disabled = NUIColor(0.6f, 0.6f, 0.6f, 0.38f);
    theme.focusRing = theme.primary.withAlpha(0.82f);
    theme.armed = theme.error;
    theme.recording = theme.armed;
    theme.muted = theme.warning;
    theme.soloed = theme.info;
    theme.bypassed = theme.textDisabled;
    theme.dragTarget = theme.primary.withAlpha(0.18f);
    theme.highlightGlow = theme.primary.withAlpha(0.14f);
    
    // Borders
    theme.border = NUIColor::fromHex(0xd6d6de);
    theme.borderSubtle = NUIColor::fromHex(0xe3e3e9);
    theme.borderStrong = NUIColor::fromHex(0xb4b4c0);
    theme.borderActive = theme.primary;
    theme.divider = NUIColor::fromHex(0xe4e4ea);
    theme.outline = NUIColor(0.7f, 0.7f, 0.7f, 1.0f);
    theme.outlineVariant = NUIColor(0.85f, 0.85f, 0.85f, 1.0f);
    
    // Shadows
    theme.shadowXS = NUIThemeProperties::Shadow(0, 1, 2, 0, NUIColor::black(), 0.05f);
    theme.shadowS = NUIThemeProperties::Shadow(0, 2, 4, 0, NUIColor::black(), 0.08f);
    theme.shadowM = NUIThemeProperties::Shadow(0, 4, 8, 0, NUIColor::black(), 0.12f);
    theme.shadowL = NUIThemeProperties::Shadow(0, 8, 16, 0, NUIColor::black(), 0.15f);
    theme.shadowXL = NUIThemeProperties::Shadow(0, 16, 32, 0, NUIColor::black(), 0.2f);

    // Meter colors follow the same semantics as dark mode.
    theme.meterSafe = theme.accentCyan; // meters read teal in both themes
    theme.meterWarn = theme.warning;
    theme.meterCrit = theme.error;
    theme.meterBackground = NUIColor(0.88f, 0.88f, 0.89f, 1.0f);
    theme.meterActive = theme.meterSafe;
    theme.gridMajor = NUIColor(0.0f, 0.0f, 0.0f, 0.12f);
    theme.gridMinor = NUIColor(0.0f, 0.0f, 0.0f, 0.065f);
    theme.shadow = NUIColor::black().withAlpha(0.22f);
    theme.overlay = NUIColor::black().withAlpha(0.34f);
    theme.backdrop = NUIColor::black().withAlpha(0.18f);

    theme.buttonBgDefault = theme.surfaceVariant;
    theme.buttonBgHover = theme.surfaceRaised;
    theme.buttonBgActive = theme.selected;
    theme.buttonTextDefault = theme.textPrimary;
    theme.buttonTextActive = theme.textPrimary;
    theme.toggleDefault = theme.surfaceVariant;
    theme.toggleHover = theme.surfaceRaised;
    theme.toggleActive = theme.primary;
    theme.inputBgDefault = theme.surface;
    theme.inputBgHover = theme.surfaceVariant;
    theme.inputBorderFocus = theme.focusRing;
    theme.sliderTrack = theme.borderSubtle;
    theme.sliderHandle = theme.primary;
    theme.sliderHandleHover = theme.primaryHover;
    theme.sliderHandlePressed = theme.primaryPressed;

    // Glass Aesthetic (v9.0 Systematic)
    theme.glassHover = NUIColor(0.0f, 0.0f, 0.0f, 0.05f);
    theme.glassBorder = NUIColor(0.0f, 0.0f, 0.0f, 0.12f);
    theme.glassActive = theme.primary.withAlpha(0.12f);

    // Mixer
    theme.mixerStripBg = NUIColor(0.95f, 0.95f, 0.95f, 0.95f);
    theme.mixerMasterBorder = NUIColor(0.0f, 0.0f, 0.0f, 0.08f);
    
    NUIThemePresets::finishDerivedTokens(theme);
    return theme;
}

NUIThemeProperties NUIThemePresets::createMaterialLight() { return createAestraLight(); }
NUIThemeProperties NUIThemePresets::createMaterialDark() { return createAestraDark(); }
NUIThemeProperties NUIThemePresets::createFluentLight() { return createAestraLight(); }
NUIThemeProperties NUIThemePresets::createFluentDark() { return createAestraDark(); }
NUIThemeProperties NUIThemePresets::createCupertinoLight() { return createAestraLight(); }
NUIThemeProperties NUIThemePresets::createCupertinoDark() { return createAestraDark(); }
NUIThemeProperties NUIThemePresets::createAestraDark() { return createKitTheme("ink-dark"); }
NUIThemeProperties NUIThemePresets::createAestraLight() { return createKitTheme("ink-light"); }

NUIThemeProperties NUIThemePresets::createHighContrastLight() {
    auto theme = createAestraLight();
    theme.mode = 2;
    theme.backgroundPrimary = NUIColor::white();
    theme.backgroundSecondary = NUIColor::fromHex(0xf5f5f5);
    theme.surfaceTertiary = NUIColor::fromHex(0xebebeb);
    theme.surfaceRaised = NUIColor::fromHex(0xdedede);
    theme.background = theme.backgroundPrimary;
    theme.surface = theme.backgroundSecondary;
    theme.surfaceVariant = theme.surfaceTertiary;
    theme.textPrimary = NUIColor::black();
    theme.textSecondary = NUIColor::fromHex(0x303030);
    theme.textMuted = NUIColor::fromHex(0x4a4a4a);
    theme.borderSubtle = NUIColor::fromHex(0x777777);
    theme.borderStrong = NUIColor::black();
    theme.border = theme.borderStrong;
    theme.divider = theme.borderSubtle;
    theme.focusRing = theme.primary;
    theme.controlEdge = theme.borderStrong;
    theme.neuEdge = theme.borderSubtle;
    return theme;
}

NUIThemeProperties NUIThemePresets::createHighContrastDark() {
    auto theme = createAestraDark();
    theme.backgroundPrimary = NUIColor::black();
    theme.backgroundSecondary = NUIColor::fromHex(0x0b0b0b);
    theme.surfaceTertiary = NUIColor::fromHex(0x151515);
    theme.surfaceRaised = NUIColor::fromHex(0x202020);
    theme.background = theme.backgroundPrimary;
    theme.surface = theme.backgroundSecondary;
    theme.surfaceVariant = theme.surfaceTertiary;
    theme.primary = NUIColor::fromHex(0xa78bfa);
    theme.primaryHover = NUIColor::fromHex(0xc4b5fd);
    theme.primaryPressed = NUIColor::fromHex(0x8b5cf6);
    theme.accentPrimary = theme.primary;
    theme.textOnPrimary = NUIColor::black();
    theme.onPrimary = theme.textOnPrimary;
    theme.textPrimary = NUIColor::white();
    theme.textSecondary = NUIColor::white().withAlpha(0.78f);
    theme.textMuted = NUIColor::white().withAlpha(0.62f);
    theme.textDisabled = NUIColor::white().withAlpha(0.42f);
    theme.borderSubtle = NUIColor::fromHex(0x666666);
    theme.borderStrong = NUIColor::fromHex(0xb0b0b0);
    theme.border = theme.borderStrong;
    theme.divider = theme.borderSubtle;
    theme.borderActive = theme.primary;
    theme.focusRing = theme.primary;
    theme.selected = theme.primary.withAlpha(0.34f);
    theme.hover = NUIColor::white().withAlpha(0.13f);
    theme.pressed = NUIColor::white().withAlpha(0.20f);
    theme.buttonBgDefault = theme.surfaceTertiary;
    theme.buttonBgHover = theme.surfaceRaised;
    theme.buttonBgActive = theme.selected;
    theme.inputBgDefault = theme.backgroundSecondary;
    theme.inputBgHover = theme.surfaceTertiary;
    theme.inputBorderFocus = theme.focusRing;
    theme.sliderTrack = theme.borderSubtle;
    theme.sliderHandle = theme.primary;
    theme.sliderHandleHover = theme.primaryHover;
    theme.sliderHandlePressed = theme.primaryPressed;
    theme.gridMajor = NUIColor::white().withAlpha(0.24f);
    theme.gridMinor = NUIColor::white().withAlpha(0.12f);
    return theme;
}

// ============================================================================
// Aestra Kit themes (FD-79)
// ============================================================================

namespace {

struct KitToken {
    const char* name;
    uint32_t rgba;
};

struct KitThemeRow {
    NUIThemePresets::KitTheme info;
    std::vector<KitToken> tokens;
};

#define AESTRA_KIT_THEME(key, name, modeName, mode, ...) {{key, name, modeName, mode}, {__VA_ARGS__}},
const std::vector<KitThemeRow>& kitRows() {
    static const std::vector<KitThemeRow> rows = {
#include "NUIKitThemes.inc"
    };
    return rows;
}
#undef AESTRA_KIT_THEME

NUIColor colorFromRgba(uint32_t rgba) {
    return NUIColor(static_cast<float>((rgba >> 24) & 0xffu) / 255.0f, static_cast<float>((rgba >> 16) & 0xffu) / 255.0f,
                    static_cast<float>((rgba >> 8) & 0xffu) / 255.0f, static_cast<float>(rgba & 0xffu) / 255.0f);
}

NUIColor* kitTokenSlot(NUIThemeProperties& t, const std::string& name) {
    static const std::unordered_map<std::string, NUIColor NUIThemeProperties::*> slots = {
        {"backgroundPrimary", &NUIThemeProperties::backgroundPrimary},
        {"backgroundSecondary", &NUIThemeProperties::backgroundSecondary},
        {"surfaceTertiary", &NUIThemeProperties::surfaceTertiary},
        {"surfaceRaised", &NUIThemeProperties::surfaceRaised},
        {"timelineBed", &NUIThemeProperties::timelineBed},
        {"mixerStripBg", &NUIThemeProperties::mixerStripBg},
        {"textPrimary", &NUIThemeProperties::textPrimary},
        {"textSecondary", &NUIThemeProperties::textSecondary},
        {"textMuted", &NUIThemeProperties::textMuted},
        {"textDisabled", &NUIThemeProperties::textDisabled},
        {"borderSubtle", &NUIThemeProperties::borderSubtle},
        {"border", &NUIThemeProperties::border},
        {"borderStrong", &NUIThemeProperties::borderStrong},
        {"divider", &NUIThemeProperties::divider},
        {"primary", &NUIThemeProperties::primary},
        {"primaryHover", &NUIThemeProperties::primaryHover},
        {"primaryPressed", &NUIThemeProperties::primaryPressed},
        {"textOnPrimary", &NUIThemeProperties::textOnPrimary},
        {"secondary", &NUIThemeProperties::secondary},
        {"focusRing", &NUIThemeProperties::focusRing},
        {"success", &NUIThemeProperties::success},
        {"warning", &NUIThemeProperties::warning},
        {"error", &NUIThemeProperties::error},
        {"textOnStatus", &NUIThemeProperties::textOnStatus},
        {"meterSafe", &NUIThemeProperties::meterSafe},
        {"meterWarn", &NUIThemeProperties::meterWarn},
        {"meterCrit", &NUIThemeProperties::meterCrit},
        {"meterBackground", &NUIThemeProperties::meterBackground},
        {"accentCyan", &NUIThemeProperties::accentCyan},
        {"accentMagenta", &NUIThemeProperties::accentMagenta},
        {"accentLime", &NUIThemeProperties::accentLime},
        {"hover", &NUIThemeProperties::hover},
        {"pressed", &NUIThemeProperties::pressed},
        {"selected", &NUIThemeProperties::selected},
        {"focused", &NUIThemeProperties::focused},
        {"info", &NUIThemeProperties::info},
        {"armed", &NUIThemeProperties::armed},
        {"recording", &NUIThemeProperties::recording},
        {"muted", &NUIThemeProperties::muted},
        {"soloed", &NUIThemeProperties::soloed},
        {"bypassed", &NUIThemeProperties::bypassed},
        {"dragTarget", &NUIThemeProperties::dragTarget},
        {"gridMajor", &NUIThemeProperties::gridMajor},
        {"gridMinor", &NUIThemeProperties::gridMinor},
        {"overlay", &NUIThemeProperties::overlay},
        {"shadow", &NUIThemeProperties::shadow},
        {"editorCard", &NUIThemeProperties::editorCard},
        {"editorWell", &NUIThemeProperties::editorWell},
        {"editorControl", &NUIThemeProperties::editorControl},
        {"controlEdge", &NUIThemeProperties::controlEdge},
        {"controlSelected", &NUIThemeProperties::controlSelected},
        {"controlGuide", &NUIThemeProperties::controlGuide},
        {"selectedText", &NUIThemeProperties::selectedText},
        {"selectionFill", &NUIThemeProperties::selectionFill},
        {"selectionTint", &NUIThemeProperties::selectionTint},
        {"selectionEdge", &NUIThemeProperties::selectionEdge},
        {"hoverSelected", &NUIThemeProperties::hoverSelected},
        {"accentText", &NUIThemeProperties::accentText},
        {"playhead", &NUIThemeProperties::playhead},
        {"neuHi", &NUIThemeProperties::neuHi},
        {"neuLo", &NUIThemeProperties::neuLo},
        {"neuEdge", &NUIThemeProperties::neuEdge},
        {"glassHi", &NUIThemeProperties::glassHi},
        {"glassEdge", &NUIThemeProperties::glassEdge},
        {"glassShade", &NUIThemeProperties::glassShade},
    };
    const auto it = slots.find(name);
    return it == slots.end() ? nullptr : &(t.*(it->second));
}

/// The legacy fields every widget still reads, restated from the kit's tokens so no part of the app keeps an
/// older theme's colour after a theme change. `explicitNames` are the tokens the kit stated itself: a stated
/// info/armed/recording/muted/soloed/bypassed is kept, and only an unstated one takes the colour it aliases.
void deriveFromKitTokens(NUIThemeProperties& t, const std::unordered_set<std::string>& explicitNames) {
    const auto derive = [&](const char* name) { return explicitNames.count(name) == 0; };
    t.background = t.backgroundPrimary;
    t.surface = t.backgroundSecondary;
    t.surfaceVariant = t.surfaceTertiary;
    t.primaryVariant = t.primaryPressed;
    t.secondaryVariant = t.primary;
    t.accentPrimary = t.primary;
    t.accentSecondary = t.secondary;
    if (derive("info")) t.info = t.secondary;
    t.textLink = t.secondary;
    t.textCritical = t.error;
    t.textOnSecondary = t.textOnPrimary;
    t.onBackground = t.textPrimary;
    t.onSurface = t.textPrimary;
    t.onPrimary = t.textOnPrimary;
    t.onSecondary = t.textOnPrimary;
    t.onWarning = t.textOnStatus;
    t.onSuccess = t.textOnStatus;
    t.onInfo = t.textOnStatus;
    t.borderActive = t.primary;
    t.outline = t.borderStrong;
    t.outlineVariant = t.divider;
    t.glassActive = t.primary.withAlpha(0.16f);
    t.buttonBgDefault = t.backgroundSecondary;
    t.buttonBgHover = NUIColor::lerp(t.backgroundSecondary, t.surfaceTertiary, 0.5f);
    t.buttonBgActive = t.primary.withAlpha(0.30f);
    t.buttonTextDefault = t.textPrimary;
    t.buttonTextActive = t.textPrimary;
    t.toggleDefault = t.backgroundSecondary;
    t.toggleHover = t.surfaceTertiary;
    t.toggleActive = t.primary.withAlpha(0.85f);
    t.sliderTrack = t.surfaceTertiary;
    t.sliderHandle = t.primary;
    t.sliderHandleHover = t.primaryHover;
    t.sliderHandlePressed = t.primaryPressed;
    t.inputBgDefault = t.backgroundPrimary; // Design Spec: a field is a well in the bed
    t.inputBgHover = t.backgroundPrimary;
    t.inputBorderFocus = t.focusRing;
    if (derive("armed")) t.armed = t.error;
    if (derive("recording")) t.recording = t.armed;
    if (derive("muted")) t.muted = t.warning;
    if (derive("soloed")) t.soloed = t.secondary;
    if (derive("bypassed")) t.bypassed = t.textDisabled;
    t.highlightGlow = t.primary.withAlpha(0.20f);
    t.meterActive = t.meterSafe;
    t.mixerMasterBorder = t.primary.withAlpha(0.34f);
    t.backdrop = t.overlay.withAlpha(t.overlay.a * 0.64f);
}

} // namespace

const std::vector<NUIThemePresets::KitTheme>& NUIThemePresets::kitThemes() {
    static const std::vector<KitTheme> list = [] {
        std::vector<KitTheme> out;
        for (const auto& row : kitRows())
            out.push_back(row.info);
        return out;
    }();
    return list;
}

NUIThemeProperties NUIThemePresets::createKitTheme(const std::string& key) {
    const auto& rows = kitRows();
    const auto it = std::find_if(rows.begin(), rows.end(), [&](const KitThemeRow& r) { return key == r.info.key; });
    const KitThemeRow& row = it != rows.end() ? *it : rows.front();

    // Type, spacing, radii, shadows and motion are shared; only colours differ between variants.
    std::vector<std::pair<std::string, uint32_t>> tokens;
    tokens.reserve(row.tokens.size());
    for (const auto& token : row.tokens)
        tokens.emplace_back(token.name, token.rgba);
    return createThemeFromKitTokens(row.info.mode, tokens);
}

NUIThemeProperties NUIThemePresets::createThemeFromKitTokens(
    int mode, const std::vector<std::pair<std::string, uint32_t>>& rgbaTokens) {
    NUIThemeProperties theme = mode == 1 ? legacyAestraLight() : legacyAestraDark();
    theme.mode = mode;
    std::unordered_set<std::string> explicitNames;
    for (const auto& token : rgbaTokens) {
        if (NUIColor* slot = kitTokenSlot(theme, token.first)) {
            *slot = colorFromRgba(token.second);
            explicitNames.insert(token.first);
        }
    }
    deriveFromKitTokens(theme, explicitNames);
    return theme;
}

namespace {
float relLuminance(const NUIColor& c) {
    const auto lin = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    return 0.2126f * lin(c.r) + 0.7152f * lin(c.g) + 0.0722f * lin(c.b);
}
float contrastOf(const NUIColor& a, const NUIColor& b) {
    const float x = relLuminance(a), y = relLuminance(b);
    return (std::max(x, y) + 0.05f) / (std::min(x, y) + 0.05f);
}
} // namespace

void NUIThemePresets::deriveSelectionFamily(NUIThemeProperties& t) {
    const bool solid = t.selected.a >= 0.9f;
    t.selectedText = solid ? t.textOnPrimary : t.textPrimary;
    // A wash selection keeps the colour it produced over a card, as an opaque fill; a solid one gets a half-strength
    // primary so the label stays textPrimary.
    t.selectionFill = solid ? NUIColor::lerp(t.backgroundSecondary, t.primary, 0.5f)
                            : NUIColor::lerp(t.backgroundSecondary, t.selected.withAlpha(1.0f), t.selected.a);
    t.selectionFill.a = 1.0f;
    t.selectionTint = solid ? NUIColor::lerp(t.backgroundSecondary, t.primary, 0.22f)
                            : NUIColor::lerp(t.backgroundSecondary, t.selected.withAlpha(1.0f), t.selected.a * 0.5f);
    t.selectionTint.a = 1.0f;
    t.selectionEdge = t.mode == 1 ? t.primary : t.primaryHover;
    t.hoverSelected = t.primaryHover;
    t.accentText = t.secondary;
    t.playhead = t.textPrimary;
    for (const NUIColor& c : {t.primaryHover, t.primary, t.textPrimary}) {
        t.playhead = c;
        if (contrastOf(c, t.backgroundPrimary) >= 3.0f && contrastOf(c, t.backgroundSecondary) >= 3.0f &&
            contrastOf(c, t.surfaceTertiary) >= 3.0f && contrastOf(c, t.surfaceRaised) >= 3.0f)
            break;
    }
}

void NUIThemePresets::finishDerivedTokens(NUIThemeProperties& theme) {
    const bool dark = theme.mode != 1;
    theme.timelineBed = dark ? NUIColor::black() : NUIColor(0.936f, 0.938f, 0.942f, 1.0f);
    theme.editorCard = dark ? theme.backgroundSecondary.withAlpha(0.95f) : NUIColor(0.962f, 0.963f, 0.968f, 0.97f);
    theme.editorWell = dark ? NUIColor::lerp(theme.backgroundPrimary, NUIColor::black(), 0.6f).withAlpha(0.98f)
                            : NUIColor(0.915f, 0.918f, 0.925f, 0.98f);
    theme.editorControl = dark ? NUIColor::lerp(theme.backgroundPrimary, theme.backgroundSecondary, 0.5f).withAlpha(0.90f)
                               : NUIColor(0.935f, 0.937f, 0.943f, 0.92f);
    theme.controlEdge = dark ? NUIColor::fromHex(0x6b645c) : theme.textMuted;
    theme.controlSelected = NUIColor::lerp(theme.backgroundSecondary, theme.primary, 0.23f);
    theme.controlGuide = NUIColor::lerp(theme.backgroundSecondary, theme.primary, 0.45f);
    deriveSelectionFamily(theme);
    theme.textOnStatus = NUIColor::fromHex(0x12100e);
    const bool light = theme.mode == 1;
    theme.neuHi = light ? NUIColor::white().withAlpha(0.90f) : NUIColor::white().withAlpha(0.15f);
    theme.neuLo = light ? NUIColor::black().withAlpha(0.17f) : NUIColor::black().withAlpha(0.85f);
    theme.neuEdge = theme.mode == 2 ? theme.borderSubtle : NUIColor(0.0f, 0.0f, 0.0f, 0.0f);
    theme.glassHi = light ? NUIColor::white().withAlpha(0.65f) : NUIColor::white().withAlpha(0.10f);
    theme.glassEdge = light ? NUIColor::white().withAlpha(0.85f) : NUIColor::white().withAlpha(0.15f);
    theme.glassShade = light ? NUIColor::black().withAlpha(0.14f) : NUIColor::black().withAlpha(0.70f);
}

NUIColor Skin::museDot() { return NUIColor::fromHex(0x7c4dff); }

} // namespace AestraUI

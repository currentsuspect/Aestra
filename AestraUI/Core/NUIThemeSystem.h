// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUISkin.h"

#include "NUITypes.h"
#include "NUIAnimation.h"
#include <unordered_map>
#include <string>
#include <algorithm>
#include <array>
#include <memory>
#include <cstdint>
#include <functional>
#include <map>
#include <vector>

namespace AestraUI {

/// The Aestra Kit's metrics, generated into NUIKitMetrics.inc by tools/theme/gen_kit_metrics.py.
namespace NUIKitMetrics {
enum SpacingStep { XXS, XS, S, M, L, XL, XXL, Count }; // order of the lines in NUIKitMetrics.inc
inline constexpr float kSpacing[] = {
#define AESTRA_KIT_SPACING(step, px) px,
#include "NUIKitMetrics.inc"
#undef AESTRA_KIT_SPACING
};
static_assert(sizeof(kSpacing) / sizeof(kSpacing[0]) == Count, "NUIKitMetrics.inc and SpacingStep disagree");
inline std::array<float, Count> spacingScale() {
    std::array<float, Count> out{};
    for (int i = 0; i < Count; ++i)
        out[i] = kSpacing[i];
    return out;
}
} // namespace NUIKitMetrics

// Theme variants
enum class NUIThemeVariant {
    Light,
    Dark,
    Auto  // Follows system preference
};

// Theme properties
struct NUIThemeProperties {
    // Core Structure - Layered backgrounds
    NUIColor backgroundPrimary;      // Primary canvas (#181819)
    NUIColor backgroundSecondary;    // Panels, sidebars (#1e1e1f)
    NUIColor surfaceTertiary;        // Dialogs, popups (#242428)
    NUIColor surfaceRaised;          // Cards, highlighted containers (#2c2c31)
    
    // Legacy compatibility
    NUIColor background;
    NUIColor surface;
    NUIColor surfaceVariant;
    
    // Accent & Branding
    NUIColor primary;                // Core accent (#8B7FFF)
    NUIColor primaryHover;           // Hover variant (#A79EFF)
    NUIColor primaryPressed;         // Pressed state (#665AD9)
    NUIColor primaryVariant;
    
    NUIColor secondary;
    NUIColor secondaryVariant;
    
    // Functional Colors (Status)
    NUIColor success;                // #5BD896
    NUIColor warning;                // #FFD86B
    NUIColor error;                  // #FF5E5E
    NUIColor info;                   // #6BCBFF
    
    // Liminal Dark v2.0 Accent Colors
    NUIColor accentCyan;             // #00bcd4 - Playful but professional blue
    NUIColor accentMagenta;          // #ff4081 - Passion, energy - stereo right
    NUIColor accentLime;             // #9eff61 - Active/Connected indicators
    NUIColor accentPrimary;          // #00bcd4 - Primary accent (cyan)
    NUIColor accentSecondary;        // #ff4081 - Secondary accent (magenta)
    
    NUIColor onBackground;
    NUIColor onSurface;
    NUIColor onPrimary;
    NUIColor onSecondary;
    NUIColor onError;
    NUIColor onWarning;
    NUIColor onSuccess;
    NUIColor onInfo;
    
    // Text & Typography
    NUIColor textPrimary;            // Main text (#E5E5E8)
    NUIColor textSecondary;          // Subtext, labels (#A6A6AA)
    NUIColor textMuted;              // Low-emphasis metadata and placeholders
    NUIColor textDisabled;           // Inactive states (#5A5A5D)
    NUIColor textLink;               // Links/actions (#8B7FFF)
    NUIColor textCritical;           // Errors (#FF5E5E)
    NUIColor textOnPrimary;
    NUIColor textOnSecondary;
    
    // Borders & Highlights
    NUIColor borderSubtle;           // Divider lines (#2c2c2f)
    NUIColor borderStrong;           // Structural/control edge with increased contrast
    NUIColor borderActive;           // Selected/focused (#8B7FFF)
    NUIColor border;
    NUIColor divider;
    NUIColor outline;
    NUIColor outlineVariant;
    
    // Generic interaction states: how any control reacts to the pointer and the keyboard.
    NUIColor hover;
    NUIColor pressed;
    NUIColor focused;
    NUIColor selected;
    NUIColor disabled;
    NUIColor focusRing;
    NUIColor dragTarget;

    // Domain and control states: what a track, channel or effect is doing. A separate group from the generic
    // interaction states above, so selection never competes with transport and mixer status, and from the
    // status colours (success/warning/error/info), which they merely default to when a theme does not state them.
    NUIColor armed;                  // ready to record
    NUIColor recording;              // capture is happening now (defaults to armed)
    NUIColor muted;
    NUIColor soloed;
    NUIColor bypassed;
    
    // Interactive Element Defaults
    NUIColor buttonBgDefault;        // #242428
    NUIColor buttonBgHover;          // #2e2e33
    NUIColor buttonBgActive;         // #8B7FFF
    NUIColor buttonTextDefault;      // #E5E5E8
    NUIColor buttonTextActive;       // #ffffff
    
    NUIColor toggleDefault;          // #3a3a3f
    NUIColor toggleHover;            // #4a4a50
    NUIColor toggleActive;           // #8B7FFF
    
    NUIColor inputBgDefault;         // #1b1b1c
    NUIColor inputBgHover;           // #1f1f20
    NUIColor inputBorderFocus;       // #8B7FFF
    
    NUIColor sliderTrack;            // #2a2a2e
    NUIColor sliderHandle;           // #8B7FFF
    NUIColor sliderHandleHover;      // #A79EFF
    NUIColor sliderHandlePressed;    // #665AD9
    
    // Shadows and overlays
    NUIColor shadow;
    NUIColor overlay;
    NUIColor backdrop;
    NUIColor highlightGlow;          // rgba(139, 127, 255, 0.3)
    
    // Meter Colors
    NUIColor meterSafe;
    NUIColor meterWarn;
    NUIColor meterCrit;
    NUIColor meterBackground;
    NUIColor meterActive;

    NUIColor gridMajor;
    NUIColor gridMinor;
    
    // Glass Aesthetic tokens
    NUIColor glassHover;             // Neutral clear glass highlighting
    NUIColor glassBorder;            // Subtle white border for glass
    NUIColor glassActive;            // Colored luminous glass (usually derived from accent)

    // Mixer tokens
    NUIColor mixerStripBg;
    NUIColor mixerMasterBorder;

    // Surfaces that used to be derived inside getColor() from the theme's polarity. Kit themes (FD-79) state them;
    // the older presets fill them from the same derivation in finishDerivedTokens().
    NUIColor timelineBed;
    NUIColor editorCard;
    NUIColor editorWell;
    NUIColor editorControl;
    NUIColor controlEdge;       ///< legacy outline colour: high contrast only, never a control at rest
    NUIColor controlSelected;
    NUIColor controlGuide;

    // The selection family (21 Nov 2026). Every draw site that marks something selected, highlighted, hovered-while-
    // selected, or draws the accent as text reads one of these instead of tinting `primary` with an alpha. All are
    // opaque, so a fill is drawn under the content it marks and never washes over it. Kit themes state them
    // (tools/theme gen); older presets and JSON overrides derive them in deriveSelectionFamily().
    NUIColor selectedText;    ///< a label on a solid `selected` fill (textOnPrimary when solid, else textPrimary)
    NUIColor selectionFill;   ///< a broad opaque selection area: loop range, ruler/scale highlight, selected row; text on it is textPrimary
    NUIColor selectionTint;   ///< a quiet opaque tint: hover on a row, a scale-highlight lane, a drop target, a chip at rest
    NUIColor selectionEdge;   ///< the outline of a selected thing
    NUIColor hoverSelected;   ///< the selected fill under the pointer
    NUIColor accentText;      ///< the accent as text or a hairline (key names, links, chips): 4.5:1 on the bed and cards
    NUIColor playhead;        ///< the playhead line / pad fill: first of hover accent, primary, text that reads 3:1 on every surface
    NUIColor textOnStatus;

    // Depth (Design Spec rule 1: three depths, light from above). A well is shaded on its top-left inner edge
    // (neuLo) with a faint highlight opposite (neuHi); neuEdge is the inner edge high contrast keeps on controls.
    NUIColor neuHi;
    NUIColor neuLo;
    NUIColor neuEdge;
    // The one pane of glass over read-only displays: reflection, lit edge, bezel shade.
    NUIColor glassHi;
    NUIColor glassEdge;
    NUIColor glassShade;

    /// 0 dark, 1 light, 2 high contrast. Lets depth helpers pick a light-mode cap without guessing from luma.
    int mode = 0;
    
    // Spacing
    // The legacy names equal the kit's steps xs..xxl (checked when the kit scale arrived), so they read the kit.
    float spacingXS = NUIKitMetrics::kSpacing[NUIKitMetrics::XS];
    float spacingS = NUIKitMetrics::kSpacing[NUIKitMetrics::S];
    float spacingM = NUIKitMetrics::kSpacing[NUIKitMetrics::M];
    float spacingL = NUIKitMetrics::kSpacing[NUIKitMetrics::L];
    float spacingXL = NUIKitMetrics::kSpacing[NUIKitMetrics::XL];
    float spacingXXL = NUIKitMetrics::kSpacing[NUIKitMetrics::XXL];
    // The Aestra Kit's scale, smallest first (space-xxs .. space-xxl). Not used by any layout yet.
    std::array<float, NUIKitMetrics::Count> kitSpacing = NUIKitMetrics::spacingScale();
    
    // Border radius — "dense instrument" scale, recentered onto the 5-7px
    // mass the UI actually uses (see Aestra-Internals: aestra-docs/ui-type-space-grammar.md).
    float radiusXS = 3.0f;
    float radiusS = 5.0f;
    float radiusM = 7.0f;
    float radiusL = 10.0f;
    float radiusXL = 14.0f;
    float radiusXXL = 20.0f;

    // Typography — "dense instrument" scale. A DAW lives at 9-14px, not the
    // generic 12-18; steps are perceptually distinct (no 1px neighbours) and
    // absorb the historical fractional drift. See the grammar doc.
    float fontSizeMicro = 9.0f;   // meter ticks, tiny inline values
    float fontSizeXS = 10.0f;     // dense/secondary labels — the workhorse
    float fontSizeS = 11.0f;      // control labels, rows
    float fontSizeM = 12.0f;      // primary body, list rows
    float fontSizeL = 14.0f;      // section titles
    float fontSizeXL = 16.0f;     // panel headers
    float fontSizeDisplayS = 24.0f; // secondary numeric readouts
    float fontSizeDisplayL = 32.0f; // primary numeric readouts (BPM/time)
    // Legacy display tokens retained until their surfaces migrate.
    float fontSizeXXL = 22.0f;
    float fontSizeH1 = 26.0f;
    float fontSizeH2 = 22.0f;
    float fontSizeH3 = 20.0f;
    
    // Line heights
    float lineHeightTight = 1.2f;
    float lineHeightNormal = 1.4f;
    float lineHeightRelaxed = 1.6f;
    
    // Shadows
    struct Shadow {
        float offsetX = 0.0f;
        float offsetY = 0.0f;
        float blurRadius = 0.0f;
        float spreadRadius = 0.0f;
        NUIColor color = NUIColor::black();
        float opacity = 0.0f;
        
        Shadow() = default;
        Shadow(float x, float y, float blur, float spread, const NUIColor& c, float op = 1.0f)
            : offsetX(x), offsetY(y), blurRadius(blur), spreadRadius(spread), color(c), opacity(op) {}
    };
    
    Shadow shadowXS;
    Shadow shadowS;
    Shadow shadowM;
    Shadow shadowL;
    Shadow shadowXL;
    
    // Animation durations
    float durationFast = 150.0f;
    float durationNormal = 250.0f;
    float durationSlow = 350.0f;
    
    // Animation easings
    NUIEasingType easingStandard = NUIEasingType::EaseOutCubic;
    NUIEasingType easingDecelerate = NUIEasingType::EaseOutCubic;
    NUIEasingType easingAccelerate = NUIEasingType::EaseInCubic;
    NUIEasingType easingSharp = NUIEasingType::EaseInOutCubic;
    
    // Z-index layers
    int zIndexBackground = 0;
    int zIndexSurface = 100;
    int zIndexDropdown = 200;
    int zIndexModal = 300;
    int zIndexTooltip = 400;
    int zIndexNotification = 500;

    // Layout Dimensions - Configurable UI Sizing
    struct LayoutDimensions {
        // Panel widths
        float fileBrowserWidth = 300.0f;
        // Spec 2 §8: narrowed from 236. The span between a track's name and its
        // M/S/R cluster was dead width, and every pixel of it is timeline the
        // user does not get. Names still flex and ellipsize as before.
        float trackControlsWidth = 204.0f;
        float timelineAreaWidth = 800.0f;

        // Track heights and spacing
        float trackHeight = 46.0f;
        float trackSpacing = 4.0f;
        float trackLabelHeight = 20.0f;

        // Transport bar dimensions
        float transportBarHeight = 56.0f;
        float transportButtonSize = 28.0f;
        float transportButtonSpacing = 8.0f;

        // Application chrome dimensions
        float titleBarHeight = 32.0f;
        float viewToggleWidth = 310.0f;
        float viewToggleHeight = 24.0f;

        // Control button dimensions
        float controlButtonWidth = 32.0f;
        float controlButtonHeight = 20.0f;
        float controlButtonSpacing = 4.0f;
        float controlButtonStartX = 100.0f; // X position where control buttons start

        // Grid and timeline
        float gridLineSpacing = 50.0f;
        float timelineHeight = 40.0f;

        // Margins and padding
        float panelMargin = 10.0f;
        float componentPadding = 8.0f;
        float buttonPadding = 4.0f;

        // Shared compact-desktop control metrics.
        float compactControlHeight = 24.0f;
        float standardControlHeight = 28.0f;
        float dialogActionHeight = 36.0f;
        float standardRowHeight = 28.0f;
        float compactMenuRowHeight = 22.0f;  // Design Spec, Menu: rows 22px (dense) to 26px
        float standardMenuRowHeight = 26.0f;
        float panelHeaderHeight = 32.0f;
        float sectionHeaderHeight = 24.0f;
        float standardIconSize = 16.0f;
        float minimumHitArea = 24.0f;
        float dividerWidth = 1.0f;
        float panelPadding = 8.0f;
        float dialogPadding = 16.0f;

        // Window dimensions
        float minWindowWidth = 800.0f;
        float minWindowHeight = 600.0f;
        float defaultWindowWidth = 1200.0f;
        float defaultWindowHeight = 800.0f;
    };

    LayoutDimensions layout;
};

struct NUIControlVisualState {
    bool enabled = true;
    bool hovered = false;
    bool pressed = false;
    bool selected = false;
    bool focused = false;
};

struct NUIResolvedControlColors {
    NUIColor background;
    NUIColor border;
    NUIColor text;
    float borderWidth = 1.0f;
};

// Priority: disabled > pressed > selected > hovered > idle. Focus changes
// border treatment without changing control geometry.
NUIResolvedControlColors resolveControlColors(const NUIThemeProperties& theme,
                                              const NUIControlVisualState& state);

// Theme manager
class NUIThemeManager {
public:
    using ThemeSubscriptionId = std::uint64_t;

    static NUIThemeManager& getInstance();
    
    // Theme management
    void setThemeVariant(NUIThemeVariant variant);
    NUIThemeVariant getThemeVariant() const { return currentVariant_; }
    
    void setCustomTheme(const std::string& name, const NUIThemeProperties& properties);
    bool loadThemeFromFile(const std::string& name, const std::string& filepath,
                           const std::string& baseTheme = "Aestra-dark");
    bool setActiveTheme(const std::string& name);
    bool hasTheme(const std::string& name) const;
    std::string getActiveTheme() const { return activeTheme_; }

    /// The shape of things (NUISkin.h). Repaints like a theme change; the colours follow for a dark Monolith theme.
    void setSkin(NUISkin skin);
    /// How wide the new look's track headers are; the caller lays the timeline out again.
    void setTrackHeaderWidth(float width);
    
    // Theme access
    const NUIThemeProperties& getCurrentTheme() const;
    NUIThemeProperties& getCurrentThemeMutable();
    
    // Theme switching with animation
    void switchTheme(const std::string& name, float durationMs = 300.0f);
    void switchThemeVariant(NUIThemeVariant variant, float durationMs = 300.0f);
    
    // Theme callbacks
    ThemeSubscriptionId subscribeToThemeChanges(std::function<void(const NUIThemeProperties&)> callback);
    void unsubscribeFromThemeChanges(ThemeSubscriptionId subscriptionId);
    // Compatibility callback slot. New owners should use subscriptions so they
    // do not replace one another.
    void setOnThemeChanged(std::function<void(const NUIThemeProperties&)> callback);
    
    // Utility methods
    NUIColor getColor(const std::string& colorName) const;
    float getSpacing(const std::string& spacingName) const;
    float getRadius(const std::string& radiusName) const;
    float getFontSize(const std::string& fontSizeName) const;
    NUIThemeProperties::Shadow getShadow(const std::string& shadowName) const;

    // Layout dimension access
    float getLayoutDimension(const std::string& dimensionName) const;
    const NUIThemeProperties::LayoutDimensions& getLayoutDimensions() const;

    // Component-specific dimension access
    float getComponentDimension(const std::string& componentName, const std::string& dimensionName) const;
    
    // Color utilities
    NUIColor getContrastColor(const NUIColor& backgroundColor) const;
    NUIColor getHoverColor(const NUIColor& baseColor) const;
    NUIColor getPressedColor(const NUIColor& baseColor) const;
    NUIColor getDisabledColor(const NUIColor& baseColor) const;
    
    /// Counts theme changes (every notifyThemeChanged: a switch, or an edit of the active theme). Anything built from theme
    /// colours and kept (a rendered cache, a cached colour set) records the generation it was built in and is stale
    /// when this has moved on.
    uint64_t themeGeneration() const { return themeGeneration_; }

    // Animation utilities
    std::shared_ptr<NUIAnimation> createColorTransition(
        const NUIColor& from, const NUIColor& to, float durationMs = -1.0f) const;
    
private:
    NUIThemeManager();
    void initializeDefaultThemes();
    void updateSystemTheme();
    void notifyThemeChanged();
    
    NUIThemeVariant currentVariant_;
    std::string activeTheme_;
    /// The active theme with the skin's greys laid over it; used only while a skin is on and the theme takes them.
    NUIThemeProperties skinned_;
    bool skinnedActive_ = false;
    void refreshSkin();
    std::unordered_map<std::string, NUIThemeProperties> themes_;
    std::function<void(const NUIThemeProperties&)> onThemeChanged_;
    std::map<ThemeSubscriptionId, std::function<void(const NUIThemeProperties&)>> themeSubscribers_;
    ThemeSubscriptionId nextSubscriptionId_ = 1;
    uint64_t themeGeneration_ = 1;
    
    // Animation for theme switching
    std::shared_ptr<NUIAnimation> themeTransitionAnimation_;
    NUIThemeProperties transitionFromTheme_;
    NUIThemeProperties transitionToTheme_;
    bool isTransitioning_;
};

// Theme-aware component base
class NUIThemedComponent {
public:
    virtual ~NUIThemedComponent();
    
    // Theme integration
    virtual void onThemeChanged(const NUIThemeProperties& theme) {}
    virtual void applyTheme(const NUIThemeProperties& theme) {}
    
    // Color helpers
    NUIColor getThemeColor(const std::string& colorName) const;
    float getThemeSpacing(const std::string& spacingName) const;
    float getThemeRadius(const std::string& radiusName) const;
    float getThemeFontSize(const std::string& fontSizeName) const;
    float getThemeLayoutDimension(const std::string& dimensionName) const;
    float getThemeComponentDimension(const std::string& componentName, const std::string& dimensionName) const;
    
protected:
    void registerForThemeUpdates();
    void unregisterFromThemeUpdates();
    
private:
    bool isThemeRegistered_ = false;
    NUIThemeManager::ThemeSubscriptionId themeSubscriptionId_ = 0;
};

// Predefined theme presets
class NUIThemePresets {
public:
    static NUIThemeProperties createMaterialLight();
    static NUIThemeProperties createMaterialDark();
    static NUIThemeProperties createFluentLight();
    static NUIThemeProperties createFluentDark();
    static NUIThemeProperties createCupertinoLight();
    static NUIThemeProperties createCupertinoDark();
    static NUIThemeProperties createAestraLight();
    static NUIThemeProperties createAestraDark();
    static NUIThemeProperties createHighContrastLight();
    static NUIThemeProperties createHighContrastDark();

    /// One of the twelve Aestra Kit variants (FD-79): Ember, Obsidian Moss, Solace and Monolith, each dark, light
    /// and high contrast. Values come from NUIKitThemes.inc, generated from the kit.
    struct KitTheme {
        const char* key;      ///< "ink-dark", "ember-dark", "solace-hc", ...
        const char* name;     ///< "Ember"
        const char* modeName; ///< "Dark", "Light", "High contrast"
        int mode;             ///< 0 dark, 1 light, 2 high contrast
    };
    static const std::vector<KitTheme>& kitThemes();
    /// The variant called @p key; Ember dark when there is none.
    static NUIThemeProperties createKitTheme(const std::string& key);
    /// Builds a theme from raw kit tokens ({name, 0xRRGGBBAA}); createKitTheme runs on this same path. Tokens the
    /// kit does not state keep their derived values.
    static NUIThemeProperties createThemeFromKitTokens(int mode,
                                                       const std::vector<std::pair<std::string, uint32_t>>& rgbaTokens);
    /// Fills the surface and depth tokens an older preset does not state, from its polarity.
    static void finishDerivedTokens(NUIThemeProperties& theme);
    /// Fills the selection family (selectedText ... playhead) from primary, selected, secondary and the surfaces.
    static void deriveSelectionFamily(NUIThemeProperties& theme);
};

// ---------------------------------------------------------------------------
// Plugin-editor chrome helpers (polarity-aware neutrals)
// ---------------------------------------------------------------------------

/** True when the active theme is light (lights-on). */
inline bool editorLightUi() {
    const auto& bg = NUIThemeManager::getInstance().getCurrentTheme().backgroundPrimary;
    return (0.2126f * bg.r + 0.7152f * bg.g + 0.0722f * bg.b) >= 0.5f;
}

/**
 * The active dark theme's surface tint, as per-channel gains around 1.0.
 * A neutral theme returns exactly (1, 1, 1); Ember's warm black returns
 * gains that lean red. Editors multiply their tuned grays by it, so their
 * surfaces carry the theme's temperature instead of a fixed cool gray.
 */
inline NUIColor editorThemeTint() {
    const auto& bg = NUIThemeManager::getInstance().getCurrentTheme().backgroundPrimary;
    const float mean = (bg.r + bg.g + bg.b) / 3.0f;
    if (mean <= 0.0001f) return NUIColor(1.0f, 1.0f, 1.0f, 1.0f);
    return NUIColor(bg.r / mean, bg.g / mean, bg.b / mean, 1.0f);
}

/**
 * Map a plugin editor's dark neutral gray onto the active theme.
 * Dark themes keep the gray's lightness and take the theme's tint (a neutral
 * theme gets the gray back bit-for-bit); light themes mirror it onto the
 * light-surface ramp, preserving the raised/recessed ordering (lighter = more
 * raised).
 */
inline NUIColor editorNeutral(float darkGray, float alpha = 1.0f) {
    if (!editorLightUi()) {
        const NUIColor tint = editorThemeTint();
        return NUIColor(std::min(darkGray * tint.r, 1.0f), std::min(darkGray * tint.g, 1.0f),
                        std::min(darkGray * tint.b, 1.0f), alpha);
    }
    const float g = std::min(0.905f + darkGray * 0.38f, 0.985f);
    return NUIColor(g, g, g, alpha);
}

/** Color variant. The editors' tuned near-blacks were tinted cool for the old
    blue-black theme; both polarities now keep only their lightness, and dark
    themes re-tint it with the active theme's surface temperature. */
inline NUIColor editorNeutral(const NUIColor& dark) {
    const float luma = 0.2126f * dark.r + 0.7152f * dark.g + 0.0722f * dark.b;
    if (!editorLightUi()) return editorNeutral(luma, dark.a);
    const float g = std::min(0.905f + luma * 0.38f, 0.985f);
    return NUIColor(g, g, g, dark.a);
}

/** True when the active theme's `selected` is a solid fill (Ink: the lit primary) rather than a thin wash. */
inline bool selectedIsSolid() {
    return NUIThemeManager::getInstance().getCurrentTheme().selected.a >= 0.9f;
}

/** The label colour for text drawn on a `selected` fill: textOnPrimary when the selection is solid, else `normal`
    (a wash leaves the surface dark enough for the ordinary text colour). Draw the fill first, then the label. */
inline NUIColor labelOnSelected(const NUIColor& normal) {
    return selectedIsSolid() ? NUIThemeManager::getInstance().getCurrentTheme().textOnPrimary : normal;
}

/** The active theme's text ink — replaces hardcoded white overlays/labels. */
inline NUIColor editorInk(float alpha = 1.0f) {
    return NUIThemeManager::getInstance().getCurrentTheme().textPrimary.withAlpha(alpha);
}

} // namespace AestraUI

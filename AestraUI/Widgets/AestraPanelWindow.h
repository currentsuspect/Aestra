// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIComponent.h"
#include "NUITypes.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace Aestra {
namespace Audio {
class IPluginInstance;
}
} // namespace Aestra

namespace AestraUI {

// Forward declaration
class NUIPlatformBridge;
class PluginEditRecorder;

// ---------------------------------------------------------------------------
// Shared modal-dialog chrome
//
// AestraPanelWindow below is the DAW's panel chrome, but it is a base class: a
// surface that owns dragging, content clipping and a close button, which the
// plugin editors inherit. The modal dialogs (Save Changes, Recovery, Export,
// Settings) cannot inherit it without giving up their own layout and modality,
// and every one of them had therefore grown its own idea of what an Aestra
// panel looks like — Settings open-coded a passable copy, Recovery drew a
// centred 20px bold heading inside a plain card with no title bar at all.
//
// These two functions are the same chrome as a free painter, so a dialog gets
// the title-bar language by calling one function instead of by inheriting a
// component it is not. Constants live once, here, alongside the class that uses
// them (spec 2 §5).
// ---------------------------------------------------------------------------

/** @brief What the shared chrome needs to know about a dialog. */
struct DialogChrome {
    /** @brief The dialog surface, in global coordinates. */
    NUIRect panel;
    /** @brief Title-bar text. Rendered in the panel title style, not as a heading. */
    std::string title;
    /** @brief Draw the close affordance and reserve its slot. */
    bool showClose = true;
    /** @brief Pointer is over the close button. */
    bool closeHovered = false;
};

/**
 * @brief Paint a dialog's surface and title bar.
 * @return The content rect below the title bar, for the caller to lay out into.
 */
NUIRect drawDialogChrome(NUIRenderer& renderer, const DialogChrome& chrome);

/** @brief The close button's rect for a dialog surface — hit testing and hover. */
NUIRect dialogCloseButtonRect(const NUIRect& panel);

/**
 * @brief Something a panel draws in its title bar and may float over its content: the preset bar (FD-72).
 *
 * The panel gives it the title bar after the title text, routes the pointer to it first, and draws its overlay
 * last so a popover sits above the editor's own controls.
 */
class PanelTitleAccessory {
public:
    virtual ~PanelTitleAccessory() = default;
    virtual void render(NUIRenderer& renderer, const NUIRect& titleBar) = 0;
    virtual void renderOverlay(NUIRenderer& renderer, const NUIRect& window) = 0;
    virtual bool onMouseEvent(const NUIMouseEvent& event) = 0;
    virtual bool onKeyEvent(const NUIKeyEvent& event) = 0;
    /// True while a popover is open: keys go here before the app's shortcuts.
    virtual bool wantsKeys() const = 0;
    /// Narrower title bars do not show it.
    virtual float minimumWidth() const = 0;
    /// Per-frame update; return true to request a repaint of the window.
    virtual bool onUpdate(double /*deltaTime*/) { return false; }
    /// True when the panel gives it a second header row of its own (the two-row header, FD-73) instead of the
    /// title bar's free space. render() then gets that row.
    virtual void setHeaderMode(bool /*twoRow*/) {}
};

/**
 * @brief Unified panel chrome for all child windows (plugin editors, Settings, etc.).
 *
 * Renders a 32 px title bar with:
 *   - background: --color-background-primary
 *   - bottom border: 0.5 px solid --color-border-tertiary
 *   - title: 12 px, weight 500, --color-text-secondary, uppercase, left-aligned x=12
 *   - optional close button (right-aligned x=width-28)
 *   - optional badge pill (right of title)
 *
 * Derived classes override drawContent() to render inside the content area below the bar.
 */
class AestraPanelWindow : public NUIComponent {
public:
    bool occludesNativeWindows() const override { return true; } // an opaque panel: a plugin editor's window hides behind it
    AestraPanelWindow();

    void onRender(NUIRenderer& renderer) override;
    void onThemeChanged(const NUIThemeProperties& theme) override { cacheThemeColors(); NUIComponent::onThemeChanged(theme); }
    bool onMouseEvent(const NUIMouseEvent& event) override;
    /// Typed characters arrive at the focused component only; while the preset bar has a popover open the panel
    /// holds focus and hands them on.
    bool onKeyEvent(const NUIKeyEvent& event) override;

    void setPanelTitle(const std::string& title);
    /// Puts an accessory (the preset bar) in the title bar; nullptr removes it.
    void setTitleAccessory(std::shared_ptr<PanelTitleAccessory> accessory);
    PanelTitleAccessory* titleAccessory() const { return m_accessory.get(); }
    /// Keys for the accessory while its popover is open; false when it does not want them.
    bool routeKeyToAccessory(const NUIKeyEvent& event);
    void setBadgeText(const std::string& text);   // empty = no badge
    /// The two-row header (FD-73): row one is the title, the context text and close; row two belongs to the
    /// accessory (preset controls, menu, power). Plugin editors turn it on; every other panel keeps one row.
    void setTwoRowHeader(bool twoRow);
    /// Undo for the plugin this window edits: one step per gesture.
    void setEditRecorder(std::shared_ptr<PluginEditRecorder> recorder) { m_editRecorder = std::move(recorder); }
    PluginEditRecorder* editRecorder() const { return m_editRecorder.get(); }
    bool hasTwoRowHeader() const { return m_twoRowHeader; }
    /// Where the plugin sits ("Channel 1 · Insert 1"), drawn after the title in the two-row header.
    void setPanelContext(const std::string& text);
    /// Height of everything above the content: 32 px, or 64 px with the two-row header.
    float headerHeight() const { return m_twoRowHeader ? 2.0f * TITLE_BAR_H : TITLE_BAR_H; }
    void setOnClose(std::function<void()> callback) { m_onClose = std::move(callback); }
    /// The live panel whose bounds contain @p p, if any (AESTRA_INPUT_TRACE: was a press inside a panel?).
    static const AestraPanelWindow* panelContaining(const NUIPoint& p);
    /// Whether a press at @p p belongs to this panel for the close-on-outside-click rule (default: inside its bounds).
    virtual bool isInsideForOutsideClick(const NUIPoint& p) const { return getBounds().contains(p); }
    /// A press there leaves every effect window open: play, stop and record are used with a knob on screen.
    static void setUsedBeside(std::function<bool(const NUIPoint&)> where) { usedBeside() = std::move(where); }
    void setCloseOnOutsideClick(bool close) { m_closeOnOutsideClick = close; }
    /// Closes it as a press outside would, unless the producer keeps it open.
    void closeUnlessKept() { if (m_closeOnOutsideClick && m_onClose) m_onClose(); }
    bool closesOnOutsideClick() const { return m_closeOnOutsideClick; }
    // SPEC 3 section 1.1: a docked panel is locked where it is; a right-click on the title bar asks for its menu.
    void setLocked(bool locked) { m_locked = locked; }
    bool isLocked() const { return m_locked; }
    void setOnMenuRequested(std::function<void(const NUIPoint&)> callback) { m_onMenuRequested = std::move(callback); }
    bool isDraggingWindow() const { return m_isDraggingWindow; }
    /// The pointer's position while it is over the window, for hover states; nullptr once it has left.
    const NUIPoint* hoverPoint() const { return m_hoverIn ? &m_hoverPos : nullptr; }

    // Derived classes render here; rect is the global content area (below title bar)
    virtual void drawContent(NUIRenderer& renderer, const NUIRect& contentRect) {}

    // Drawn last and unclipped, over the header too: for a menu that opens from a control (a dropdown).
    virtual void drawOverlay(NUIRenderer& renderer) {}

    // Called when a title-bar drag ends (before m_isDraggingWindow is cleared)
    virtual void onDragEnd() {}

    // Fired alongside onDragEnd when a title-bar drag ends. The plugin-editor
    // position persistence (V8-C14 step 5b) hooks here to capture the dropped
    // position; inert for every other AestraPanelWindow user.
    void setOnWindowDragEnd(std::function<void()> callback) { m_onWindowDragEnd = std::move(callback); }

    // Helpers
    static constexpr float TITLE_BAR_H = 32.0f;
    static constexpr float kRadius = 0.0f; // sharp corners, as in the FD-73 mock
    NUIRect getContentRect() const;
    bool hitTestCloseButton(float x, float y) const;
    bool hitTestTitleBar(float x, float y) const;

    // Consume any mouse event that lands inside the panel bounds. A floating
    // editor is opaque to the mouse over its own area: a click on empty panel
    // space (hitting no control) must NOT fall through to widgets behind it,
    // which would otherwise both act on the click-through and dismiss the
    // editor. Subclasses call this as their onMouseEvent fall-through, after
    // all interactive controls have had a chance to consume the event.
    bool consumeInsideBounds(const NUIMouseEvent& event) const { return getBounds().contains(event.position); }

    void setEnforceParentBounds(bool enforce) { m_enforceParentBounds = enforce; }
    void enforceBoundsInParent(float safeMargin = 14.0f);

    // Platform bridge access for cursor capture (rotary knobs, etc.)
    virtual void setPlatformBridge(NUIPlatformBridge* bridge);
    NUIPlatformBridge* getPlatformBridge() const { return m_platformBridge; }

    void onUpdate(double deltaTime) override;

    ~AestraPanelWindow() override; // cancels an active knob capture (see .cpp)

protected:
    // Shared infinite-drag capture for editor knobs. Continuous parameter
    // knobs call beginKnobCapture() on press (hides + confines + routes here)
    // and endKnobCapture() on release (restores the cursor at the knob
    // center). During the drag, read the vertical delta from event.delta.y
    // (service-owned; do NOT read absolute cursor position). No-op when no
    // platform bridge is attached.
    void beginKnobCapture(const NUIPoint& knobCenter, const NUIPoint& grabPos);
    void endKnobCapture();
    // Center the active capture will restore to.
    NUIPoint m_captureKnobCenter;

    // Normalized vertical step for a knob drag during capture (up = positive).
    // rangePx = pixels of travel for the full 0..1 range. Scaled down while
    // Shift is held — opt-in fine/precision drag; the default (unmodified)
    // feel is unchanged. Add to the current value each drag frame.
    float knobDragStep(const NUIMouseEvent& event, float rangePx) const;

    // One continuous knob an editor hands to handleKnobDrag(): where it is, and
    // which parameter it moves.
    struct KnobTarget {
        NUIRect rect;
        uint32_t paramId = 0;
    };

    // The whole knob interaction in one call, so editors stop repeating it:
    //   - press on a target: begins a capture drag on that parameter
    //   - motion while dragging: steps the value by knobDragStep(), clamped to
    //     0..1, through @p set, and marks the editor dirty
    //   - release while dragging: ends the capture
    // Returns true when the event was consumed. Call it where the editor used to
    // test its own knob rects, after any control that must win a press first.
    // @p get / @p set read and write a normalised parameter value.
    bool handleKnobDrag(const NUIMouseEvent& event, const KnobTarget* targets, size_t count, float rangePx,
                        const std::function<float(uint32_t)>& get, const std::function<void(uint32_t, float)>& set);
    // The parameter being dragged, or -1. Read-only for subclasses that draw a
    // drag highlight; handleKnobDrag() owns it.
    int knobDragParam() const { return m_knobDragParam; }

public:
    /// The plugin whose knobs this window shows, so a double-click on a knob can put it back to the plugin's default.
    /// Asks for a knob's own menu (automate, reset): the parameter and where the pointer is.
    void setOnKnobMenu(std::function<void(uint32_t, const NUIPoint&)> callback) { m_onKnobMenu = std::move(callback); }
    /// Told every frame which knobs are in the hand and where each stood before it (SPEC-033 KA-2); an empty list when they
    /// are let go. Answers whether the moves are being recorded.
    using KnobsHeld = std::function<bool(const std::vector<std::pair<uint32_t, float>>&, double deltaTime)>;
    void setOnKnobsHeld(KnobsHeld callback) { m_onKnobsHeld = std::move(callback); }
    void setKnobDefaultsFrom(std::weak_ptr<Aestra::Audio::IPluginInstance> plugin) { m_knobPlugin = std::move(plugin); }

protected:
    /// A right press on the control in @p rect opens its menu. False when it is something else, or nobody made a menu.
    bool knobMenuAt(const NUIMouseEvent& event, const NUIRect& rect, uint32_t param) const {
        if (!m_onKnobMenu || !event.pressed || event.button != NUIMouseButton::Right || !rect.contains(event.position)) return false;
        m_onKnobMenu(param, event.position);
        return true;
    }

    /// The parameters the pointer is dragging now. An editor with controls of its own adds them.
    virtual std::vector<uint32_t> knobsInHand() const {
        return m_knobDragParam >= 0 ? std::vector<uint32_t>{static_cast<uint32_t>(m_knobDragParam)} : std::vector<uint32_t>{};
    }
    void reportKnobsHeld(double deltaTime);

    static std::function<bool(const NUIPoint&)>& usedBeside() {
        static std::function<bool(const NUIPoint&)> where;
        return where;
    }

    KnobsHeld m_onKnobsHeld;
    std::vector<std::pair<uint32_t, float>> m_knobsHeld;
    bool m_knobsRecording = false;
    std::function<void(uint32_t, const NUIPoint&)> m_onKnobMenu;
    std::weak_ptr<Aestra::Audio::IPluginInstance> m_knobPlugin;

    int m_knobDragParam = -1;

    // Window dragging from title bar
    bool m_isDraggingWindow = false;
    NUIPoint m_dragStartPos;
    NUIPoint m_windowStartPos;

    bool m_enforceParentBounds = false;
    bool m_userPositioned = false;
    bool m_haveParentSnapshot = false;
    NUIRect m_lastParentBounds;

    // Platform bridge for cursor capture
    NUIPlatformBridge* m_platformBridge = nullptr;

private:
    void cacheThemeColors();
    void drawTitleBar(NUIRenderer& renderer);
    void drawTwoRowHeader(NUIRenderer& renderer);

    std::string m_title;
    std::string m_badgeText;
    NUIPoint m_hoverPos;
    bool m_hoverIn = false;
    std::string m_contextText;
    bool m_twoRowHeader = false;
    std::shared_ptr<PanelTitleAccessory> m_accessory;
    std::shared_ptr<PluginEditRecorder> m_editRecorder; ///< after the accessory: it asks the preset bar before it goes
    std::function<void()> m_onClose;
    std::function<void()> m_onWindowDragEnd;
    bool m_closeOnOutsideClick = true;
    bool m_locked = false;
    std::function<void(const NUIPoint&)> m_onMenuRequested;
    bool m_closeHovered = false;
    bool m_closePressed = false;

    NUIColor m_bg;
    NUIColor m_border;
    NUIColor m_textSecondary;
    NUIColor m_textTertiary;
    NUIColor m_closeHover;
    NUIColor m_closeActive;
};

} // namespace AestraUI

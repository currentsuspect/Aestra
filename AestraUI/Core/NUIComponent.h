// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUITypes.h"
#include "NUIDirtyRegion.h"
#include <initializer_list>
#include <vector>
#include <memory>
#include <string>

namespace AestraUI {

class NUIRenderer;
class NUITheme;
struct NUIThemeProperties;
class NUIFont;

/**
 * Render layers for proper Z-order management
 */
enum class NUILayer {
    Background = 0,
    Content = 1,
    Overlay = 2,
    Dropdown = 3,
    Tooltip = 4,
    Modal = 5
};

/**
 * Global Tooltip State
 */
struct TooltipState {
    std::string text;
    NUIPoint position;  ///< The point anchor as given; for a rect anchor, its bottom-left.
    NUIRect anchor;     ///< What the tooltip must not cover: the control, or the pointer's clearance box.
    const void* owner = nullptr;
    bool active = false;
    bool immediate = false;
    bool forced = false;  ///< A live readout (force=true): exempt from gesture dismissal.
    float alpha = 0.0f;
    float delayTimer = 0.0f;
    float dismissGraceTimer = 0.0f;
};

/**
 * Base class for all UI components in the Aestra UI framework.
 */
class NUIComponent : public std::enable_shared_from_this<NUIComponent> {
public:
    NUIComponent();
    virtual ~NUIComponent();
    
    // Lifecycle
    virtual void onRender(NUIRenderer& renderer);
    /**
     * @brief Draw this component's open popup in the root overlay pass.
     *
     * The root runs the pass after the whole tree (see
     * renderChildrenWithPopupOverlay), with the clip reset to the full window,
     * so an open list draws above every panel instead of being covered by a
     * later sibling of one of its ancestors. Only components registered via
     * setPopupOverlayOpen are called. During the tree pass itself the pass
     * flag is up (popupOverlayPassActive), so widgets skip their inline popup
     * draw; renders that never start at a root (offscreen caches, standalone
     * tests) keep the inline behaviour.
     */
    virtual void renderPopupOverlay(NUIRenderer& renderer) {}
    /// Screen bounds of the open popup for root input routing; empty = the
    /// component's popup takes no priority input (or none is open).
    virtual NUIRect popupOverlayBounds() const { return {}; }
    virtual void onUpdate(double deltaTime);
    virtual void onResize(int width, int height);
    
    // Event Handling
    virtual bool onMouseEvent(const NUIMouseEvent& event);
    virtual bool onKeyEvent(const NUIKeyEvent& event);
    virtual void onFocusGained();
    virtual void onFocusLost();
    virtual void onMouseEnter();
    virtual void onMouseLeave();
    
    // Layout & Bounds
    void setBounds(float x, float y, float width, float height);
    void setBounds(const NUIRect& bounds);
    /// Window-absolute (V8-X2b Window space): components render and hit-test at bounds_ as-is.
    /// There is no separate "global" rect; getGlobalBounds(), localToGlobal() and globalToLocal()
    /// added every ancestor's origin on top of it and were removed in phase 6b.
    NUIRect getBounds() const { return bounds_; }
    
    void setPosition(float x, float y);
    NUIPoint getPosition() const { return {bounds_.x, bounds_.y}; }
    
    void setSize(float width, float height);
    NUISize getSize() const { return {bounds_.width, bounds_.height}; }
    
    float getX() const { return bounds_.x; }
    float getY() const { return bounds_.y; }
    float getWidth() const { return bounds_.width; }
    float getHeight() const { return bounds_.height; }
    
    // Hierarchy
    void addChild(std::shared_ptr<NUIComponent> child);
    void removeChild(std::shared_ptr<NUIComponent> child);
    void removeAllChildren();

    // Canonical mouse-event entry point. All platform/app dispatch must use this
    // rather than calling onMouseEvent() directly so hierarchy mutations are
    // deferred until the full component traversal unwinds.
    static bool dispatchMouseEvent(NUIComponent* target, const NUIMouseEvent& event);
    /// Deepest component that took the press now held (AESTRA_INPUT_TRACE reads it right after a press dispatch).
    static const NUIComponent* heldPressOwner() { return s_pressOwner; }

    // Canonical key-event entry point. Same deferral contract as the mouse
    // path: a key handler may close/destroy its own popup (mixer insert
    // dropdown Enter/Escape), which must not run while dispatch is in flight.
    static bool dispatchKeyEvent(NUIComponent* target, const NUIKeyEvent& event);

    // Low-level nestable guard retained for code that brackets a larger custom
    // dispatch. Prefer dispatchMouseEvent() for a single target.
    static void beginEventDispatch();
    static void endEventDispatch();

    /**
     * @brief Moves this component to the top of its parent's children list (rendered last, receives events first)
     */
    void bringToFront(); 

    /**
     * @brief bringToFront() for a deliberate open. Inside an event dispatch it runs after every ordinary raise
     *        queued by that same event, so a panel that merely saw the click (e.g. a maximized panel under the
     *        menu item that opened another) cannot jump back in front of the one just opened.
     */
    void bringToFrontPriority();
    
    /// An opaque panel that a plugin editor's own window must not draw over. That window is a real X window, so it always
    /// paints above anything Aestra draws; a panel raised over an editor therefore has to hide it (see NativeWindowOcclusion.h).
    /// False for layers and controls.
    virtual bool occludesNativeWindows() const { return false; }

    /// A child marked always-on-top stays last among its siblings: raising or adding another sibling never puts that one over it.
    /// The plugin editors' layer uses it, because an editor's own window is a real X window that always paints over Aestra, so
    /// nothing Aestra draws may ever sit over an editor's frame.
    void setAlwaysOnTop(bool onTop) { alwaysOnTop_ = onTop; }
    bool isAlwaysOnTop() const { return alwaysOnTop_; }

    NUIComponent* getParent() const { return parent_; }
    const std::vector<std::shared_ptr<NUIComponent>>& getChildren() const { return children_; }
    
    std::shared_ptr<NUIComponent> findChildById(const std::string& id);
    
    // State
    void setVisible(bool visible);
    bool isVisible() const { return visible_; }
    
    void setEnabled(bool enabled);
    bool isEnabled() const { return enabled_; }
    
    void setFocused(bool focused);
    bool isFocused() const { return focused_; }

    // Drag-and-drop target eligibility only — NOT mouse dispatch.
    //
    // isComponentEligibleForDragTarget() (NUIDragDrop.cpp) walks the ancestor
    // chain and rejects a drop target if any node has this cleared. Mouse event
    // routing never consults it: onMouseEvent() gates on visible_/enabled_, and
    // the parent-side filter added in #674 gates on isVisible(). The name reads
    // like a general hit-testing switch, which is misleading in both directions —
    // clearing it does not make a component click-through, and setting it does not
    // make one clickable. UIRoutingMap's constructor used to call the setter with
    // `true`, its own default, evidently expecting some effect; that no-op is gone.
    //
    // Nothing in the tree currently clears it, so the drag-eligibility check above
    // is inert today. Left in place because it is a functioning hook with a real
    // consumer, not dead code (#672 checklist: decided keep, on that evidence).
    void setHitTestVisible(bool visible) { hitTestVisible_ = visible; }
    bool isHitTestVisible() const { return hitTestVisible_; }

    // Drag-and-drop occlusion only: a layer that paints nothing of its own (OverlayLayer, the status toast).
    // NUIDragDropManager picks the drop target under the topmost thing at the pointer and looks through these.
    void setDropPassThrough(bool passThrough) { dropPassThrough_ = passThrough; }
    bool isDropPassThrough() const { return dropPassThrough_; }
    /// Whether a drop at @p position goes to what is behind this. A panel showing only a part of itself says no there.
    virtual bool letsDropThroughAt(const NUIPoint& /*position*/) const { return dropPassThrough_; }

    static NUIComponent* getFocusedComponent();
    static void clearFocusedComponent();
    
    void setHovered(bool hovered);
    bool isHovered() const { return hovered_; }
    
    void setId(const std::string& id) { id_ = id; }
    std::string getId() const { return id_; }
    
    void setLayer(NUILayer layer) { layer_ = layer; }
    NUILayer getLayer() const { return layer_; }
    
    // Rendering State
    void setDirty(bool dirty = true);
    bool isDirty() const { return dirty_; }
    void repaint() { setDirty(true); }
    /// Invalidate only a region inside this widget (widget-local coordinates): the renderer redraws that rectangle,
    /// not the whole widget (SPEC-028). Also sets the dirty bit, like repaint().
    void repaint(const NUIRect& localRegion);
    /// Pixels this widget paints outside its bounds (a shadow, a glow, a stroke): every invalidation widens by this.
    void setInvalidationMargin(float pixels) { invalidationMargin_ = pixels > 0.0f ? pixels : 0.0f; }
    float getInvalidationMargin() const { return invalidationMargin_; }
    /// What changed on screen since the frame last consumed it (window space; this thread). The run loop clears it
    /// when it starts a frame; an invalidation made off the UI thread cannot be located and shows up as a dirty root
    /// with an empty region, which the renderer must read as "the whole window".
    static NUIDirtyRegion& frameDirtyRegion();
    
    void setOpacity(float opacity);
    float getOpacity() const { return opacity_; }
    
    // Theme
    void setTheme(std::shared_ptr<NUITheme> theme);
    std::shared_ptr<NUITheme> getTheme() const;
    /** Refresh cached theme state, then propagate the change to descendants. */
    virtual void onThemeChanged(const NUIThemeProperties& theme);
    
    // Callbacks
    NUIMouseCallback onMouseDown;
    NUIMouseCallback onMouseUp;
    NUIMouseCallback onMouseMove;
    NUIMouseCallback onMouseWheel;
    NUIKeyCallback onKeyDown;
    NUIKeyCallback onKeyUp;
    
protected:
    void keepAlwaysOnTopLast();
    void renderChildren(NUIRenderer& renderer);
    /// Render the children, then run the popup overlay pass. The root's
    /// onRender calls this so open popups draw above the whole tree.
    void renderChildrenWithPopupOverlay(NUIRenderer& renderer);
    /// True while a root is rendering its tree with an overlay pass to
    /// follow: popup widgets must not draw their lists inline now.
    static bool popupOverlayPassActive();
    /// Draw every registered open popup (registration order), clip cleared
    /// to the full window before each. Called by the root after its tree.
    static void renderOpenPopupOverlays(NUIRenderer& renderer, const NUIRect& viewport);
    void updateChildren(double deltaTime);
    bool containsPoint(const NUIPoint& point) const;
    std::shared_ptr<NUIComponent> findChildAt(const NUIPoint& point);
    
private:
    NUIRect bounds_;
    NUIComponent* parent_ = nullptr;
    std::vector<std::shared_ptr<NUIComponent>> children_;
    
    std::string id_;
    bool visible_ = true;
    bool enabled_ = true;
    bool focused_ = false;
    bool hovered_ = false;
    float invalidationMargin_ = 0.0f;
    bool dirty_ = true;
    float opacity_ = 1.0f;
    bool hitTestVisible_ = true;
    bool alwaysOnTop_ = false;
    bool dropPassThrough_ = false;
    NUILayer layer_ = NUILayer::Content;
    
    std::string tooltipText_;
    /** This component's global bounds: what its own tooltip must not cover. */
    NUIRect globalTooltipAnchor() const;
    /** True if @p candidate is this component or any descendant (tooltip owners are raw pointers). */
protected:
    virtual bool subtreeContains(const void* candidate) const;
private:
    void forgetHover(const void* owner); ///< @p owner, somewhere in here, enters again on the next move over it
    
    // Static Global Tooltip State
    static TooltipState s_tooltipState;
    static std::vector<const void*> s_openPopups; ///< Dropdowns, menus and pickers open now (setPopupOpen).
    static std::vector<NUIComponent*> s_popupOverlayOwners; ///< Typed subset of s_openPopups whose popups draw in the root overlay pass.
    static bool s_popupOverlayPassActive; ///< A root render is running its tree ahead of the overlay pass.
    static bool s_popupOverlayPaintSuspended; ///< A modal above the tree is up: registered popups stay painted underneath it.
    static bool s_cursorCaptureActive;
    static unsigned s_pointerButtonsHeld; ///< One bit per NUIMouseButton currently down.
    // Press ownership (2026-11-08): who took the press hears its release, wherever it lands. See dispatchMouseEvent.
    static NUIComponent* s_pressOwner;      ///< Deepest component that took the held press; cleared on release.
    static NUIMouseButton s_pressOwnerButton;
    static NUIComponent* s_eventClaimer;    ///< Deepest component that took the event being dispatched.
    static void noteEventClaimer(NUIComponent* claimer) {
        if (!s_eventClaimer) s_eventClaimer = claimer;
    }
    
    std::shared_ptr<NUITheme> theme_;
    
public:
    // Tooltips
    void setTooltip(const std::string& text);
    std::string getTooltip() const { return tooltipText_; }
    
    // Global Tooltip Management
    /**
     * @brief Show the one app-level tooltip (SPEC 3 §1.3).
     *
     * Policy, the same everywhere: it sits BELOW its anchor, left-aligned, and flips above only
     * where the viewport has no room below, so it never covers the control it explains. A hover
     * tooltip waits ~0.45s; moving to another control while one is showing hands off at once.
     * A press, a drag (any held button), a scroll, a cursor capture or hiding the owner's panel
     * dismisses it. @p force (a live value readout during a drag) bypasses delay and suppression.
     *
     * The rect overload anchors to a control's global bounds; prefer it. The point overload is
     * for pointer-following readouts and keeps a pointer-sized clearance below the point.
     */
    static void showRemoteTooltip(const std::string& text, const NUIRect& anchor, const void* owner = nullptr,
                                  bool force = false);
    static void showRemoteTooltip(const std::string& text, const NUIPoint& position, const void* owner = nullptr, bool force = false);
    static void hideRemoteTooltip(const void* owner = nullptr);
    void hideHintsWithin(); ///< the hint on screen, if this control or anything inside it put it there
    /// A part of a component and what to say about it: "Name", "Name (key)" or "Name\nhow to use it".
    struct Hint {
        NUIRect area; ///< in the coordinates of the event
        const char* text;
    };
    /// For a component that draws several controls itself: call it with every mouse event. Shows the hint of the first
    /// area under the pointer, and takes this component's own hint away when there is none.
    void showHints(const NUIMouseEvent& event, std::initializer_list<Hint> hints) { showHints(event, hints.begin(), hints.size()); }
    void showHints(const NUIMouseEvent& event, const std::vector<Hint>& hints) { showHints(event, hints.data(), hints.size()); }
    void showHints(const NUIMouseEvent& event, const Hint* hints, size_t count);
    /**
     * @brief A dropdown, menu or picker tells the tooltip system it is open (or closed).
     *
     * While any popup is open, hover tooltips stay down: the controls under or beside a popup are not what the
     * user is looking at, and a tooltip drawn from them landed on top of the popup. Opening one dismisses the
     * tooltip on screen. Forced readouts (a drag's live value) still show. A destroyed popup is forgotten.
     */
    static void setPopupOpen(const void* popup, bool open);
    /**
     * @brief Like setPopupOpen, plus register the component for the root
     * popup overlay pass: its renderPopupOverlay runs after the whole tree
     * and its popupOverlayBounds takes input priority while open.
     *
     * The overlay registry is typed (NUIComponent*) because the pass calls
     * virtuals on its owners; s_openPopups stays const void* because tooltip
     * suppression also takes non-component tokens. Forgetting is automatic:
     * the destructor unregisters.
     */
    static void setPopupOverlayOpen(NUIComponent* popup, bool open);
    /// Suspend/resume overlay painting (registration and input routing are
    /// unaffected). The window manager sets this each frame from the
    /// confirmation dialog's visibility: the overlay pass runs after the
    /// whole tree, so without suspension an open picker would paint over
    /// the confirmation. Tooltips already behave this way around modals.
    static void setPopupOverlayPaintSuspended(bool suspended);
    static bool isAnyPopupOpen();
    static void renderGlobalTooltip(NUIRenderer& renderer, const NUIRect& viewport = {});
    /// A tooltip's label and its trailing shortcut, split from "Name (F6)". The key is empty when there is none.
    struct TooltipParts {
        std::string label;
        std::string key;
    };
    static TooltipParts splitTooltipShortcut(const std::string& text);
    static void updateGlobalTooltip(double deltaTime);
    static NUIRect calculateTooltipBounds(const NUIRect& anchor, const NUISize& tooltipSize,
                                          const NUIRect& viewport);
    static NUIRect calculateTooltipBounds(const NUIPoint& anchor, const NUISize& tooltipSize,
                                          const NUIRect& viewport);
    /** @brief The box a point anchor keeps clear: the pointer glyph below the hotspot. */
    static NUIRect pointerTooltipAnchor(const NUIPoint& point);
    /** @brief Pointer gestures seen by dispatchMouseEvent: a press or scroll dismisses the tooltip. */
    static void notePointerGesture(const NUIMouseEvent& event);
    /** @brief Forget a held button (window focus lost: its release may never arrive). */
    static void resetPointerGestureState() {
        s_pointerButtonsHeld = 0;
        s_pressOwner = nullptr;
    }
    static bool isPointerButtonHeld() { return s_pointerButtonsHeld != 0; }
    /** @brief After a scroll has been dispatched: a hover tooltip its target re-showed goes too. */
    static void dismissHoverTooltipAfterScroll();
    static const TooltipState& getGlobalTooltipState() { return s_tooltipState; }
    static void setCursorCaptureActive(bool active);
    static bool isCursorCaptureActive() { return s_cursorCaptureActive; }

};

} // namespace AestraUI

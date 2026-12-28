// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "NUIComponent.h"
#include "NUIPerfProbe.h"
#include "NUITheme.h"
#include "NUIThemeSystem.h"
#include "NUIRenderer.h"
#include "NUIDepth.h"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <utility>
#include <vector>

// Forward declare NUIRenderer to avoid dependency
namespace AestraUI {
    class NUIRenderer;
}

namespace AestraUI {

namespace {
    NUIComponent* g_focusedComponent = nullptr;
}

// Define static tooltip state
TooltipState NUIComponent::s_tooltipState;
std::vector<const void*> NUIComponent::s_openPopups;
std::vector<NUIComponent*> NUIComponent::s_popupOverlayOwners;
bool NUIComponent::s_popupOverlayPassActive = false;
bool NUIComponent::s_popupOverlayPaintSuspended = false;
bool NUIComponent::s_cursorCaptureActive = false;
NUIComponent* NUIComponent::s_pressOwner = nullptr;
NUIMouseButton NUIComponent::s_pressOwnerButton = NUIMouseButton::None;
NUIComponent* NUIComponent::s_eventClaimer = nullptr;
unsigned NUIComponent::s_pointerButtonsHeld = 0;



NUIComponent::NUIComponent() {
}

NUIComponent::~NUIComponent() {
    hideRemoteTooltip(this);
    setPopupOpen(this, false);
    const auto overlayIt = std::find(s_popupOverlayOwners.begin(), s_popupOverlayOwners.end(), this);
    if (overlayIt != s_popupOverlayOwners.end())
        s_popupOverlayOwners.erase(overlayIt);
    // Children are still attached here, so a whole subtree going at once forgets its owner too.
    if (s_pressOwner && subtreeContains(s_pressOwner)) {
        s_pressOwner = nullptr;
    }
    if (s_eventClaimer && subtreeContains(s_eventClaimer)) {
        s_eventClaimer = nullptr;
    }
    if (g_focusedComponent == this) {
        g_focusedComponent = nullptr;
    }
    // Let go of the children before the list destroys them: a child whose destructor detaches
    // a sibling (a track row closing the menu it opened) must not edit this list mid-destruction,
    // which released that sibling twice and corrupted the heap (#994 hunt, Dec 2026).
    for (auto& child : children_) {
        if (child) child->parent_ = nullptr;
    }
}

// ============================================================================
// Lifecycle
// ============================================================================

void NUIComponent::onRender(NUIRenderer& renderer) {
    if (!visible_) return;

    // Skip rendering leaf components that haven't changed
    if (!dirty_ && children_.empty()) return;

    // The parentless component a render starts at is the root: after its
    // tree, open popups draw in the overlay pass (above every panel, outside
    // every ancestor clip). A render that starts mid-tree — an offscreen
    // cache capture, a standalone subtree — is not a root pass: the flag
    // stays down and popup widgets keep their inline draw.
    const bool rootPass = parent_ == nullptr && !s_popupOverlayPassActive;
    if (rootPass)
        s_popupOverlayPassActive = true;

    // Render children
    renderChildren(renderer);

    // Clear dirty flag after rendering
    dirty_ = false;

    if (rootPass) {
        renderOpenPopupOverlays(renderer, bounds_);
        s_popupOverlayPassActive = false;
    }
}

void NUIComponent::onUpdate(double deltaTime) {
    if (!visible_) return;
    
    // Update children
    updateChildren(deltaTime);
}

void NUIComponent::onResize(int width, int height) {
    // setBounds() calls this with its own size truncated to ints. Re-applying that truncated
    // size snapped every fractional-width component to the integer below, inside the same
    // call; the parent then set the fraction again next frame. That flip (146.56 <-> 146) was
    // a real change every frame, so the UI never went idle (SPEC 3 §4). Only an int size that
    // actually differs from ours is a resize.
    if (static_cast<int>(bounds_.width) == width && static_cast<int>(bounds_.height) == height) {
        return;
    }
    setBounds(bounds_.x, bounds_.y, static_cast<float>(width), static_cast<float>(height));
}

// ============================================================================
// Event Handling
// ============================================================================

bool NUIComponent::onMouseEvent(const NUIMouseEvent& event) {
    if (!visible_ || !enabled_) return false;

    // Store original hover state before processing
    bool wasHovered = hovered_;

    // First, let children handle the event (front to back)
    //
    // An invisible child must not be offered ordinary input (#672). The guard
    // on line 71 is NOT sufficient on its own: this loop dispatches VIRTUALLY,
    // so any subclass whose onMouseEvent returns before delegating to this
    // implementation never executes it. That is exactly how a hidden
    // AuditionPanel swallowed Timeline clicks (#671) — it returned true from
    // its own override, and the base guard it would eventually have called was
    // never reached. There are 80+ overrides in this codebase; relying on each
    // one to re-check visibility is how the invariant gets lost.
    //
    // Enforcing it here, in the parent, is the only place an override cannot
    // bypass.
    //
    // Deliberately visibility ONLY. No bounds check belongs here: captured
    // drags, popovers and intentionally extended hit regions all rely on
    // out-of-bounds delivery (TrackUIComponent's trim/clip-drag/fader-capture
    // paths depend on it). Bounds remain each component's own business.
    //
    // Capture exemption: while the cursor is captured, the owning component
    // must keep receiving events even if something hides it mid-drag, or the
    // drag hangs with no terminating release. This framework has no capture-
    // owner registry, so the captured flag on the event is the available
    // signal — during capture the filter is skipped entirely, preserving the
    // pre-existing delivery behaviour for that case.
    const bool cursorCaptureInFlight = event.cursorCaptured;

    const bool idle = event.button == NUIMouseButton::None && !cursorCaptureInFlight && s_pointerButtonsHeld == 0;
    bool hintCovered = false; // a control in front has the hint, whether or not it claims the move
    bool eventHandledByChild = false;
    for (auto it = children_.rbegin(); it != children_.rend(); ++it) {
        if (!cursorCaptureInFlight && !(*it)->isVisible()) {
            continue;  // hidden: not eligible for ordinary input
        }
        const auto child = *it; // its handler may remove it
        const bool claimed = child->onMouseEvent(event);
        // A control that handles the mouse itself never reaches the hover code below, and its hint never showed.
        if (idle) {
            const bool under = child->isVisible() && child->containsPoint(event.position);
            if (!under) hideRemoteTooltip(child.get()); // many panels return early for a pointer outside them
            else if (!child->tooltipText_.empty()) {
                if (!hintCovered && !child->hovered_)
                    showRemoteTooltip(child->tooltipText_, child->globalTooltipAnchor(), child.get());
                hintCovered = true;
            }
        }
        if (claimed) {
            if (idle) // covered by this one
                for (size_t i = 0; i < children_.size(); ++i) {
                    const auto other = children_[i]; // leaving may remove it
                    if (other == child) continue;
                    other->hideHintsWithin();
                    // It never saw the pointer go, and would not show its hint when the pointer comes back.
                    if (other->hovered_ && !other->containsPoint(event.position)) other->setHovered(false);
                }
            noteEventClaimer(child.get()); // the innermost loop to see a claim records it first
            eventHandledByChild = true;
            break;  // Stop at first child that handles the event
        }
    }

    // Handle the event ourselves if no child handled it
    bool eventHandledBySelf = false;
    if (!eventHandledByChild) {
        // Handle callbacks
        if (event.pressed && onMouseDown) {
            onMouseDown(event);
            eventHandledBySelf = true;
        }

        if (event.released && onMouseUp) {
            onMouseUp(event);
            eventHandledBySelf = true;
        }

        if (onMouseMove) {
            onMouseMove(event);
        }

        if (event.wheelDelta != 0.0f && onMouseWheel) {
            onMouseWheel(event);
            eventHandledBySelf = true;
        }
    }

    // Now check hover state AFTER event propagation
    bool isWithinBounds = containsPoint(event.position);
    bool shouldBeHovered = isWithinBounds;

    // Update hover state if it changed
    if (wasHovered != shouldBeHovered && !event.cursorCaptured) {
        setHovered(shouldBeHovered);
    }

    return eventHandledByChild || eventHandledBySelf;
}

bool NUIComponent::onKeyEvent(const NUIKeyEvent& event) {
    if (!visible_ || !enabled_ || !focused_) return false;
    
    // Handle callbacks
    if (event.pressed && onKeyDown) {
        onKeyDown(event);
        return true;
    }
    
    if (event.released && onKeyUp) {
        onKeyUp(event);
        return true;
    }
    
    return false;
}

void NUIComponent::onFocusGained() {
    focused_ = true;
    setDirty();
}

void NUIComponent::onFocusLost() {
    focused_ = false;
    setDirty();
}

void NUIComponent::onMouseEnter() {
    hovered_ = true;

    if (!tooltipText_.empty()) {
        showRemoteTooltip(tooltipText_, globalTooltipAnchor(), this);
    }

    setDirty();
}

void NUIComponent::onMouseLeave() {
    hovered_ = false;
    hideRemoteTooltip(this);

    setDirty();
}

// ============================================================================
// Layout & Bounds
// ============================================================================

void NUIComponent::setBounds(float x, float y, float width, float height) {
    if (bounds_.x != x || bounds_.y != y || 
        bounds_.width != width || bounds_.height != height) {
        frameDirtyRegion().add(expandRect(bounds_, invalidationMargin_)); // where it was: the new bounds follow via setDirty()
        bounds_ = NUIRect(x, y, width, height);
        setDirty();
        onResize(static_cast<int>(width), static_cast<int>(height));
    }
}

void NUIComponent::setBounds(const NUIRect& bounds) {
    setBounds(bounds.x, bounds.y, bounds.width, bounds.height);
}

void NUIComponent::setPosition(float x, float y) {
    setBounds(x, y, bounds_.width, bounds_.height);
}

void NUIComponent::setSize(float width, float height) {
    setBounds(bounds_.x, bounds_.y, width, height);
}

// ============================================================================
// Hierarchy
// ============================================================================

namespace {
// The dispatch guard is a per-thread context: begin/endEventDispatch and the
// hierarchy mutations they bracket all run on the same (UI) thread. Depth
// counts nested dispatches; queued entries preserve mutation order and hold
// strong refs so affected children stay alive until dispatch unwinds.
thread_local int g_eventDispatchDepth = 0;

enum class DeferredHierarchyOperationType { Add, Remove, RemoveAll, BringToFront, BringToFrontPriority };

struct DeferredHierarchyOperation {
    DeferredHierarchyOperationType type;
    NUIComponent* parent;
    std::shared_ptr<NUIComponent> child;
};

thread_local std::vector<DeferredHierarchyOperation> g_deferredHierarchyOperations;
} // namespace

void NUIComponent::addChild(std::shared_ptr<NUIComponent> child) {
    if (!child) return;

    // Adding a popup from a mouse callback can otherwise reallocate the
    // parent's children vector while that same vector is being iterated.
    if (g_eventDispatchDepth > 0) {
        g_deferredHierarchyOperations.push_back({DeferredHierarchyOperationType::Add, this, std::move(child)});
        return;
    }
    
    // Remove from previous parent
    if (child->parent_) {
        child->parent_->removeChild(child);
    }
    
    child->parent_ = this; // Raw pointer is safe because parent owns child (strong ref)
    // No shared_from_this() needed unless we want weak_ptr parent, but here we use raw * for parent back-pointer
    children_.push_back(child);
    keepAlwaysOnTopLast(); // a child added after an always-on-top sibling does not go over it
    
    // Inherit theme if child doesn't have one
    if (!child->theme_ && theme_) {
        child->setTheme(theme_);
    }

    setDirty();
}

bool NUIComponent::dispatchMouseEvent(NUIComponent* target, const NUIMouseEvent& event) {
    if (!target) {
        return false;
    }

    struct DispatchGuard {
        DispatchGuard() { NUIComponent::beginEventDispatch(); }
        ~DispatchGuard() { NUIComponent::endEventDispatch(); }
    } guard;

    notePointerGesture(event);
    // Press ownership. A drag ends on its release, but a release is offered front to back and stops at the first
    // component that takes it: one over a scrollbar, the minimap or a panel never reached the component holding the
    // drag, so the drag stayed live and the cursor stuck (owner, 2026-11-08: "a large class of issue"). Fixing each
    // gesture by hand (#847's marquee, the automation "sticky drag", #1331's minimap) left the rest broken, so the
    // dispatcher remembers who took the press and hands it the release when it went elsewhere.
    const bool outermost = g_eventDispatchDepth == 1;
    const bool tracksOwnership = outermost && (event.pressed || event.released);
    if (tracksOwnership) {
        s_eventClaimer = nullptr;
    }
    // Open popups draw in the root overlay pass above every panel, so they
    // take input first too: a press inside the popup bounds reaches the popup
    // even when a panel sits on top of it (the clip editor's route picker).
    // An outside press is offered to the popup so it can close itself; its
    // answer decides consumption (a dropdown closes and lets the press
    // through to the panel beneath, the modal pickers consume it).
    bool routedToPopup = false;
    if (outermost && !event.cursorCaptured && !s_popupOverlayOwners.empty()) {
        const std::vector<NUIComponent*> owners = s_popupOverlayOwners; // handlers may close popups
        for (auto it = owners.rbegin(); it != owners.rend() && !routedToPopup; ++it) {
            NUIComponent* owner = *it;
            if (!owner)
                continue;
            // Only owners inside the dispatch target's subtree take priority,
            // so a modal dialog dispatched as its own target keeps its
            // presses instead of an unrelated open popup taking them (root
            // dispatch still includes every owner). A parentless owner is
            // eligible only at a parentless root dispatch.
            bool inTarget = false;
            for (const NUIComponent* link = owner; link; link = link->getParent()) {
                if (link == target) {
                    inTarget = true;
                    break;
                }
            }
            if (!inTarget && !(owner->getParent() == nullptr && target->getParent() == nullptr))
                continue;
            bool chainVisible = true;
            for (const NUIComponent* link = owner; link; link = link->getParent()) {
                if (!link->isVisible()) {
                    chainVisible = false;
                    break;
                }
            }
            if (!chainVisible)
                continue;
            const NUIRect bounds = owner->popupOverlayBounds();
            if (bounds.isEmpty())
                continue;
            if (bounds.contains(event.position)) {
                owner->onMouseEvent(event);
                noteEventClaimer(owner);
                routedToPopup = true; // the popup owns this point while it is open
            } else if (event.pressed && owner->onMouseEvent(event)) {
                noteEventClaimer(owner);
                routedToPopup = true;
            }
        }
    }
    // routedToPopup still flows through the press-ownership bookkeeping
    // below, with the popup as claimer, so its release finds it again.
    bool handled = routedToPopup || target->onMouseEvent(event);
    if (tracksOwnership) {
        NUIComponent* claimer = s_eventClaimer ? s_eventClaimer : (handled ? target : nullptr);
        s_eventClaimer = nullptr;
        if (event.pressed) {
            // A second button pressed mid-drag does not take the drag over.
            if (!s_pressOwner || s_pressOwnerButton == event.button) {
                s_pressOwner = claimer;
                s_pressOwnerButton = event.button;
            }
        } else if (s_pressOwner && event.button == s_pressOwnerButton) {
            NUIComponent* owner = s_pressOwner;
            s_pressOwner = nullptr;
            // The owner heard it if the claim was its own or inside it. Any other outcome (someone else took it, or
            // nobody did) may have passed it by, so it hears it now; release handlers end state and are idempotent.
            // The dispatch root itself is never re-offered: that would replay the release to the whole tree.
            const bool ownerHeardIt = claimer && owner->subtreeContains(claimer);
            if (!ownerHeardIt && owner != target && target->subtreeContains(owner)) {
                handled = owner->onMouseEvent(event) || handled;
            }
        }
    }
    // A target may re-show its hover tooltip for an in-bounds scroll (the playback-time display
    // does); dismiss after dispatch too, so a scroll never restarts one (review, #965).
    if (event.wheelDelta != 0.0f) {
        dismissHoverTooltipAfterScroll();
    }
    return handled;
}

bool NUIComponent::dispatchKeyEvent(NUIComponent* target, const NUIKeyEvent& event) {
    if (!target) {
        return false;
    }

    struct DispatchGuard {
        DispatchGuard() { NUIComponent::beginEventDispatch(); }
        ~DispatchGuard() { NUIComponent::endEventDispatch(); }
    } guard;

    return target->onKeyEvent(event);
}

void NUIComponent::beginEventDispatch() {
    ++g_eventDispatchDepth;
}

void NUIComponent::endEventDispatch() {
    if (g_eventDispatchDepth > 0) {
        --g_eventDispatchDepth;
    }
    if (g_eventDispatchDepth != 0 || g_deferredHierarchyOperations.empty()) {
        return;
    }

    auto pending = std::move(g_deferredHierarchyOperations);
    g_deferredHierarchyOperations.clear();
    for (int pass = 0; pass < 2; ++pass)
    for (auto& operation : pending) {
        // Pass 0 runs everything in order except deliberate opens; pass 1 raises those last.
        if ((operation.type == DeferredHierarchyOperationType::BringToFrontPriority) != (pass == 1)) continue;
        switch (operation.type) {
        case DeferredHierarchyOperationType::Add:
            if (operation.parent) {
                operation.parent->addChild(operation.child);
            }
            break;
        case DeferredHierarchyOperationType::Remove:
            if (operation.parent) {
                operation.parent->removeChild(operation.child);
            }
            break;
        case DeferredHierarchyOperationType::RemoveAll:
            if (operation.parent) {
                operation.parent->removeAllChildren();
            }
            break;
        case DeferredHierarchyOperationType::BringToFront:
        case DeferredHierarchyOperationType::BringToFrontPriority:
            if (operation.child) {
                operation.child->bringToFront();
            }
            break;
        }
    }
}

void NUIComponent::removeChild(std::shared_ptr<NUIComponent> child) {
    if (!child) {
        return;
    }
    if (g_eventDispatchDepth > 0) {
        // Defer until the dispatch unwinds; the strong ref keeps the child alive
        // through the rest of the current event.
        g_deferredHierarchyOperations.push_back({DeferredHierarchyOperationType::Remove, this, std::move(child)});
        return;
    }
    auto it = std::find(children_.begin(), children_.end(), child);
    if (it != children_.end()) {
        (*it)->parent_ = nullptr;
        children_.erase(it);
        setDirty();
    }
}

void NUIComponent::removeAllChildren() {
    if (g_eventDispatchDepth > 0) {
        g_deferredHierarchyOperations.push_back({DeferredHierarchyOperationType::RemoveAll, this, nullptr});
        return;
    }

    for (auto& child : children_) {
        child->parent_ = nullptr;
    }
    children_.clear();
    setDirty();
}

void NUIComponent::bringToFront() {
    if (!parent_) return;

    if (g_eventDispatchDepth > 0) {
        g_deferredHierarchyOperations.push_back(
            {DeferredHierarchyOperationType::BringToFront, parent_, shared_from_this()});
        return;
    }

    auto& store = parent_->children_;
    // Check if valid before searching
    if (store.empty()) return;

    // shared_from_this() is safe if we are managed by shared_ptr (which children usually are)
    auto self = shared_from_this();

    auto it = std::find(store.begin(), store.end(), self);
    if (it != store.end() && it != std::prev(store.end())) {
        store.erase(it);
        store.push_back(self);
        parent_->setDirty();
    }
    parent_->keepAlwaysOnTopLast();
}

void NUIComponent::keepAlwaysOnTopLast() {
    // Stable: children marked always-on-top move to the end, in the order they already had.
    const auto firstOnTop = std::stable_partition(children_.begin(), children_.end(),
                                                  [](const std::shared_ptr<NUIComponent>& c) { return !c->isAlwaysOnTop(); });
    if (firstOnTop != children_.end()) setDirty();
}

void NUIComponent::bringToFrontPriority() {
    if (parent_ && g_eventDispatchDepth > 0) {
        g_deferredHierarchyOperations.push_back(
            {DeferredHierarchyOperationType::BringToFrontPriority, parent_, shared_from_this()});
        return;
    }
    bringToFront();
}

std::shared_ptr<NUIComponent> NUIComponent::findChildById(const std::string& id) {
    for (auto& child : children_) {
        if (child->getId() == id) {
            return child;
        }
        
        // Recursive search
        auto found = child->findChildById(id);
        if (found) {
            return found;
        }
    }
    return nullptr;
}

// ============================================================================
// State
// ============================================================================

void NUIComponent::setVisible(bool visible) {
    if (visible_ != visible) {
        visible_ = visible;
        if (!visible_) {
            setHovered(false);
            // A tooltip owned anywhere inside this component goes with it. Hiding a panel hides
            // only the panel, and its buttons own their tooltips, so a panel switch used to
            // leave one stuck on screen (SPEC 3 §1.3).
            hideHintsWithin();
        }
        setDirty();
    }
}

void NUIComponent::setEnabled(bool enabled) {
    if (enabled_ != enabled) {
        enabled_ = enabled;
        if (!enabled_) {
            setHovered(false);
        }
        setDirty();
    }
}

void NUIComponent::setFocused(bool focused) {
    if (focused) {
        if (g_focusedComponent != this) {
            if (g_focusedComponent) {
                g_focusedComponent->setFocused(false);
            }
            g_focusedComponent = this;
        }

        if (!focused_) {
            onFocusGained();
        }
        return;
    }

    if (g_focusedComponent == this) {
        g_focusedComponent = nullptr;
    }

    if (focused_) {
        onFocusLost();
    }
}

NUIComponent* NUIComponent::getFocusedComponent() {
    return g_focusedComponent;
}

void NUIComponent::clearFocusedComponent() {
    if (g_focusedComponent) {
        g_focusedComponent->setFocused(false);
    }
}

void NUIComponent::setHovered(bool hovered) {
    if (s_cursorCaptureActive && hovered)
        return;
    if (hovered_ != hovered) {
        hovered_ = hovered;
        if (hovered) {
            onMouseEnter();
        } else {
            onMouseLeave();
        }
        setDirty();
    }
}

namespace {
thread_local int t_dirtyDepth = 0; // > 0 while propagating to parents (perf probe)
thread_local double t_renderInnerMs = 0.0; // children's render time inside the current child
} // namespace

namespace {
// The region repaint(rect) wants recorded for the setDirty() it wraps (instead of the widget's whole bounds).
thread_local const NUIRect* t_explicitRegion = nullptr;
} // namespace

NUIDirtyRegion& NUIComponent::frameDirtyRegion() {
    thread_local NUIDirtyRegion region;
    return region;
}

void NUIComponent::repaint(const NUIRect& localRegion) {
    const NUIRect window(bounds_.x + localRegion.x, bounds_.y + localRegion.y, localRegion.width, localRegion.height);
    t_explicitRegion = &window;
    setDirty(true);
    t_explicitRegion = nullptr;
}

void NUIComponent::setDirty(bool dirty) {
    dirty_ = dirty;
    if (dirty && t_dirtyDepth == 0) {
        // Only where the invalidation starts: the parents it propagates to are not what changed.
        frameDirtyRegion().add(t_explicitRegion ? *t_explicitRegion : expandRect(bounds_, invalidationMargin_));
    }
    if (dirty && t_dirtyDepth == 0 && PerfProbe::enabled()) {
        PerfProbe::recordDirtyOrigin(*this, parent_);
    }

    // Propagate to parent
    if (dirty && parent_) {
        ++t_dirtyDepth;
        parent_->setDirty(true);
        --t_dirtyDepth;
    }
}

void NUIComponent::setOpacity(float opacity) {
    const float next = std::max(0.0f, std::min(1.0f, opacity));
    if (opacity_ == next) return; // invalidate only on a change (SPEC 3 §4)
    opacity_ = next;
    setDirty();
}

// ============================================================================
// Theme
// ============================================================================

void NUIComponent::setTheme(std::shared_ptr<NUITheme> theme) {
    theme_ = theme;
    
    // Propagate to children
    for (auto& child : children_) {
        if (!child->theme_) {
            child->setTheme(theme);
        }
    }
    
    setDirty();
}

std::shared_ptr<NUITheme> NUIComponent::getTheme() const {
    if (theme_) {
        return theme_;
    }
    
    // Inherit from parent
    if (parent_) {
        return parent_->getTheme();
    }
    
    return nullptr;
}

void NUIComponent::onThemeChanged(const NUIThemeProperties& theme) {
    (void)theme;
    setDirty(true);
    for (auto& child : children_)
        child->onThemeChanged(theme);
}

// ============================================================================
// Protected Methods
// ============================================================================

// Both loops below call back into arbitrary component code, which is free to add
// or remove children — a context menu closing itself during its own update is the
// ordinary case. A range-for over children_ takes a reference into the vector's
// buffer, so that reallocation or erase left the loop walking freed memory
// (observed: SIGSEGV in updateChildren under AestraContent, 2026-09-19).
//
// g_eventDispatchDepth already defers hierarchy edits made during *event*
// dispatch; update and render are not covered by it and cannot be, because a
// component is entitled to restructure itself on a frame boundary.
//
// Index-based iteration with a per-step bounds re-check cannot walk off the end,
// and the owning copy keeps the child alive across a call that removes it. A
// concurrent edit can still cause a child to be visited twice or skipped for one
// frame; that is a frame of staleness rather than a crash, and is the right trade
// for a paint/update loop.

void NUIComponent::renderChildren(NUIRenderer& renderer) {
    const bool probe = PerfProbe::enabled();
    for (size_t i = 0; i < children_.size(); ++i) {
        auto child = children_[i];
        if (child && child->isVisible()) {
            if (!probe) {
                child->onRender(renderer);
                continue;
            }
            // Self time: this child's render minus its own children's (they record themselves).
            const double outerInner = t_renderInnerMs;
            t_renderInnerMs = 0.0;
            const auto t0 = std::chrono::steady_clock::now();
            child->onRender(renderer);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            PerfProbe::recordRenderSelf(*child, ms - t_renderInnerMs);
            t_renderInnerMs = outerInner + ms;
        }
    }
}

void NUIComponent::renderChildrenWithPopupOverlay(NUIRenderer& renderer) {
    const bool previousPass = s_popupOverlayPassActive;
    s_popupOverlayPassActive = true;
    renderChildren(renderer);
    renderOpenPopupOverlays(renderer, bounds_);
    s_popupOverlayPassActive = previousPass;
}

bool NUIComponent::popupOverlayPassActive() {
    return s_popupOverlayPassActive;
}

void NUIComponent::renderOpenPopupOverlays(NUIRenderer& renderer, const NUIRect& viewport) {
    (void)viewport; // the overlay draws with the clip reset to the full window
    if (s_popupOverlayPaintSuspended || s_popupOverlayOwners.empty())
        return; // a modal above the tree is up: stay painted underneath it
    // Copy the registry: drawing a popup may close another popup (or itself).
    const std::vector<NUIComponent*> owners = s_popupOverlayOwners;
    renderer.clearClipRect(); // no ancestor clip rect survives into the overlay pass
    for (NUIComponent* owner : owners) {
        if (!owner)
            continue;
        // Skip owners closed/unregistered by an earlier draw in this pass,
        // and owners hidden with their panel: their list must not ghost.
        if (std::find(s_popupOverlayOwners.begin(), s_popupOverlayOwners.end(), owner) ==
            s_popupOverlayOwners.end())
            continue;
        bool chainVisible = true;
        for (const NUIComponent* link = owner; link; link = link->getParent()) {
            if (!link->isVisible()) {
                chainVisible = false;
                break;
            }
        }
        if (!chainVisible)
            continue;
        owner->renderPopupOverlay(renderer);
        renderer.clearClipRect(); // a popup may leave its own list clip behind
    }
}

void NUIComponent::updateChildren(double deltaTime) {
    for (size_t i = 0; i < children_.size(); ++i) {
        auto child = children_[i];
        if (child && child->isVisible()) {
            child->onUpdate(deltaTime);
        }
    }
}

bool NUIComponent::containsPoint(const NUIPoint& point) const {
    return bounds_.contains(point);
}

std::shared_ptr<NUIComponent> NUIComponent::findChildAt(const NUIPoint& point) {
    // Check children in reverse order (front to back)
    for (auto it = children_.rbegin(); it != children_.rend(); ++it) {
        if ((*it)->isVisible() && (*it)->containsPoint(point)) {
            // Check if any of its children contain the point
            auto childResult = (*it)->findChildAt(point);
            if (childResult) {
                return childResult;
            }
            return *it;
        }
    }
    return nullptr;
}

// ============================================================================
// Tooltip Implementation
// ============================================================================

void NUIComponent::setTooltip(const std::string& text) {
    if (tooltipText_ == text)
        return;
    hideRemoteTooltip(this);
    tooltipText_ = text;
    if (hovered_ && !tooltipText_.empty()) {
        showRemoteTooltip(tooltipText_, globalTooltipAnchor(), this);
    }
}

namespace {
constexpr float kTooltipDelaySeconds = 0.5f; // Design Spec: tooltips wait half a second
} // namespace

void NUIComponent::showRemoteTooltip(const std::string& text, const NUIPoint& position, const void* owner, bool force) {
    showRemoteTooltip(text, pointerTooltipAnchor(position), owner, force);
    // Point callers read back the point they gave (the anchor is its clearance box).
    if (s_tooltipState.owner == owner && s_tooltipState.text == text && s_tooltipState.anchor.x == position.x &&
        s_tooltipState.anchor.y == position.y) {
        s_tooltipState.position = position;
    }
}

void NUIComponent::setPopupOpen(const void* popup, bool open) {
    auto& popups = s_openPopups;
    const auto it = std::find(popups.begin(), popups.end(), popup);
    if (open) {
        if (it == popups.end()) popups.push_back(popup);
        hideRemoteTooltip(); // whatever was explaining a control is now behind the popup
    } else if (it != popups.end()) {
        popups.erase(it);
    }
}

bool NUIComponent::isAnyPopupOpen() {
    return !s_openPopups.empty();
}

void NUIComponent::setPopupOverlayOpen(NUIComponent* popup, bool open) {
    if (!popup)
        return;
    const auto it = std::find(s_popupOverlayOwners.begin(), s_popupOverlayOwners.end(), popup);
    if (open) {
        if (it == s_popupOverlayOwners.end())
            s_popupOverlayOwners.push_back(popup);
    } else if (it != s_popupOverlayOwners.end()) {
        s_popupOverlayOwners.erase(it);
    }
    setPopupOpen(popup, open); // tooltip suppression rides along, as before
}

void NUIComponent::setPopupOverlayPaintSuspended(bool suspended) {
    s_popupOverlayPaintSuspended = suspended;
}

void NUIComponent::showRemoteTooltip(const std::string& text, const NUIRect& anchor, const void* owner, bool force) {
    if (text.empty()) {
        hideRemoteTooltip(owner);
        return;
    }

    // Tooltips respect open dropdowns, menus and pickers: they never draw over one.
    if (!force && !s_openPopups.empty())
        return;

    // Hover tooltips stay down for the length of a gesture: a cursor capture, or any held
    // button (a drag). Forced readouts are the drag's own value display and still show.
    if (!force && (s_cursorCaptureActive || s_pointerButtonsHeld != 0))
        return;

    const NUIPoint anchorPoint{anchor.x, anchor.bottom()};
    const bool canResumePendingDismiss = !s_tooltipState.active && s_tooltipState.dismissGraceTimer > 0.0f &&
        owner != nullptr &&
        s_tooltipState.owner == owner && s_tooltipState.text == text;
    if (canResumePendingDismiss) {
        s_tooltipState.active = true;
        s_tooltipState.dismissGraceTimer = 0.0f;
        if (force) {
            s_tooltipState.position = anchorPoint;
            s_tooltipState.anchor = anchor;
            s_tooltipState.immediate = true;
            s_tooltipState.forced = true;
            s_tooltipState.delayTimer = kTooltipDelaySeconds;
        } else if (anchor.width > 0.0f) {
            s_tooltipState.position = anchorPoint; // it may be the next row's button, with the same words
            s_tooltipState.anchor = anchor;
        }
        return;
    }

    const bool ownerChanged = !s_tooltipState.active || s_tooltipState.owner != owner;
    const bool contentChanged = s_tooltipState.text != text;
    const bool shouldRestart = ownerChanged || (contentChanged && !force);

    if (shouldRestart) {
        // Hand-off (SPEC 3 §1.3): a tooltip already on screen, or still fading after its
        // control was left, passes straight to the next control with no second delay. Only a
        // tooltip that was actually visible hands off; a press or scroll resets it to zero.
        const bool handOff = s_tooltipState.alpha > 0.0f && s_tooltipState.owner != nullptr;
        s_tooltipState.text = text;
        s_tooltipState.position = anchorPoint;
        s_tooltipState.anchor = anchor;
        s_tooltipState.owner = owner;
        s_tooltipState.active = true;
        s_tooltipState.immediate = force || handOff;
        s_tooltipState.forced = force;
        s_tooltipState.delayTimer = 0.0f;
        if (!handOff) {
            s_tooltipState.alpha = 0.0f;
        }
        s_tooltipState.dismissGraceTimer = 0.0f;
    } else if (!force && anchor.width > 0.0f) {
        s_tooltipState.position = anchorPoint; // the same words for the next row: the hint goes with it
        s_tooltipState.anchor = anchor;
    } else if (force) {
        s_tooltipState.text = text;
        s_tooltipState.position = anchorPoint;
        s_tooltipState.anchor = anchor;
        s_tooltipState.immediate = true;
        s_tooltipState.forced = true;
        s_tooltipState.delayTimer = kTooltipDelaySeconds;
    }
}

NUIRect NUIComponent::pointerTooltipAnchor(const NUIPoint& point) {
    // The pointer glyph hangs below and right of its hotspot; keep the tooltip under it.
    constexpr float kPointerClearance = 16.0f;
    return {point.x, point.y, 0.0f, kPointerClearance};
}

NUIRect NUIComponent::globalTooltipAnchor() const {
    // Bounds are window-absolute here: components render and hit-test at bounds_ as-is.
    // Adding every ancestor's position again (the removed localToGlobal()) displaced the
    // tooltips of nested controls (review, #965).
    return bounds_;
}

bool NUIComponent::subtreeContains(const void* candidate) const {
    if (candidate == static_cast<const void*>(this)) {
        return true;
    }
    for (const auto& child : children_) {
        if (child && child->subtreeContains(candidate)) {
            return true;
        }
    }
    return false;
}

void NUIComponent::notePointerGesture(const NUIMouseEvent& event) {
    // Each button is tracked on its own: releasing Right while Left still drags is still a drag
    // (review, #965).
    const unsigned bit = 1u << static_cast<unsigned>(event.button);
    if (event.pressed) {
        s_pointerButtonsHeld |= bit;
        hideRemoteTooltip(); // a press is a decision: the explanation is no longer wanted
    } else if (event.released) {
        s_pointerButtonsHeld &= ~bit;
    }
    if (event.wheelDelta != 0.0f) {
        hideRemoteTooltip(); // a scroll moves what the tooltip was pointing at (the BPM case)
    }
}

void NUIComponent::dismissHoverTooltipAfterScroll() {
    if (s_tooltipState.active && !s_tooltipState.forced) {
        hideRemoteTooltip();
    }
}

void NUIComponent::showHints(const NUIMouseEvent& event, const Hint* hints, size_t count) {
    if (event.button != NUIMouseButton::None || event.cursorCaptured) return;
    for (size_t i = 0; i < count; ++i) {
        const Hint& hint = hints[i];
        if (!hint.area.contains(event.position)) continue;
        showRemoteTooltip(hint.text, hint.area, this);
        return;
    }
    hideRemoteTooltip(this);
}

void NUIComponent::hideHintsWithin() {
    const void* owner = s_tooltipState.owner;
    if (owner == nullptr || !subtreeContains(owner)) return;
    hideRemoteTooltip();
    forgetHover(owner); // or it would think the pointer never left, and keep its hint to itself when it is seen again
}

void NUIComponent::forgetHover(const void* owner) {
    if (owner == static_cast<const void*>(this)) return setHovered(false);
    for (size_t i = 0; i < children_.size(); ++i)
        if (const auto child = children_[i]; child && child->subtreeContains(owner)) return child->forgetHover(owner);
}

void NUIComponent::hideRemoteTooltip(const void* owner) {
    constexpr float kDismissGraceSeconds = 0.50f;

    if (owner != nullptr && s_tooltipState.owner != owner) {
        return;
    }
    if (owner != nullptr) {
        // Keep a short resume window. Complex components can route adjacent
        // pointer events through multiple internal tooltip regions; the same
        // owner may reassert the tooltip without restarting its delay or fade.
        s_tooltipState.active = false;
        s_tooltipState.dismissGraceTimer = kDismissGraceSeconds;
        return;
    }
    s_tooltipState.active = false;
    s_tooltipState.owner = nullptr;
    s_tooltipState.immediate = false;
    s_tooltipState.forced = false;
    s_tooltipState.alpha = 0.0f;
    s_tooltipState.delayTimer = 0.0f;
    s_tooltipState.dismissGraceTimer = 0.0f;
}

void NUIComponent::updateGlobalTooltip(double deltaTime) {
    constexpr float kFadeSpeed = 8.0f;

    if (s_tooltipState.active) {
        s_tooltipState.dismissGraceTimer = 0.0f;
        s_tooltipState.delayTimer += static_cast<float>(std::max(0.0, deltaTime));
        if (s_tooltipState.immediate || s_tooltipState.delayTimer >= kTooltipDelaySeconds) {
            s_tooltipState.alpha =
                std::min(1.0f, s_tooltipState.alpha + static_cast<float>(std::max(0.0, deltaTime) * kFadeSpeed));
        }
    } else {
        s_tooltipState.dismissGraceTimer -= static_cast<float>(std::max(0.0, deltaTime));
        if (s_tooltipState.dismissGraceTimer <= 0.0f) {
            s_tooltipState.alpha = 0.0f;
            s_tooltipState.owner = nullptr;
            s_tooltipState.immediate = false;
            s_tooltipState.forced = false;
            s_tooltipState.delayTimer = 0.0f;
            s_tooltipState.dismissGraceTimer = 0.0f;
        }
    }
}

NUIRect NUIComponent::calculateTooltipBounds(const NUIRect& anchor, const NUISize& tooltipSize,
                                             const NUIRect& viewport) {
    // One rule everywhere (SPEC 3 §1.3): below the anchor, left-aligned with it, flipped above
    // only where the viewport has no room below. It used to sit ABOVE a point near the control's
    // bottom edge, covering the control, and flip below near the top, so toolbars at the top of
    // a panel showed theirs underneath while everything else showed above.
    constexpr float kMargin = 4.0f;
    constexpr float kGap = 4.0f;
    float x = anchor.x;
    float y = anchor.bottom() + kGap;

    const bool hasViewport = viewport.width > 0.0f && viewport.height > 0.0f;
    if (hasViewport) {
        const float left = viewport.x + kMargin;
        const float right = viewport.right() - kMargin;
        const float top = viewport.y + kMargin;
        const float bottom = viewport.bottom() - kMargin;
        if (y + tooltipSize.height > bottom) {
            y = anchor.y - kGap - tooltipSize.height;
        }
        x = std::clamp(x, left, std::max(left, right - tooltipSize.width));
        y = std::clamp(y, top, std::max(top, bottom - tooltipSize.height));
    } else {
        x = std::max(kMargin, x);
        y = std::max(kMargin, y);
    }

    return {x, y, tooltipSize.width, tooltipSize.height};
}

NUIRect NUIComponent::calculateTooltipBounds(const NUIPoint& anchor, const NUISize& tooltipSize,
                                             const NUIRect& viewport) {
    return calculateTooltipBounds(pointerTooltipAnchor(anchor), tooltipSize, viewport);
}

void NUIComponent::renderGlobalTooltip(NUIRenderer& renderer, const NUIRect& viewport) {
    if (!s_tooltipState.active || s_tooltipState.alpha <= 0.01f)
        return;
    auto& theme = NUIThemeManager::getInstance();
    const auto& props = theme.getCurrentTheme();

    // Design Spec, Tooltip (locked 12 Nov 2026): a small floating card of surfaceRaised, 8px radius, 11px text,
    // a soft cast shadow and no outline. A trailing shortcut written "Name (F6)" sits in a sunk key tag.
    const float alpha = s_tooltipState.alpha;
    const float padX = 8.0f;
    const float padY = 6.0f;
    const float fontSize = props.fontSizeS;
    const float keySize = props.fontSizeXS;
    // "Stretch (5)\nLonger or shorter": the name and its key, then a quieter line saying what it does.
    const auto lineBreak = s_tooltipState.text.find('\n');
    const std::string detail = lineBreak == std::string::npos ? std::string() : s_tooltipState.text.substr(lineBreak + 1);
    const TooltipParts parts = splitTooltipShortcut(s_tooltipState.text.substr(0, lineBreak));
    const auto detailSize = detail.empty() ? NUISize{} : renderer.measureText(detail, keySize);
    const auto labelSize = renderer.measureText(parts.label, fontSize);
    float keyW = 0.0f;
    if (!parts.key.empty())
        keyW = renderer.measureText(parts.key, keySize).width + 10.0f;
    const float gap = parts.key.empty() ? 0.0f : 8.0f;
    const float nameH = std::max(labelSize.height, keySize + 6.0f) + padY * 2.0f;
    const float h = nameH + (detail.empty() ? 0.0f : detailSize.height + padY - 2.0f);
    const float w = std::max(labelSize.width + gap + keyW, detailSize.width) + padX * 2.0f;

    const NUIRect tipRect = calculateTooltipBounds(s_tooltipState.anchor, {w, h}, viewport);
    renderer.setOpacity(alpha);
    Depth::floatingCard(renderer, tipRect, 8.0f, props.surfaceRaised);
    const NUIRect labelRect{tipRect.x + padX, tipRect.y, labelSize.width, nameH};
    renderer.drawTextCentered(parts.label, labelRect, fontSize, props.textPrimary);
    if (!parts.key.empty()) {
        const float tagH = keySize + 6.0f;
        const NUIRect tag{labelRect.right() + gap, tipRect.y + (nameH - tagH) * 0.5f, keyW, tagH};
        renderer.fillRoundedRect(tag, Depth::Radius::small, props.backgroundPrimary);
        renderer.drawInnerShadow(tag, Depth::Radius::small, 1.0f, 1.0f, props.neuLo);
        renderer.drawTextCentered(parts.key, tag, keySize, props.textSecondary);
    }
    if (!detail.empty())
        renderer.drawTextCentered(detail, {tipRect.x + padX, tipRect.y + nameH - 4.0f, detailSize.width, detailSize.height}, keySize,
                                  props.textSecondary);
    renderer.setOpacity(1.0f);
}

NUIComponent::TooltipParts NUIComponent::splitTooltipShortcut(const std::string& text) {
    // "Mixer (F3)", "Stop (Space)", "Mute Track (M)": a short, space-free trailing group is a shortcut.
    // "Overview: notes across the piano roll (by pitch)" has a space inside, so it stays part of the label.
    TooltipParts parts{text, {}};
    if (text.size() < 4 || text.back() != ')')
        return parts;
    const auto open = text.rfind(" (");
    if (open == std::string::npos)
        return parts;
    const std::string key = text.substr(open + 2, text.size() - open - 3);
    if (key.empty() || key.size() > 12 || key.find(' ') != std::string::npos)
        return parts;
    parts.label = text.substr(0, open);
    parts.key = key;
    return parts;
}

void NUIComponent::setCursorCaptureActive(bool active) {
    if (s_cursorCaptureActive == active)
        return;
    s_cursorCaptureActive = active;
    if (active) {
        hideRemoteTooltip();
    }
}

} // namespace AestraUI

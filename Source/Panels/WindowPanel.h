// © 2025 Aestra Studios – All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIComponent.h"
#include "NUIButton.h"
#include "NUIIcon.h"
#include "../Core/WorkspaceFocus.h"
#include "PanelMotion.h"
#include <chrono>
#include <string>
#include <memory>
#include <functional>

// Forward declarations
namespace AestraUI {
    class NUIRenderer;
    enum class NUICursorStyle;
}

namespace Aestra {
namespace Audio {

/**
 * @brief WindowPanel - A dockable window panel with title bar
 * 
 * Features:
 * - Title bar with minimize/maximize buttons
 * - When minimized, shows only title bar (collapsed)
 * - When maximized, shows full content
 * - Draggable by title bar for future docking
 */
class WindowPanel : public AestraUI::NUIComponent {
public:
    WindowPanel(const std::string& title);
    ~WindowPanel() override = default;

    // Set the content component (piano roll, mixer, etc.)
    void setContent(std::shared_ptr<AestraUI::NUIComponent> content);
    std::shared_ptr<AestraUI::NUIComponent> getContent() const { return m_content; }

    // Window state
    void setMinimized(bool minimized);
    bool isMinimized() const { return m_minimized; }
    /// Where the panel is on screen: its title bar when rolled up (it keeps its full bounds to open again), else its bounds.
    AestraUI::NUIRect getShownBounds() const {
        auto shown = getBounds();
        if (m_minimized) shown.height = m_titleBarHeight;
        return shown;
    }
    bool letsDropThroughAt(const AestraUI::NUIPoint& position) const override {
        return isDropPassThrough() && !getShownBounds().contains(position);
    }
    
    void setMaximized(bool maximized);
    bool isMaximized() const { return m_maximized; }
    
    void toggleMinimize();
    void toggleMaximize();

    // Title bar
    void setTitle(const std::string& title);
    const std::string& getTitle() const { return m_title; }

    float getTitleBarHeight() const { return m_titleBarHeight; }

    /// The panel that can own the keyboard shortcuts (Delete, Backspace, Escape, F2, Ctrl+A), if any. While the app's
    /// published key owner is this role, the title bar carries the key-owner tick: a short accent bar before the title.
    void setKeyOwnerRole(WorkspaceFocusModel::KeyOwner role) { m_keyOwnerRole = role; }

    /**
     * @brief Host a controls strip inside the title bar, beside the title.
     *
     * A panel whose controls belong to the panel itself — the piano roll's tool
     * strip, say — otherwise pays for two stacked chrome bands: a title bar that
     * is mostly empty, and a toolbar under it. The accessory shares the title
     * bar's row, so the panel's content starts one band higher.
     *
     * The accessory becomes a child of this panel, so it renders, hit-tests and
     * clips like the window buttons rather than like content. It is laid out
     * between the title text and the window buttons, and the title bar grows to
     * @p preferredHeight plus padding if that is taller than the default bar.
     *
     * @param titleZoneWidth Space reserved for the title text to the accessory's
     *        left. Layout has no renderer, so the caller states it rather than
     *        measuring; overshoot costs a little accessory width, undershoot
     *        would let the accessory sit on the title.
     */
    void setTitleBarAccessory(std::shared_ptr<AestraUI::NUIComponent> accessory, float preferredHeight,
                              float titleZoneWidth);
    bool isUserPositioned() const { return m_userPositioned; }

    float getExpandedHeight() const { return m_expandedHeight; }
    void setUserPositioned(bool positioned) { m_userPositioned = positioned; }

    // Component overrides
    /// Final: draws renderContent() inside the open/close motion, so everything a panel draws scales and fades together.
    void onRender(AestraUI::NUIRenderer& renderer) final;
    /// Visible, or still fading out after a close (draw your extras while this is true, not only while isVisible()).
    bool isOnScreen() const { return isVisible() || m_motion.closing(); }
    /// Nothing under @p area shows: the panel's body is an opaque square-cornered rectangle, once it has opened.
    bool hides(const AestraUI::NUIRect& area) const;
    /// Opens or closes with motion (fade + scale, theme durations). Hides NUIComponent::setVisible for calls made
    /// through a panel type; a close is logically immediate and its fading copy is drawn by renderClosing().
    void setVisible(bool visible);
    /// Draws the fading copies of panels in @p layer that are closing. True while any is still moving (repaint).
    static bool renderClosing(AestraUI::NUIComponent& layer, AestraUI::NUIRenderer& renderer);
    void onResize(int width, int height) override;
    /// A theme change re-reads every colour the header keeps (the icons, and the buttons' hover and pressed fills): they were built once
    /// in the constructor, so after a switch to another theme they kept the old one's colours (near-black icons on a dark panel).
    void onThemeChanged(const AestraUI::NUIThemeProperties& theme) override;
    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override;

    /**
     * @brief Full-area editor mode: the panel fills the workspace under the transport, over the browser.
     *
     * The panel stops being a window: no title text, no minimize/maximize, no drag or edge resize, square corners.
     * The title bar becomes the editor's header: the accessory spans it from the left edge, and the close button
     * is a boxed X at its right. The owner sets the bounds.
     */
    void setFullWindow(bool fullWindow);
    bool isFullWindow() const { return m_fullWindow; }

    // SPEC 3 section 1.1: a docked panel is locked in place (no title-bar drag, no edge resize).
    void setLocked(bool locked) { m_locked = locked; }
    bool isLocked() const { return m_locked; }
    // Right-click on the title bar asks for the panel's own menu (Dock/Float, Keep Open/Contextual, Reset).
    void setOnMenuRequested(std::function<void(const AestraUI::NUIPoint&)> callback) { m_onMenuRequested = callback; }
    // A contextual panel reports a left press outside its bounds; the owner decides whether to close it.
    void setContextual(bool contextual) { m_contextual = contextual; }
    bool isContextual() const { return m_contextual; }
    void setOnOutsidePress(std::function<void()> callback) { m_onOutsidePress = callback; }

    // Callbacks
    void setOnMinimizeToggle(std::function<void(bool)> callback) { m_onMinimizeToggle = callback; }
    void setOnMaximizeToggle(std::function<void(bool)> callback) { m_onMaximizeToggle = callback; }
    void setOnClose(std::function<void()> callback) { m_onClose = callback; }
    
    // Drag events (forwarded to parent controller)
    using DragCallback = std::function<void(const AestraUI::NUIPoint&)>;
    void setOnDragStart(DragCallback callback) { m_onDragStart = callback; }
    void setOnDragMove(DragCallback callback) { m_onDragMove = callback; }
    void setOnDragEnd(std::function<void()> callback) { m_onDragEnd = callback; }

    // Resize events (forwarded to parent controller)
    using ResizeRectCallback = std::function<void(const AestraUI::NUIRect&)>;
    void setOnResizeStart(std::function<void()> callback) { m_onResizeStart = callback; }
    void setOnResizeMove(ResizeRectCallback callback) { m_onResizeMove = callback; }
    void setOnResizeEnd(std::function<void()> callback) { m_onResizeEnd = callback; }
    void setMinimumPanelSize(float width, float height);
    AestraUI::NUICursorStyle getResizeCursorStyleForPoint(const AestraUI::NUIPoint& point) const;

protected:
    /// What the panel draws: the frame and children by default. Panels that draw more override this (not onRender)
    /// and call WindowPanel::renderContent first.
    virtual void renderContent(AestraUI::NUIRenderer& renderer) { renderPanel(renderer); }
    /// Runs once when setVisible(false) closes an open panel, whatever asked for the close (its X, a menu, a key).
    virtual void onClosed() {}

private:
    void renderPanel(AestraUI::NUIRenderer& renderer); // the panel itself, no motion
    void renderShown(AestraUI::NUIRenderer& renderer); // all of it, or the title bar when rolled up
    void renderWithMotion(AestraUI::NUIRenderer& renderer);
    float motionStep(); // advances m_motion by the real time since the last step
    AestraUI::PanelMotion m_motion;
    std::chrono::steady_clock::time_point m_motionLast{};
    void applyThemeColors(); ///< the header icons and button fills, from the active theme
    enum ResizeEdge : int {
        ResizeNone   = 0,
        ResizeLeft   = 1 << 0,
        ResizeRight  = 1 << 1,
        ResizeTop    = 1 << 2,
        ResizeBottom = 1 << 3
    };

    std::string m_title;
    WorkspaceFocusModel::KeyOwner m_keyOwnerRole = WorkspaceFocusModel::KeyOwner::None;
    std::shared_ptr<AestraUI::NUIComponent> m_content;
    
    // Window state
    bool m_minimized{false};
    bool m_maximized{false};
    bool m_fullWindow{false};
    float m_titleBarHeight{28.0f};
    static constexpr float kDefaultTitleBarHeight{32.0f};
    std::shared_ptr<AestraUI::NUIComponent> m_titleBarAccessory;
    float m_accessoryHeight{0.0f};
    float m_accessoryTitleZone{0.0f};
    float m_expandedHeight{300.0f}; // Remember height when expanded
    
    // Title bar buttons
    std::shared_ptr<AestraUI::NUIButton> m_minimizeButton;
    std::shared_ptr<AestraUI::NUIButton> m_maximizeButton;
    std::shared_ptr<AestraUI::NUIButton> m_closeButton;
    std::shared_ptr<AestraUI::NUIIcon> m_minimizeIcon;
    std::shared_ptr<AestraUI::NUIIcon> m_maximizeIcon;
    std::shared_ptr<AestraUI::NUIIcon> m_restoreIcon;
    std::shared_ptr<AestraUI::NUIIcon> m_closeIcon;
    
    // Dragging state (for future docking)
    bool m_draggingTitleBar{false};
    AestraUI::NUIPoint m_dragStartPos;
    AestraUI::NUIRect m_dragStartBounds;
    bool m_userPositioned{false};
    bool m_resizing{false};
    int m_resizeEdges{ResizeNone};
    AestraUI::NUIPoint m_resizeStartPos;
    AestraUI::NUIRect m_resizeStartBounds;
    float m_minPanelWidth{280.0f};
    float m_minPanelHeight{180.0f};
    
    // Hover states
    bool m_titleBarHovered{false};
    AestraUI::NUIRect m_titleBarBounds;
    std::chrono::steady_clock::time_point m_lastTitleBarClickTime{};
    
    // Callbacks
    bool m_locked{false};
    bool m_contextual{false};
    std::function<void(const AestraUI::NUIPoint&)> m_onMenuRequested;
    std::function<void()> m_onOutsidePress;
    std::function<void(bool)> m_onMinimizeToggle;
    std::function<void(bool)> m_onMaximizeToggle;
    std::function<void()> m_onClose;
    
    DragCallback m_onDragStart;
    DragCallback m_onDragMove;
    std::function<void()> m_onDragEnd;
    std::function<void()> m_onResizeStart;
    ResizeRectCallback m_onResizeMove;
    std::function<void()> m_onResizeEnd;
    
    void layoutContent();
    void onMinimizeClicked();
    void onMaximizeClicked();
    void onCloseClicked();
    int getResizeEdgesAtPoint(const AestraUI::NUIPoint& point) const;
};

} // namespace Audio
} // namespace Aestra

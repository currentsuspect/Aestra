// © 2025 Aestra Studios – All Rights Reserved. Licensed for personal & educational use only.
#include "WindowPanel.h"
#include "../../AestraUI/Graphics/NUIDepth.h"
#include "PanelFrame.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "../AestraUI/Layout/NUILayoutAlgorithms.h"
#include "../AestraUI/Layout/NUILayoutSpace.h"
#include "../AestraUI/Platform/NUIPlatformBridge.h"
#include "../AestraCore/include/AestraLog.h"

#include <algorithm>
#include <cmath>

using namespace Aestra::Audio;

namespace {
AestraUI::NUICursorStyle cursorStyleForResizeEdges(int edges) {
    constexpr int kResizeLeft = 1 << 0;
    constexpr int kResizeRight = 1 << 1;
    constexpr int kResizeTop = 1 << 2;
    constexpr int kResizeBottom = 1 << 3;
    const bool left = (edges & kResizeLeft) != 0;
    const bool right = (edges & kResizeRight) != 0;
    const bool top = (edges & kResizeTop) != 0;
    const bool bottom = (edges & kResizeBottom) != 0;

    if ((left && top) || (right && bottom)) {
        return AestraUI::NUICursorStyle::ResizeNWSE;
    }
    if ((right && top) || (left && bottom)) {
        return AestraUI::NUICursorStyle::ResizeNESW;
    }
    if (left || right) {
        return AestraUI::NUICursorStyle::ResizeEW;
    }
    if (top || bottom) {
        return AestraUI::NUICursorStyle::ResizeNS;
    }
    return AestraUI::NUICursorStyle::Arrow;
}
} // namespace

WindowPanel::WindowPanel(const std::string& title)
    : m_title(title)
{
    auto& theme = AestraUI::NUIThemeManager::getInstance();
    const char* minimizeSvg = R"(
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round">
            <path d="M6 12h12"/>
        </svg>
    )";
    const char* maximizeSvg = R"(
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.0" stroke-linecap="round" stroke-linejoin="round">
            <rect x="6.5" y="6.5" width="11" height="11" rx="1.5"/>
        </svg>
    )";
    const char* restoreSvg = R"(
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.0" stroke-linecap="round" stroke-linejoin="round">
            <rect x="8" y="8" width="10" height="10" rx="1.5"/>
            <path d="M6 14V7.5A1.5 1.5 0 0 1 7.5 6H14"/>
        </svg>
    )";
    const char* closeSvg = R"(
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round">
            <path d="M7 7l10 10"/>
            <path d="M17 7L7 17"/>
        </svg>
    )";

    m_minimizeIcon = std::make_shared<AestraUI::NUIIcon>(minimizeSvg);
    m_maximizeIcon = std::make_shared<AestraUI::NUIIcon>(maximizeSvg);
    m_restoreIcon = std::make_shared<AestraUI::NUIIcon>(restoreSvg);
    m_closeIcon = std::make_shared<AestraUI::NUIIcon>(closeSvg);

    // Create close button (X)
    m_closeButton = std::make_shared<AestraUI::NUIButton>();
    m_closeButton->setTooltip("Close");
    m_closeButton->setStyle(AestraUI::NUIButton::Style::Text);
    m_closeButton->setText("");
    m_closeButton->setBackgroundColor(AestraUI::NUIColor::transparent());
    m_closeButton->setTextColor(AestraUI::NUIColor::transparent());
    m_closeButton->setOnClick([this]() {
        onCloseClicked();
    });
    addChild(m_closeButton);
    
    // Create maximize button ([] when normal, [ ] when maximized)
    m_maximizeButton = std::make_shared<AestraUI::NUIButton>();
    m_maximizeButton->setTooltip("Full size, or back to a window");
    m_maximizeButton->setStyle(AestraUI::NUIButton::Style::Text);
    m_maximizeButton->setText("");
    m_maximizeButton->setBackgroundColor(AestraUI::NUIColor::transparent());
    m_maximizeButton->setTextColor(AestraUI::NUIColor::transparent());
    m_maximizeButton->setOnClick([this]() {
        onMaximizeClicked();
    });
    addChild(m_maximizeButton);
    
    // Create minimize button (_)
    m_minimizeButton = std::make_shared<AestraUI::NUIButton>();
    m_minimizeButton->setTooltip("Roll up to the title bar");
    m_minimizeButton->setStyle(AestraUI::NUIButton::Style::Text);
    m_minimizeButton->setText("");
    m_minimizeButton->setBackgroundColor(AestraUI::NUIColor::transparent());
    m_minimizeButton->setTextColor(AestraUI::NUIColor::transparent());
    m_minimizeButton->setOnClick([this]() {
        onMinimizeClicked();
    });
    addChild(m_minimizeButton);
    applyThemeColors();
}

void WindowPanel::applyThemeColors() {
    auto& theme = AestraUI::NUIThemeManager::getInstance();
    const auto iconColor = theme.getColor("textPrimary").withAlpha(0.92f);
    for (const auto& icon : {m_minimizeIcon, m_maximizeIcon, m_restoreIcon, m_closeIcon})
        if (icon) icon->setColor(iconColor);
    if (m_closeButton) {
        m_closeButton->setHoverColor(theme.getColor("error").withAlpha(0.24f));
        m_closeButton->setPressedColor(theme.getColor("error").withAlpha(0.16f));
    }
    for (const auto& b : {m_maximizeButton, m_minimizeButton}) {
        if (!b) continue;
        // Quiet, flat and neutral (no accent wash): a pointer crossing the corner on its way to close barely registers.
        b->setHoverColor(theme.getColor("hover"));
        b->setPressedColor(theme.getColor("pressed"));
    }
}

void WindowPanel::onThemeChanged(const AestraUI::NUIThemeProperties& themeProps) {
    applyThemeColors();
    AestraUI::NUIComponent::onThemeChanged(themeProps);
}

void WindowPanel::setContent(std::shared_ptr<AestraUI::NUIComponent> content) {
    // Remove old content if exists
    if (m_content) {
        removeChild(m_content);
    }
    
    m_content = content;
    
    if (m_content) {
        addChild(m_content);
        layoutContent();
    }
}

void WindowPanel::setMinimized(bool minimized) {
    if (m_minimized == minimized) return;
    
    m_minimized = minimized;
    m_minimizeButton->setTooltip(minimized ? "Open it again" : "Roll up to the title bar");
    
    if (m_minimized) {
        // Save current height before minimizing
        auto bounds = getBounds();
        m_expandedHeight = bounds.height;
        
        // Hide content when minimized
        if (m_content) {
            m_content->setVisible(false);
        }
        
        Log::info("WindowPanel '" + m_title + "' minimized (collapsed to title bar)");
    } else {
        // Show content when expanded
        if (m_content) {
            m_content->setVisible(true);
        }
        
        Log::info("WindowPanel '" + m_title + "' expanded");
    }
    
    setDropPassThrough(m_minimized); // a sound dropped below the title bar lands on what is there
    
    // Notify parent to relayout
    if (m_onMinimizeToggle) {
        m_onMinimizeToggle(m_minimized);
    }
    
    layoutContent();
}

void WindowPanel::setMaximized(bool maximized) {
    if (m_maximized == maximized) return;
    
    // Clear minimized state when maximizing
    if (maximized && m_minimized) {
        setMinimized(false);
    }
    
    m_maximized = maximized;
    
    if (m_maximizeIcon) m_maximizeIcon->setVisible(!m_maximized);
    if (m_restoreIcon) m_restoreIcon->setVisible(m_maximized);
    
    // Notify parent to handle fullscreen layout
    if (m_onMaximizeToggle) {
        m_onMaximizeToggle(m_maximized);
    }
    
    Log::info("WindowPanel '" + m_title + (m_maximized ? "' maximized" : "' restored"));
}

void WindowPanel::toggleMinimize() {
    setMinimized(!m_minimized);
}

void WindowPanel::toggleMaximize() {
    setMaximized(!m_maximized);
}

void WindowPanel::setTitle(const std::string& title) {
    m_title = title;
}

// Motion (owner-approved spec, 13 Dec 2026): a panel fades in and grows from 97% when it opens, and fades out to 98%
// when it closes. Logically a close is immediate (hidden at once: no clicks, keys or logic see a half-closed panel); the
// fading copy is drawn by renderClosing() from its layer for the length of the close.
void WindowPanel::setVisible(bool visible) {
    const auto& theme = AestraUI::NUIThemeManager::getInstance().getCurrentTheme();
    m_motion.setDurations(theme.durationNormal, theme.durationFast);
    const bool was = isVisible();
    if (visible && (!was || m_motion.closing())) {
        m_motion.open();
        m_motionLast = {};
    } else if (!visible && was) {
        m_motion.close();
        m_motionLast = {};
    }
    AestraUI::NUIComponent::setVisible(visible);
    if (!visible && was)
        onClosed();
}

float WindowPanel::motionStep() {
    const auto now = std::chrono::steady_clock::now();
    const float dt = m_motionLast.time_since_epoch().count() == 0
                         ? 0.0f
                         : std::min(0.1f, std::chrono::duration<float>(now - m_motionLast).count()); // a stall never skips the motion
    m_motionLast = now;
    m_motion.update(dt);
    return dt;
}

void WindowPanel::renderWithMotion(AestraUI::NUIRenderer& renderer) {
    const auto b = getBounds();
    const float s = m_motion.scale();
    const float cx = b.x + b.width * 0.5f, cy = b.y + b.height * 0.5f;
    const float base = renderer.opacityBase();
    renderer.pushTransform(cx * (1.0f - s), cy * (1.0f - s), s); // scale about the panel's centre
    renderer.setOpacityBase(base * m_motion.amount());
    renderShown(renderer);
    renderer.setOpacityBase(base);
    renderer.popTransform();
}

void WindowPanel::renderShown(AestraUI::NUIRenderer& renderer) {
    // Rolled up it is a title bar and nothing else: what a panel draws for itself (the Arsenal's header, ruler and rows)
    // stayed on screen (owner, 27 Dec 2026).
    auto shape = getBounds();
    if (m_minimized) shape.height = m_titleBarHeight;
    if (!m_fullWindow) AestraUI::Depth::beginWindow(renderer, shape);
    if (m_minimized) renderPanel(renderer);
    else renderContent(renderer);
    if (!m_fullWindow) AestraUI::Depth::endWindow(renderer, shape);
}

void WindowPanel::onRender(AestraUI::NUIRenderer& renderer) {
    if (!m_motion.moving()) {
        renderShown(renderer);
        return;
    }
    motionStep();
    renderWithMotion(renderer);
    setDirty(true); // the next frame carries the motion on
}

bool WindowPanel::renderClosing(AestraUI::NUIComponent& layer, AestraUI::NUIRenderer& renderer) {
    bool active = false;
    for (const auto& child : layer.getChildren()) {
        auto* panel = dynamic_cast<WindowPanel*>(child.get());
        if (!panel || panel->isVisible() || !panel->m_motion.closing()) continue;
        panel->motionStep();
        if (!panel->m_motion.closing()) continue; // done this frame
        panel->renderWithMotion(renderer);
        active = true;
    }
    return active;
}

bool WindowPanel::hides(const AestraUI::NUIRect& area) const {
    if (!isVisible() || m_minimized || m_motion.moving()) return false; // opening, it is smaller and see-through
    constexpr float kEps = 0.5f;
    const auto b = getBounds();
    return b.x <= area.x + kEps && b.y <= area.y + kEps && b.right() >= area.right() - kEps && b.bottom() >= area.bottom() - kEps;
}

void WindowPanel::renderPanel(AestraUI::NUIRenderer& renderer) {
    auto& theme = AestraUI::NUIThemeManager::getInstance();
    auto bounds = getBounds();
    // The key-owner tick: 3 x 10 px, rounded, accent, in the padding before the title (or the header's first control).
    // It is there or it is not, so it reads by shape as well as colour; nothing moves when it appears.
    const bool ownsKeys = m_keyOwnerRole != WorkspaceFocusModel::KeyOwner::None &&
                          WorkspaceFocusModel::currentKeyOwner() == m_keyOwnerRole;
    // On the title's own middle line (or that of the controls sharing the bar), and in the new look bright enough to see.
    const float titleMid = m_titleBarAccessory && m_titleBarAccessory->isVisible() ? m_titleBarAccessory->getBounds().center().y : bounds.y + m_titleBarHeight * 0.5f;
    const auto drawKeyTick = [&]() {
        if (!ownsKeys) return;
        const bool skin = AestraUI::Skin::dark();
        const float x = std::round(bounds.x) + (skin ? 4.0f : 5.0f), y = std::round(titleMid - (skin ? 4.0f : 5.0f));
        renderer.fillRoundedRect({x, y, 3.0f, skin ? 9.0f : 10.0f}, 1.5f, theme.getColor(skin ? "textPrimary" : "selected"));
    };
    
    // Draw title bar
    AestraUI::NUIRect titleBarRect(bounds.x, bounds.y, bounds.width, m_titleBarHeight);
    m_titleBarBounds = titleBarRect;
    
    // Unified panel shell + flat titlebar treatment
    // The frame is square (owner, 21 Nov): a 2 px rounded corner clipped by the window or its neighbour left a curved stub of the
    // border at the corner, a line that curves in and is not complete. Square corners make every edge a whole line.
    // The body is the bed (backgroundPrimary, the page's #0a0a0a in Ink): rows, cards and keys rise from it as lighter
    // surfaces instead of sitting inside a flat mid-grey slab. The border keeps the frame.
    const char* surface = AestraUI::Skin::on() ? "backgroundSecondary" : "backgroundPrimary";
    auto bodyColor = theme.getColor(surface);
    // Title bar shares the transport bar's charcoal (backgroundSecondary) so all
    // docked-panel chrome reads as one consistent surface.
    auto titleBarColor = theme.getColor(surface); // the panel surface: the header is part of it, separated by the border line
    auto borderColor = theme.getColor("border");
    // The title-bar glyphs follow the theme drawn now, not the one the panel was built under: panels are built before
    // a saved light theme applies, which left near-white glyphs on a light bar (polish pass).
    const auto glyphInk = theme.getColor("textPrimary").withAlpha(0.92f);
    for (const auto& icon : {m_minimizeIcon, m_maximizeIcon, m_restoreIcon, m_closeIcon})
        if (icon) icon->setColor(glyphInk);

    // Flat: no panel drop shadow — border + surface separation carry the frame.

    if (m_fullWindow) {
        // The editor's own frame: the bed under everything, the header in the panel colour, one line under it.
        renderer.fillRect(bounds, theme.getColor("backgroundPrimary"));
        renderer.fillRect(titleBarRect, titleBarColor);
        renderer.drawLine(AestraUI::NUIPoint(bounds.x, bounds.y + m_titleBarHeight - 0.5f),
                          AestraUI::NUIPoint(bounds.right(), bounds.y + m_titleBarHeight - 0.5f), 1.0f, borderColor);
        renderChildren(renderer);
        drawKeyTick();
        if (m_closeButton && m_closeButton->isVisible()) {
            const auto cb = m_closeButton->getBounds();
            // Four whole-pixel lines, so every corner is closed: the renderer's 1 px strokeRect left one corner of this outline
            // open at a fractional position (a broken stub on the piano roll's close button, owner 21 Nov).
            const float ox = std::round(cb.x), oy = std::round(cb.y), ow = std::round(cb.width), oh = std::round(cb.height);
            renderer.fillRect({ox, oy, ow, 1.0f}, borderColor);
            renderer.fillRect({ox, oy + oh - 1.0f, ow, 1.0f}, borderColor);
            renderer.fillRect({ox, oy + 1.0f, 1.0f, oh - 2.0f}, borderColor);
            renderer.fillRect({ox + ow - 1.0f, oy + 1.0f, 1.0f, oh - 2.0f}, borderColor);
            if (m_closeIcon) {
                const float iconSize = 12.0f;
                m_closeIcon->setBounds({cb.x + (cb.width - iconSize) * 0.5f, cb.y + (cb.height - iconSize) * 0.5f,
                                        iconSize, iconSize});
                m_closeIcon->onRender(renderer);
            }
        }
        return;
    }

    // Draw content background
    if (!m_minimized) {
        renderer.fillRect(bounds, bodyColor);
        renderer.fillRect(titleBarRect, titleBarColor);
        // The divider runs the full width inside the frame, so it meets the sides in a T (PanelFrame.h).
        if (!AestraUI::Skin::dark()) renderer.fillRect(Aestra::PanelFrame::divider(bounds, m_titleBarHeight), borderColor.withAlpha(0.72f));
    } else {
        // Minimized: titlebar only
        renderer.fillRect(titleBarRect, titleBarColor);
    }
    
    // Draw title text
    auto textColor = theme.getColor("textSecondary"); // Use secondary text color
    float fontSize = 11.0f; // the 11 px capitals the Arsenal header already uses, on every panel
    const std::string caps = AestraUI::Skin::label(m_title);
    if (AestraUI::Skin::on()) { fontSize = 12.5f; textColor = theme.getColor("textPrimary"); }
    auto titleSize = renderer.measureText(caps, fontSize);
    float textX = bounds.x + 12.0f;
    // On one line with the controls that share the title bar.
    float textY = renderer.labelTop(titleMid, fontSize, bounds.y + (m_titleBarHeight - titleSize.height) * 0.5f);
    renderer.drawText(caps, AestraUI::NUIPoint(textX, textY), fontSize, textColor);
    drawKeyTick();
    
    // Render children (content + buttons)
    renderChildren(renderer);

    const auto drawButtonIcon = [&renderer](const std::shared_ptr<AestraUI::NUIButton>& button,
                                            const std::shared_ptr<AestraUI::NUIIcon>& icon) {
        if (!button || !icon || !button->isVisible()) return;
        auto b = button->getBounds();
        const float iconSize = 14.0f;
        icon->setBounds({
            b.x + (b.width - iconSize) * 0.5f,
            b.y + (b.height - iconSize) * 0.5f,
            iconSize,
            iconSize
        });
        icon->onRender(renderer);
    };

    drawButtonIcon(m_minimizeButton, m_minimizeIcon);
    drawButtonIcon(m_maximizeButton, m_maximized ? m_restoreIcon : m_maximizeIcon);
    drawButtonIcon(m_closeButton, m_closeIcon);

    // The frame last, as one closed rectangle of whole-pixel lines: the content fills the panel's whole width below the title
    // bar, so a frame drawn before it was painted over on the left, right and bottom (QA 6 Dec; WindowPanelFrameOnTopTest).
    if (!AestraUI::Skin::dark()) Aestra::PanelFrame::draw(renderer, m_minimized ? titleBarRect : bounds, borderColor);
}

void WindowPanel::onResize(int width, int height) {
    layoutContent();
}

bool WindowPanel::onMouseEvent(const AestraUI::NUIMouseEvent& event) {
    if (!isVisible() || !isEnabled()) return false;

    if (m_contextual && event.pressed && event.button == AestraUI::NUIMouseButton::Left &&
        !getShownBounds().contains(event.position) && m_onOutsidePress) {
        m_onOutsidePress();
    }

    if (event.pressed) {
        // The overlay layer forwards every press to every visible panel so that
        // clicks over empty overlay area pass through to the workspace. Only
        // raise the panel when the press actually lands inside its bounds;
        // otherwise any click on the transport bar would pop every panel to
        // the front.
        if (getShownBounds().contains(event.position)) { // both window-absolute
            bringToFront();
        }
    }

    if (m_resizing) {
        if (event.released && event.button == AestraUI::NUIMouseButton::Left) {
            m_resizing = false;
            m_resizeEdges = ResizeNone;
            if (m_onResizeEnd) m_onResizeEnd();
            return true;
        }

        if (event.button == AestraUI::NUIMouseButton::None) {
            const auto delta = event.position - m_resizeStartPos;
            AestraUI::NUIRect proposed = m_resizeStartBounds;

            if (m_resizeEdges & ResizeLeft) {
                proposed.x = m_resizeStartBounds.x + delta.x;
                proposed.width = m_resizeStartBounds.width - delta.x;
            }
            if (m_resizeEdges & ResizeRight) {
                proposed.width = m_resizeStartBounds.width + delta.x;
            }
            if (m_resizeEdges & ResizeTop) {
                proposed.y = m_resizeStartBounds.y + delta.y;
                proposed.height = m_resizeStartBounds.height - delta.y;
            }
            if (m_resizeEdges & ResizeBottom) {
                proposed.height = m_resizeStartBounds.height + delta.y;
            }

            if (proposed.width < m_minPanelWidth) {
                if (m_resizeEdges & ResizeLeft) {
                    proposed.x = m_resizeStartBounds.right() - m_minPanelWidth;
                }
                proposed.width = m_minPanelWidth;
            }
            if (proposed.height < m_minPanelHeight) {
                if (m_resizeEdges & ResizeTop) {
                    proposed.y = m_resizeStartBounds.bottom() - m_minPanelHeight;
                }
                proposed.height = m_minPanelHeight;
            }

            if (m_onResizeMove) {
                m_onResizeMove(proposed);
            } else {
                setBounds(proposed);
            }
            return true;
        }
    }

    // Title-bar drag handling (panels can float independently of the playlist layout).
    if (m_draggingTitleBar) {
        if (event.released && event.button == AestraUI::NUIMouseButton::Left) {
            m_draggingTitleBar = false;

            if (m_onDragEnd) {
                m_onDragEnd();
            }
            return true;
        }

        // Dragging (mouse move events set button = None)
        if (event.button == AestraUI::NUIMouseButton::None) {
            if (m_onDragMove) {
                m_onDragMove(event.position);
            }
            return true;
        }
    }

    if (event.pressed && event.button == AestraUI::NUIMouseButton::Left) {
        // Anything in the title bar that is itself interactive: the window
        // buttons, and the accessory strip when a panel has put its controls up
        // here. Edge-resize, drag and double-click-maximize must all decline
        // these, because this whole branch runs BEFORE children are offered the
        // event and returns true — so without this test a click on an accessory
        // control starts a window drag/resize and the control never sees it at all.
        const auto onTitleBarControl = [this](const AestraUI::NUIPoint& p) {
            if (m_closeButton && m_closeButton->getBounds().contains(p)) return true;
            if (m_maximizeButton && m_maximizeButton->getBounds().contains(p)) return true;
            if (m_minimizeButton && m_minimizeButton->getBounds().contains(p)) return true;
            if (m_titleBarAccessory && m_titleBarAccessory->isVisible() &&
                m_titleBarAccessory->getBounds().contains(p)) {
                return true;
            }
            return false;
        };

        // Edge/corner resize handling (skip when minimized/maximized).
        if (!m_minimized && !m_maximized && !m_locked && !onTitleBarControl(event.position)) {
            const int edges = getResizeEdgesAtPoint(event.position);
            if (edges != ResizeNone) {
                m_resizing = true;
                m_resizeEdges = edges;
                m_resizeStartPos = event.position;
                m_resizeStartBounds = getBounds();
                if (m_onResizeStart) m_onResizeStart();
                return true;
            }
        }

        // Double-click the title bar to toggle maximize (excluding its controls).
        bool insideTitle = m_titleBarBounds.contains(event.position);

        auto now = std::chrono::steady_clock::now();
        auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - m_lastTitleBarClickTime).count();
        const bool manualDoubleClick = elapsedMs > 0 && elapsedMs < 350;
        if ((event.doubleClick || manualDoubleClick) && insideTitle && !m_fullWindow) {
            if (!onTitleBarControl(event.position)) {
                toggleMaximize();
                m_lastTitleBarClickTime = std::chrono::steady_clock::time_point{};
                return true;
            }
        }

        // Start dragging when the title bar is clicked (excluding its controls). A docked panel stays put.
        if (insideTitle && !m_locked) {
            if (!onTitleBarControl(event.position)) {
                m_lastTitleBarClickTime = now;
                m_userPositioned = true;
                m_draggingTitleBar = true;
                if (m_onDragStart) {
                    m_onDragStart(event.position);
                }
                return true;
            }
        }
    }

    if (event.pressed && event.button == AestraUI::NUIMouseButton::Right && m_onMenuRequested &&
        m_titleBarBounds.contains(event.position) && !m_closeButton->getBounds().contains(event.position)) {
        m_onMenuRequested(event.position);
        return true;
    }

    // Let children handle events (buttons, content, etc.)
    const bool handledByChildren = AestraUI::NUIComponent::onMouseEvent(event);
    if (handledByChildren) return true;

    // Consume events that occur inside the panel bounds to prevent "click-through"
    if (getShownBounds().contains(event.position)) return true;

    return false;
}


void WindowPanel::setFullWindow(bool fullWindow) {
    if (m_fullWindow == fullWindow) return;
    m_fullWindow = fullWindow;
    m_locked = fullWindow; // no title-bar drag, no edge resize
    if (m_minimizeButton) m_minimizeButton->setVisible(!fullWindow);
    if (m_maximizeButton) m_maximizeButton->setVisible(!fullWindow);
    if (fullWindow) {
        m_minimized = false;
        setDropPassThrough(false);
        m_maximized = false;
    }
    layoutContent();
    setDirty(true);
}

void WindowPanel::setTitleBarAccessory(std::shared_ptr<AestraUI::NUIComponent> accessory, float preferredHeight,
                                       float titleZoneWidth) {
    if (m_titleBarAccessory) {
        removeChild(m_titleBarAccessory);
    }
    m_titleBarAccessory = std::move(accessory);
    m_accessoryHeight = std::max(0.0f, preferredHeight);
    m_accessoryTitleZone = std::max(0.0f, titleZoneWidth);

    if (m_titleBarAccessory) {
        addChild(m_titleBarAccessory);
        // Padding above and below matches the window buttons' own inset, so the
        // accessory sits on the same optical line as them.
        m_titleBarHeight = std::max(kDefaultTitleBarHeight, m_accessoryHeight + 8.0f);
    } else {
        m_titleBarHeight = kDefaultTitleBarHeight;
    }
    layoutContent();
    setDirty(true);
}

void WindowPanel::layoutContent() {
    using namespace AestraUI::Layout;

    auto bounds = getBounds();
    const float panelWidth = std::max(100.0f, bounds.width);
    // Guarantees the content band below is never under 20px BEFORE the split
    // even runs — splitVertical's own clamp only refuses a negative height, on
    // purpose (that clamp is a real invariant; a 20px floor is this panel's
    // policy, not the algorithm's). Enforcing the floor here, once, is why
    // the split below needs no separate floor of its own.
    const float panelHeight = std::max(m_titleBarHeight + 20.0f, bounds.height);
    const float buttonSize = std::max(18.0f, m_titleBarHeight - 8.0f);
    const float buttonPadding = 4.0f;

    // bounds_ is window-absolute on this codepath; localToWindow adds the
    // panel's own absolute origin to every child rect, so this panel's origin is where every
    // layout-space computation below re-enters window space.
    const NUIWindowPoint panelOrigin(bounds.x, bounds.y);

    // AESTRA_LAYOUT_TRACE=window.<title> or =all (V8-X2b criterion 4).
    auto* trace = layoutRecorderFor("window." + m_title);
    if (trace) {
        trace->beginPass(panelOrigin);
        trace->scope("buttons");
    }

    const NUILocalRect titleBar(0.0f, 0.0f, panelWidth, m_titleBarHeight);
    m_titleBarBounds = localToWindow(titleBar, panelOrigin).raw();

    // Layout buttons right-to-left: Close, Maximize, Minimize — nearest-to-
    // the-edge first, exactly what arrangeTrailingRow's item order expects.
    const std::vector<float> buttonWidths{buttonSize, buttonSize, buttonSize};
    const auto buttonRects = arrangeTrailingRow(titleBar, buttonWidths, buttonSize, buttonPadding, buttonPadding, trace);

    if (m_fullWindow) {
        // One boxed close button, 28 px, 14 px in from the right edge, centred on the header (board A + C).
        constexpr float kClose = 28.0f;
        const NUILocalRect closeRect(panelWidth - 14.0f - kClose, (m_titleBarHeight - kClose) * 0.5f, kClose, kClose);
        if (m_closeButton) m_closeButton->setBounds(localToWindow(closeRect, panelOrigin).raw());
        if (m_titleBarAccessory) {
            const float accessoryW = std::floor(std::max(0.0f, closeRect.x - 14.0f));
            const NUILocalRect accessoryRect(0.0f, 0.0f, accessoryW, m_titleBarHeight);
            m_titleBarAccessory->setBounds(localToWindow(accessoryRect, panelOrigin).raw());
            m_titleBarAccessory->onResize(static_cast<int>(accessoryW), static_cast<int>(m_titleBarHeight));
        }
    } else if (m_closeButton) {
        m_closeButton->setBounds(localToWindow(buttonRects[0], panelOrigin).raw());
    }
    if (m_maximizeButton) {
        m_maximizeButton->setBounds(localToWindow(buttonRects[1], panelOrigin).raw());
    }
    if (m_minimizeButton) {
        m_minimizeButton->setBounds(localToWindow(buttonRects[2], panelOrigin).raw());
    }

    // Accessory occupies the title bar between the title text and the window
    // buttons. Computed from the same titleBar rect the buttons use, so the
    // three cannot drift apart.
    if (m_titleBarAccessory && !m_fullWindow) {
        const float buttonsWidth = buttonSize * 3.0f + buttonPadding * 4.0f;
        const float accessoryX = m_accessoryTitleZone;
        // Whole pixels: onResize() below takes ints, and NUIComponent::onResize re-applies the
        // truncated size. A fractional width flipped the toolbar between the two every layout
        // pass (916.56 <-> 916), so the piano roll never went idle (SPEC 3 §4).
        const float accessoryW = std::floor(std::max(0.0f, panelWidth - accessoryX - buttonsWidth));
        const float accessoryH = std::min(m_accessoryHeight, m_titleBarHeight);
        const float accessoryY = (m_titleBarHeight - accessoryH) * 0.5f;
        const NUILocalRect accessoryRect(accessoryX, accessoryY, accessoryW, accessoryH);
        m_titleBarAccessory->setBounds(localToWindow(accessoryRect, panelOrigin).raw());
        m_titleBarAccessory->onResize(static_cast<int>(accessoryW), static_cast<int>(accessoryH));
    }

    // Layout content (below title bar)
    if (m_content && !m_minimized) {
        const NUILocalRect panelLocal(0.0f, 0.0f, panelWidth, panelHeight);
        if (trace) {
            trace->scope("panel");
        }
        const NUIVerticalSplit split = splitVertical(panelLocal, m_titleBarHeight, trace);

        m_content->setBounds(localToWindow(split.trailing, panelOrigin).raw());

        // Trigger content's internal layout
        m_content->onResize(static_cast<int>(split.trailing.width), static_cast<int>(split.trailing.height));
    }
    finishLayoutPass(trace);
}

void WindowPanel::onMinimizeClicked() {
    m_lastTitleBarClickTime = std::chrono::steady_clock::time_point{};
    toggleMinimize();
}

void WindowPanel::onMaximizeClicked() {
    m_lastTitleBarClickTime = std::chrono::steady_clock::time_point{};
    toggleMaximize();
}

void WindowPanel::onCloseClicked() {
    if (m_onClose) {
        m_onClose();
    }
}

void WindowPanel::setMinimumPanelSize(float width, float height) {
    m_minPanelWidth = std::max(100.0f, width);
    m_minPanelHeight = std::max(m_titleBarHeight + 40.0f, height);
}

AestraUI::NUICursorStyle WindowPanel::getResizeCursorStyleForPoint(const AestraUI::NUIPoint& point) const {
    if (!isVisible() || !isEnabled() || m_minimized || m_maximized || m_locked) {
        return AestraUI::NUICursorStyle::Arrow;
    }

    const int edges = (m_resizing && m_resizeEdges != ResizeNone)
        ? m_resizeEdges
        : getResizeEdgesAtPoint(point);
    return cursorStyleForResizeEdges(edges);
}

int WindowPanel::getResizeEdgesAtPoint(const AestraUI::NUIPoint& point) const {
    constexpr float kResizeHit = 7.0f;
    const auto b = getBounds();
    if (!b.contains(point)) return ResizeNone;

    int edges = ResizeNone;
    if (std::abs(point.x - b.x) <= kResizeHit) edges |= ResizeLeft;
    if (std::abs(point.x - b.right()) <= kResizeHit) edges |= ResizeRight;
    if (std::abs(point.y - b.y) <= kResizeHit) edges |= ResizeTop;
    if (std::abs(point.y - b.bottom()) <= kResizeHit) edges |= ResizeBottom;
    return edges;
}

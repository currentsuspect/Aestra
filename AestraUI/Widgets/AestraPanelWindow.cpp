// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AestraPanelWindow.h"
#include "PluginEditRecorder.h"
#include "../Graphics/ButtonShape.h"
#include "Helpers/PanelReach.h"
#include "Plugin/PluginHost.h"
#include "../Platform/NUIPlatformBridge.h"
#include "NUIThemeSystem.h"
#include "NUIRenderer.h"
#include "PluginEditorKit.h"
#include "../../AestraPlat/include/AestraInputTrace.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace AestraUI {

namespace {
std::vector<const AestraPanelWindow*>& livePanels() {
    static std::vector<const AestraPanelWindow*> panels;
    return panels;
}
} // namespace

const AestraPanelWindow* AestraPanelWindow::panelContaining(const NUIPoint& p) {
    for (const auto* panel : livePanels())
        if (panel->isVisible() && panel->isInsideForOutsideClick(p)) return panel;
    return nullptr;
}

AestraPanelWindow::AestraPanelWindow()
{
    livePanels().push_back(this);
    cacheThemeColors();
}

AestraPanelWindow::~AestraPanelWindow()
{
    auto& panels = livePanels();
    panels.erase(std::remove(panels.begin(), panels.end(), this), panels.end());
    // Torn down mid-drag: cancel the capture so the bridge never routes to a
    // dangling owner and the cursor is never stranded hidden.
    if (m_platformBridge && m_platformBridge->isCursorCaptureOwner(this)) {
        m_platformBridge->cancelCursorCapture();
    }
}



void AestraPanelWindow::beginKnobCapture(const NUIPoint& knobCenter, const NUIPoint& grabPos)
{
    if (!m_platformBridge) return;
    m_captureKnobCenter = knobCenter;
    m_platformBridge->beginCursorCapture(
        this, AestraUI::NUICursorRestorePolicy::GrabOrigin, // the pointer comes back exactly where it was pressed (owner, 13 Dec 2026)
        static_cast<int>(grabPos.x), static_cast<int>(grabPos.y));
}

void AestraPanelWindow::endKnobCapture()
{
    if (!m_platformBridge) return;
    m_platformBridge->endCursorCapture(
        static_cast<int>(m_captureKnobCenter.x), static_cast<int>(m_captureKnobCenter.y));
}

float AestraPanelWindow::knobDragStep(const NUIMouseEvent& event, float rangePx) const
{
    // Shift = surgical precision (quarter speed). Held state is read per frame
    // so it can be toggled mid-drag. Default (no modifier) speed is unchanged.
    constexpr float kFineDragScale = 0.25f;
    const float fine = (event.modifiers & NUIModifiers::Shift) ? kFineDragScale : 1.0f;
    return (-event.delta.y / rangePx) * fine;
}

bool AestraPanelWindow::handleKnobDrag(const NUIMouseEvent& event, const KnobTarget* targets, size_t count,
                                       float rangePx, const std::function<float(uint32_t)>& get,
                                       const std::function<void(uint32_t, float)>& set) {
    if (m_knobDragParam >= 0) {
        // Only the button that grabbed the knob lets go of it. A synthetic
        // release (focus loss, cancelled capture) always does, so nothing is
        // left captured.
        if (event.released && (event.button == NUIMouseButton::Left || event.synthetic)) {
            endKnobCapture();
            m_knobDragParam = -1;
            return true;
        }
        if (event.button == NUIMouseButton::None) {
            // Service-owned frame delta (up = increase), accumulated into the
            // current value, so total travel matches an absolute mapping.
            const uint32_t id = static_cast<uint32_t>(m_knobDragParam);
            set(id, std::clamp(get(id) + knobDragStep(event, rangePx), 0.0f, 1.0f));
            setDirty();
            return true;
        }
    }
    for (size_t i = 0; i < count; ++i)
        if (knobMenuAt(event, targets[i].rect, targets[i].paramId)) return true;
    // A double-click on a knob puts it back to the plugin's default and takes no drag. Without a plugin to ask, or a
    // default for that parameter, it falls through to an ordinary press.
    if (event.pressed && event.button == NUIMouseButton::Left && event.doubleClick) {
        if (const auto plugin = m_knobPlugin.lock()) {
            for (size_t i = 0; i < count; ++i) {
                if (!targets[i].rect.contains(event.position)) continue;
                for (const auto& parameter : plugin->getParameters()) {
                    if (parameter.id != targets[i].paramId) continue;
                    set(parameter.id, std::clamp(parameter.defaultValue, 0.0f, 1.0f));
                    setDirty();
                    return true;
                }
                break;
            }
        }
    }
    if (event.pressed && event.button == NUIMouseButton::Left) {
        for (size_t i = 0; i < count; ++i) {
            const NUIRect& r = targets[i].rect;
            if (r.contains(event.position)) {
                m_knobDragParam = static_cast<int>(targets[i].paramId);
                beginKnobCapture({r.x + r.width * 0.5f, r.y + r.height * 0.5f}, event.position);
                return true;
            }
        }
    }
    return false;
}

void AestraPanelWindow::cacheThemeColors()
{
    auto& theme = NUIThemeManager::getInstance();
    m_bg = theme.getColor("backgroundPrimary");
    m_border = theme.getColor("borderSubtle");
    m_textSecondary = theme.getColor("textSecondary");
    m_textTertiary = theme.getColor("textDisabled");
    m_closeHover = theme.getColor("error").withAlpha(0.78f);
    m_closeActive = theme.getColor("error");
}

void AestraPanelWindow::setTitleAccessory(std::shared_ptr<PanelTitleAccessory> accessory)
{
    m_accessory = std::move(accessory);
    if (m_accessory) m_accessory->setHeaderMode(m_twoRowHeader);
    setDirty(true);
}

bool AestraPanelWindow::routeKeyToAccessory(const NUIKeyEvent& event)
{
    if (!m_accessory || !m_accessory->wantsKeys() || !isVisible()) return false;
    const bool used = m_accessory->onKeyEvent(event);
    if (used) setDirty(true);
    return used;
}

bool AestraPanelWindow::onKeyEvent(const NUIKeyEvent& event)
{
    if (routeKeyToAccessory(event)) return true;
    return NUIComponent::onKeyEvent(event);
}

void AestraPanelWindow::setPanelTitle(const std::string& title)
{
    m_title = title;
    setDirty(true);
}

void AestraPanelWindow::setTwoRowHeader(bool twoRow)
{
    m_twoRowHeader = twoRow;
    if (m_accessory) m_accessory->setHeaderMode(twoRow);
    setDirty(true);
}

void AestraPanelWindow::setPanelContext(const std::string& text)
{
    m_contextText = text;
    setDirty(true);
}

void AestraPanelWindow::setBadgeText(const std::string& text)
{
    m_badgeText = text;
    setDirty(true);
}

void AestraPanelWindow::setPlatformBridge(NUIPlatformBridge* bridge)
{
    m_platformBridge = bridge;
}

NUIRect AestraPanelWindow::getContentRect() const
{
    auto b = getBounds();
    return NUIRect(b.x, b.y + headerHeight(), b.width, std::max(0.0f, b.height - headerHeight()));
}

bool AestraPanelWindow::hitTestCloseButton(float x, float y) const
{
    auto b = getBounds();
    NUIRect closeBtn{b.right() - (m_twoRowHeader ? 30.0f : 28.0f), b.y + 4.0f, 24.0f, 24.0f};
    return closeBtn.contains({x, y});
}

bool AestraPanelWindow::hitTestTitleBar(float x, float y) const
{
    auto b = getBounds();
    return y >= b.y && y < b.y + TITLE_BAR_H && x >= b.x && x < b.right();
}

void AestraPanelWindow::drawTitleBar(NUIRenderer& renderer)
{
    auto b = getBounds();
    if (b.isEmpty()) return;

    if (m_twoRowHeader) {
        drawTwoRowHeader(renderer);
        return;
    }

    // Bottom border only — body fillRoundedRect already covered the top area
    renderer.drawLine({b.x, b.y + TITLE_BAR_H - 0.5f},
                      {b.right(), b.y + TITLE_BAR_H - 0.5f},
                      0.5f, m_border);

    // Title text — 12px, left-aligned at x=12, vertically centered via font metrics
    if (!m_title.empty()) {
        NUIRect textRect{b.x, b.y, b.width, TITLE_BAR_H};
        float titleBaseline = renderer.calculateTextY(textRect, 12.0f);
        renderer.drawText(m_title,
                          {b.x + 12.0f, titleBaseline},
                          12.0f, m_textSecondary);
    }

    // Badge pill (right of title)
    if (!m_badgeText.empty()) {
        auto& theme = NUIThemeManager::getInstance();
        float badgeW = renderer.measureText(m_badgeText, 11.0f).width + 20.0f;
        float titleW = m_title.empty() ? 0.0f : renderer.measureText(m_title, 12.0f).width;
        NUIRect badgeRect{b.x + 12.0f + titleW + 8.0f,
                          b.y + (TITLE_BAR_H - 18.0f) * 0.5f,
                          badgeW, 18.0f};
        renderer.fillRoundedRect(badgeRect, 9.0f, theme.getColor("success").withAlpha(0.18f));
        renderer.strokeRoundedRect(badgeRect, 9.0f, 1.0f, theme.getColor("success").withAlpha(0.42f));
        renderer.drawTextCentered(m_badgeText, badgeRect, 11.0f, theme.getColor("success"));
    }

    if (m_accessory && b.width >= m_accessory->minimumWidth())
        m_accessory->render(renderer, {b.x, b.y, b.width - 32.0f, TITLE_BAR_H});

    // Close button — right-aligned at x=width-28
    NUIRect closeBtn{b.right() - 28.0f, b.y + 4.0f, 24.0f, 24.0f};
    if (m_closeHovered || m_closePressed) {
        renderer.fillRoundedRect(closeBtn, buttonRadius(closeBtn.height), m_closeHover.withAlpha(m_closePressed ? 0.35f : 0.22f));
    }
    float cx = closeBtn.x + closeBtn.width * 0.5f;
    float cy = closeBtn.y + closeBtn.height * 0.5f;
    float d = 5.0f;
    NUIColor xColor = m_closeHovered ? m_closeActive : m_textTertiary;
    renderer.drawLine({cx - d, cy - d}, {cx + d, cy + d}, 1.5f, xColor);
    renderer.drawLine({cx + d, cy - d}, {cx - d, cy + d}, 1.5f, xColor);
}

// The FD-73 header: row one is the panel's (title, where it sits, close); row two is the accessory's.
void AestraPanelWindow::drawTwoRowHeader(NUIRenderer& renderer)
{
    const auto b = getBounds();
    const auto c = EditorKit::emberColors();
    const NUIRect row1{b.x, b.y, b.width, TITLE_BAR_H};
    renderer.fillRect(row1, c.panel);
    renderer.fillRect({b.x, b.y + TITLE_BAR_H - 1.0f, b.width, 1.0f}, c.border);
    renderer.fillRect({b.x, b.y + 2.0f * TITLE_BAR_H - 1.0f, b.width, 1.0f}, c.border);

    const float cy = b.y + TITLE_BAR_H * 0.5f;
    float x = b.x + 12.0f;
    if (!m_title.empty()) x += EditorKit::drawCaps(renderer, m_title, x, cy, 12.0f, c.inkSoft) + 10.0f;
    if (!m_contextText.empty()) EditorKit::drawTextLeft(renderer, m_contextText, x, cy, 12.0f, c.inkMuted);

    const NUIRect closeBtn{b.right() - 30.0f, b.y + 4.0f, 24.0f, 24.0f};
    const bool lit = m_closeHovered || m_closePressed;
    if (lit) renderer.fillRect(closeBtn, c.raised);
    const NUIPoint ctr = closeBtn.center();
    const NUIColor ink = lit ? c.ink : c.inkSoft;
    renderer.drawLine({ctr.x - 4.0f, ctr.y - 4.0f}, {ctr.x + 4.0f, ctr.y + 4.0f}, 1.5f, ink);
    renderer.drawLine({ctr.x + 4.0f, ctr.y - 4.0f}, {ctr.x - 4.0f, ctr.y + 4.0f}, 1.5f, ink);

    if (m_accessory && b.width >= m_accessory->minimumWidth())
        m_accessory->render(renderer, {b.x, b.y + TITLE_BAR_H, b.width, TITLE_BAR_H});
}

void AestraPanelWindow::onRender(NUIRenderer& renderer)
{
    auto b = getBounds();
    if (b.isEmpty()) return;

    // Design Spec, Plugin header (locked): the window is square with no outline; it floats on its shadow.
    renderer.drawShadow(b, 0.0f, 10.0f, 24.0f, NUIThemeManager::getInstance().getColor("shadow"));
    renderer.fillRoundedRect(b, kRadius, m_bg);

    // Content area (clipped, global coordinates); graphs drawn in it get the display glass on top.
    NUIRect content = getContentRect();
    EditorKit::discardPendingGlass();
    if (!content.isEmpty()) {
        renderer.setClipRect(content);
        drawContent(renderer, content);
        EditorKit::drawPendingGlass(renderer);
        renderer.clearClipRect();
    }

    // Title bar on top of content
    drawTitleBar(renderer);
    if (m_accessory && b.width >= m_accessory->minimumWidth()) m_accessory->renderOverlay(renderer, b);
    drawOverlay(renderer);
}

bool AestraPanelWindow::onMouseEvent(const NUIMouseEvent& event)
{
    auto b = getBounds();

    // A press on an editor brings it to the front of the others. The one on top took the press first where they overlap, so this
    // is what lets an editor that sticks out from behind another be raised.
    if (event.pressed && event.button == NUIMouseButton::Left && b.contains(event.position)) {
        bringToFront();
    }

    // Hover for the editors' controls; cleared when the pointer is reported outside the window.
    const bool inside = b.contains(event.position);
    if (inside != m_hoverIn || (inside && (event.position.x != m_hoverPos.x || event.position.y != m_hoverPos.y))) {
        m_hoverIn = inside;
        m_hoverPos = event.position;
        setDirty(true);
    }

    // The accessory's popover floats over the content and may reach past the panel: it sees the pointer first.
    if (m_accessory && b.width >= m_accessory->minimumWidth() && m_accessory->onMouseEvent(event)) {
        if (m_accessory->wantsKeys()) setFocused(true); // so typed characters reach the browser or Save form
        setDirty(true);
        return true;
    }

    // Close on outside click
    if (m_closeOnOutsideClick && event.pressed && event.button == NUIMouseButton::Left
        && !isInsideForOutsideClick(event.position) && !m_isDraggingWindow && !(usedBeside() && usedBeside()(event.position))) {
        if (Aestra::InputTrace::enabled())
            Aestra::InputTrace::log("panel auto-close fired by press at (" + std::to_string(event.position.x) + "," +
                            std::to_string(event.position.y) + ") outside panel bounds (" + std::to_string(b.x) + "," +
                            std::to_string(b.y) + " " + std::to_string(b.width) + "x" + std::to_string(b.height) + ")");
        if (m_onClose) m_onClose();
        return false;
    }

    // Close button interaction
    bool overClose = hitTestCloseButton(event.position.x, event.position.y);
    if (event.pressed && event.button == NUIMouseButton::Left && overClose) {
        m_closePressed = true;
        setDirty(true);
        return true;
    }
    if (event.released && event.button == NUIMouseButton::Left && m_closePressed) {
        m_closePressed = false;
        setDirty(true);
        if (overClose && m_onClose) {
            m_onClose();
        }
        return true;
    }
    if (overClose != m_closeHovered) {
        m_closeHovered = overClose;
        setDirty(true);
    }

    if (event.pressed && event.button == NUIMouseButton::Right && m_onMenuRequested && !overClose &&
        hitTestTitleBar(event.position.x, event.position.y)) {
        m_onMenuRequested(event.position);
        return true;
    }

    // Window drag from title bar (not when docked)
    if (event.pressed && event.button == NUIMouseButton::Left && !m_locked &&
        hitTestTitleBar(event.position.x, event.position.y) && !overClose) {
        m_isDraggingWindow = true;
        m_dragStartPos = event.position;
        m_windowStartPos = {b.x, b.y};
        return true;
    }
    if (m_isDraggingWindow) {
        if (event.released && event.button == NUIMouseButton::Left) {
            if (m_enforceParentBounds) {
                m_userPositioned = true;
            }
            onDragEnd();
            if (m_onWindowDragEnd) {
                m_onWindowDragEnd();
            }
            m_isDraggingWindow = false;
            return true;
        }
        float dx = event.position.x - m_dragStartPos.x;
        float dy = event.position.y - m_dragStartPos.y;
        float newX = m_windowStartPos.x + dx;
        float newY = m_windowStartPos.y + dy;
        if (m_enforceParentBounds) {
            if (auto* parent = getParent()) {
                // The title bar stays reachable; the rest of the panel may go past the edge (PanelReach.h).
                const auto pb = parent->getBounds();
                const auto p = PanelReach::keepTitleBarReachable(newX, newY, b.width, b.height, TITLE_BAR_H,
                                                                 pb.x, pb.y, pb.width, pb.height);
                newX = p.x;
                newY = p.y;
            }
        }
        setBounds(NUIRect(newX, newY, b.width, b.height));
        return true;
    }

    return false;
}

void AestraPanelWindow::reportKnobsHeld(double deltaTime) {
    if (!m_onKnobsHeld || !m_editRecorder) return;
    const auto passOver = [this] {
        if (m_knobsRecording)
            for (const auto& [param, before] : m_knobsHeld) m_editRecorder->passOver(param);
    };
    passOver(); // up to the last move before the release
    std::vector<std::pair<uint32_t, float>> held;
    for (const uint32_t param : knobsInHand()) {
        const auto was = std::find_if(m_knobsHeld.begin(), m_knobsHeld.end(), [&](const auto& k) { return k.first == param; });
        if (was != m_knobsHeld.end()) held.push_back(*was);
        else if (const auto before = m_editRecorder->before(param)) held.push_back({param, *before});
    }
    if (held.empty() && m_knobsHeld.empty()) return;
    m_knobsHeld = std::move(held);
    m_knobsRecording = m_onKnobsHeld(m_knobsHeld, deltaTime);
    passOver();
}

void AestraPanelWindow::onUpdate(double deltaTime)
{
    NUIComponent::onUpdate(deltaTime);

    if (m_accessory && m_accessory->onUpdate(deltaTime)) repaint();
    reportKnobsHeld(deltaTime); // first: a move recorded into a curve is not an edit as well
    if (m_editRecorder) m_editRecorder->update(deltaTime, isPointerButtonHeld() || isCursorCaptureActive());
    if (EditorKit::segmentsSliding()) repaint(); // a plugin's segment thumb is on its way to its new cell

    if (!m_enforceParentBounds || isDraggingWindow()) return;

    if (auto* parent = getParent()) {
        const auto pb = parent->getBounds();
        const bool parentChanged = !m_haveParentSnapshot ||
            std::abs(pb.x - m_lastParentBounds.x) > 0.5f ||
            std::abs(pb.y - m_lastParentBounds.y) > 0.5f ||
            std::abs(pb.width - m_lastParentBounds.width) > 0.5f ||
            std::abs(pb.height - m_lastParentBounds.height) > 0.5f;
        if (parentChanged) {
            m_lastParentBounds = pb;
            m_haveParentSnapshot = true;
            enforceBoundsInParent();
        } else if (!m_haveParentSnapshot) {
            m_lastParentBounds = pb;
            m_haveParentSnapshot = true;
        }
    }
}

void AestraPanelWindow::enforceBoundsInParent(float safeMargin)
{
    auto* parent = getParent();
    if (!parent) return;

    const NUIRect pb = parent->getBounds();
    if (pb.isEmpty()) return;

    // The same rule as a drag: the title bar stays reachable after the window shrinks (PanelReach.h).
    (void)safeMargin;
    auto b = getBounds();
    const auto p = PanelReach::keepTitleBarReachable(b.x, b.y, b.width, b.height, TITLE_BAR_H, pb.x, pb.y, pb.width,
                                                     pb.height);
    const float targetX = p.x;
    const float targetY = p.y;

    if (std::abs(b.x - targetX) > 0.5f || std::abs(b.y - targetY) > 0.5f) {
        setPosition(targetX, targetY);
    }
}

} // namespace AestraUI

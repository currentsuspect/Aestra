// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "../Core/NUISkin.h"
#include "DrawnMarks.h"
#include "UIMixerToolbar.h"
#include "../Graphics/NUIDepth.h"

#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "NUISegmentedControl.h"

#include <algorithm>

namespace AestraUI {

namespace {
constexpr float kFont = 10.0f;
constexpr float kGap = 10.0f;
constexpr float kH = 20.0f;
// Below this width (a laptop mixer with the inspector open) the controls take their short forms.
constexpr float kCompactBelow = 470.0f;
} // namespace

bool UIMixerToolbar::compact() const { return getBounds().width < kCompactBelow; }
float UIMixerToolbar::segW() const { return compact() ? 46.0f : 52.0f; }
float UIMixerToolbar::toggleW() const { return compact() ? 74.0f : 128.0f; }
float UIMixerToolbar::resetW() const { return compact() ? 52.0f : 78.0f; }
float UIMixerToolbar::addW() const { return compact() ? 26.0f : 76.0f; }

NUIRect UIMixerToolbar::resetRect() const {
    const auto b = getBounds();
    return NUIRect{b.right() - resetW() - 6.0f, b.y + (b.height - kH) * 0.5f, resetW(), kH};
}

NUIRect UIMixerToolbar::groupRect() const {
    const auto r = resetRect();
    return NUIRect{r.x - kGap - toggleW(), r.y, toggleW(), kH};
}

NUIRect UIMixerToolbar::densityRect(MixerDensity d) const {
    const auto g = groupRect();
    const float left = g.x - kGap - segW() * 3.0f;
    return NUIRect{left + segW() * static_cast<float>(d), g.y, segW(), kH};
}

NUIRect UIMixerToolbar::addRect() const {
    const auto d = densityRect(MixerDensity::Wide);
    return NUIRect{d.x - kGap - addW(), d.y, addW(), kH};
}

void UIMixerToolbar::setDensity(MixerDensity density) {
    if (density == m_density) return;
    m_density = density;
    repaint();
}

void UIMixerToolbar::setGroupByOutput(bool on) {
    if (on == m_group) return;
    m_group = on;
    repaint();
}

void UIMixerToolbar::setSummary(int channelCount, bool grouped) {
    std::string text = std::to_string(channelCount) + (channelCount == 1 ? " channel" : " channels");
    if (grouped) text += " \xC2\xB7 grouped by output";
    if (text == m_summary) return;
    m_summary = std::move(text);
    repaint();
}

void UIMixerToolbar::onRender(NUIRenderer& renderer) {
    const auto b = getBounds();
    if (b.isEmpty()) return;
    auto& theme = NUIThemeManager::getInstance();
    const NUIColor text = theme.getColor("textPrimary");
    const NUIColor muted = theme.getColor("textSecondary");

    // The title and summary take only the room the controls leave: the summary shortens, then goes, then the title.
    const float room = addRect().x - 8.0f;
    const float titleW = renderer.measureText("Mixer", 11.0f).width;
    // The new look says "Mixer" once, in the window's own title.
    const bool titled = !Skin::on();
    if (titled && b.x + 8.0f + titleW <= room)
        renderer.drawText("Mixer", {b.x + 8.0f, b.y + (b.height - 11.0f) * 0.5f - 1.0f}, 11.0f, text.withAlpha(0.95f));
    const float sx = b.x + 8.0f + (titled ? titleW + 10.0f : 4.0f);
    std::string summary = m_summary;
    if (sx + renderer.measureText(summary, kFont).width > room) summary = m_summary.substr(0, m_summary.find(" \xC2\xB7"));
    if (sx + renderer.measureText(summary, kFont).width <= room)
        renderer.drawText(summary, {sx, renderer.labelTop(b.y + b.height * 0.5f, kFont, b.y + (b.height - kFont) * 0.5f - 1.0f)}, kFont, muted.withAlpha(0.8f));

    static constexpr const char* names[3] = {"Wide", "Normal", "Narrow"};
    const auto seg = NUIRect{densityRect(MixerDensity::Wide).x, densityRect(MixerDensity::Wide).y, segW() * 3.0f, kH};
    // Design Spec, Segment switch (locked): a sunk pill track, the choice on a lit thumb that slides
    // (NUISlidingIndicator + kIndicatorSpeed, as every segmented switch), flat text, quiet hover.
    Depth::bed(renderer, seg, buttonRadius(seg.height), Depth::Cut::Shallow);
    const float segCount = 3.0f;
    const float segWf = seg.width / segCount;
    const NUIRect thumb{seg.x + 2.0f + m_densityIndicator.position() * segWf, seg.y + 2.0f, segWf - 4.0f, seg.height - 4.0f};
    Depth::object(renderer, thumb, buttonRadius(thumb.height));
    for (int i = 0; i < 3; ++i) {
        const auto r = densityRect(static_cast<MixerDensity>(i));
        const bool on = static_cast<int>(m_density) == i;
        renderer.drawTextCentered(names[i], r, kFont, on || m_hover == i ? text : theme.getColor("textMuted"));
    }

    const auto g = groupRect();
    // Design Spec, Toggle (locked): a sunk pill track that fills with the accent when on, a lit thumb that slides.
    const NUIRect track{g.x + 6.0f, g.y + (g.height - 12.0f) * 0.5f, 22.0f, 12.0f};
    if (m_group) renderer.fillRoundedRect(track, 6.0f, Skin::dark() ? NUIColor(0.56f, 0.55f, 0.54f, 1.0f) : theme.getColor("primary"));
    else Depth::bed(renderer, track, 6.0f, Depth::Cut::Slot);
    const NUIRect knob{m_group ? track.right() - 10.0f : track.x + 2.0f, track.y + 2.0f, 8.0f, 8.0f};
    if (m_group && Skin::dark()) Depth::lightKey(renderer, knob, 4.0f);
    else Depth::object(renderer, knob, 4.0f);
    renderer.drawText(compact() ? "Group" : "Group by output", {track.right() + 6.0f, renderer.labelTop(g.y + g.height * 0.5f, 9.0f, g.y + (g.height - 9.0f) * 0.5f - 1.0f)}, 9.0f,
                      m_hover == 3 ? text : muted);

    // Two one-off action pills (Action group): colour pops on hover, a dip and one bounce on press.
    const auto pill = [&](const NUIRect& r, const ButtonMotion& motion, const char* label) {
        const float s = motion.scale();
        if (s != 1.0f) renderer.pushTransform((r.x + r.width * 0.5f) * (1.0f - s), (r.y + r.height * 0.5f) * (1.0f - s), s);
        const float e = motion.hover();
        if (Skin::dark()) Depth::key(renderer, r, 6.0f, e > 0.5f);
        else renderer.fillRoundedRect(r, buttonRadius(r.height),
                                      NUIColor::lerp(theme.getColor("surfaceTertiary"), theme.getColor("surfaceRaised"), e));
        Marks::centredLabel(renderer, label, r, kFont, Skin::dark() ? text : NUIColor::lerp(muted, text, e));
        if (s != 1.0f) renderer.popTransform();
    };
    pill(resetRect(), m_resetMotion, compact() ? "Reset" : "Reset peaks");
    pill(addRect(), m_addMotion, compact() ? "+" : "+ Channel");
}

void UIMixerToolbar::onUpdate(double deltaTime) {
    NUIComponent::onUpdate(deltaTime);
    const float dt = static_cast<float>(deltaTime);
    if (m_densityIndicator.sync(static_cast<float>(static_cast<int>(m_density)), dt, NUISegmentedControl::kIndicatorSpeed))
        repaint();
    const bool moving = m_resetMotion.animating() || m_addMotion.animating();
    m_resetMotion.update(dt, m_hover == 4, m_pressed == 4);
    m_addMotion.update(dt, m_hover == 5, m_pressed == 5);
    if (moving || m_resetMotion.animating() || m_addMotion.animating()) repaint();
}

void UIMixerToolbar::onMouseLeave() {
    if (m_hover != -1) { m_hover = -1; repaint(); }
    NUIComponent::onMouseLeave();
}

bool UIMixerToolbar::onMouseEvent(const NUIMouseEvent& event) {
    if (!isVisible() || !isEnabled()) return false;
    int hit = -1;
    for (int i = 0; i < 3; ++i)
        if (densityRect(static_cast<MixerDensity>(i)).contains(event.position)) hit = i;
    if (groupRect().contains(event.position)) hit = 3;
    if (resetRect().contains(event.position)) hit = 4;
    if (addRect().contains(event.position)) hit = 5;

    showHints(event, {{densityRect(static_cast<MixerDensity>(0)), "Wide channels"},
                      {densityRect(static_cast<MixerDensity>(1)), "Normal channels"},
                      {densityRect(static_cast<MixerDensity>(2)), "Narrow channels\nFits more on the screen"},
                      {groupRect(), "Group\nPuts channels that go to the same place together"},
                      {resetRect(), "Reset\nClears every peak and clip light"},
                      {addRect(), "Add a channel"}});
    if (event.button == NUIMouseButton::None) {
        if (hit != m_hover) { m_hover = hit; repaint(); }
        return false;
    }
    if (event.released) m_pressed = -1;
    if (event.pressed && event.button == NUIMouseButton::Left && hit >= 0) {
        m_pressed = hit;
        if (hit < 3) {
            const auto d = static_cast<MixerDensity>(hit);
            if (d != m_density) {
                m_density = d;
                repaint();
                if (onDensityChanged) onDensityChanged(d);
            }
        } else if (hit == 3) {
            m_group = !m_group;
            repaint();
            if (onGroupToggled) onGroupToggled(m_group);
        } else if (hit == 4) {
            if (onResetPeaks) onResetPeaks();
        } else if (onAddChannel) {
            onAddChannel();
        }
        return true;
    }
    return false;
}

} // namespace AestraUI

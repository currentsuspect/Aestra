// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "NUIMixerWidgets.h"

#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "../Platform/NUIPlatformBridge.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace AestraUI {

Fader::Fader()
{
    setOrientation(NUISlider::Orientation::Vertical);
}

PanKnob::PanKnob()
{
    setStyle(NUISlider::Style::Rotary);
    setRange(-1.0f, 1.0f);
    setValue(0.0f);
}

TrackLabel::TrackLabel()
    : text_("Insert"), color_(NUIThemeManager::getInstance().getColor("selected"))
{
}

void TrackLabel::onRender(NUIRenderer& renderer)
{
    (void)renderer;
}

void TrackLabel::setText(const std::string& text)
{
    text_ = text;
    repaint();
}

void TrackLabel::setColor(const NUIColor& color)
{
    color_ = color;
    repaint();
}

MuteButton::MuteButton()
{
    setOn(false);
}

void MuteButton::onRender(NUIRenderer& renderer)
{
    auto& theme = NUIThemeManager::getInstance();
    auto b = getBounds();
    const auto& props = theme.getCurrentTheme();
    NUIColor base = theme.getColor("muted");
    auto colors = resolveControlColors(props, {true, isHovered(), false, isOn(), isFocused()});
    NUIColor bg = colors.background;
    NUIColor border = colors.border;
    NUIColor text = colors.text;

    if (isOn()) {
        bg = base.withAlpha(0.16f);
        border = base.withAlpha(0.52f);
        text = theme.getColor("textPrimary");
    }

    renderer.fillRoundedRect(b, props.radiusM, bg);
    renderer.strokeRoundedRect(b, props.radiusM, colors.borderWidth, border);
    renderer.drawTextCentered("M", b, props.fontSizeM, text);
}

SoloButton::SoloButton()
{
    setOn(false);
}

void SoloButton::onRender(NUIRenderer& renderer)
{
    auto& theme = NUIThemeManager::getInstance();
    auto b = getBounds();
    
    const auto& props = theme.getCurrentTheme();
    NUIColor base = theme.getColor("soloed");
    auto colors = resolveControlColors(props, {true, isHovered(), false, isOn(), isFocused()});
    NUIColor bg = colors.background;
    NUIColor border = colors.border;
    NUIColor text = colors.text;

    if (isOn()) {
        bg = base.withAlpha(0.16f);
        border = base.withAlpha(0.52f);
        text = theme.getColor("textPrimary");
    }

    renderer.fillRoundedRect(b, props.radiusM, bg);
    renderer.strokeRoundedRect(b, props.radiusM, colors.borderWidth, border);
    renderer.drawTextCentered("S", b, props.fontSizeM, text);
}

ArmButton::ArmButton()
{
    setOn(false);
}

void ArmButton::onRender(NUIRenderer& renderer)
{
    auto& theme = NUIThemeManager::getInstance();
    auto b = getBounds();
    
    const auto& props = theme.getCurrentTheme();
    NUIColor base = theme.getColor("armed");
    auto colors = resolveControlColors(props, {true, isHovered(), false, isOn(), isFocused()});
    NUIColor bg = colors.background;
    NUIColor border = colors.border;
    NUIColor text = colors.text;

    if (isOn()) {
        bg = base.withAlpha(0.16f);
        border = base.withAlpha(0.52f);
        text = theme.getColor("textPrimary");
    }

    renderer.fillRoundedRect(b, props.radiusM, bg);
    renderer.strokeRoundedRect(b, props.radiusM, colors.borderWidth, border);
    
    // Circle or icon for Record? Keeping "R" for consistency but could be circle
    // Let's use a small filled circle for R to look like a rec light
    if (isOn()) {
        float cx = b.x + b.width * 0.5f;
        float cy = b.y + b.height * 0.5f;
        renderer.fillCircle({cx, cy}, 3.5f, base.withAlpha(0.92f));
    } else {
        renderer.drawTextCentered("R", b, props.fontSizeM, text);
    }
}

InsertSlot::InsertSlot() = default;

void InsertSlot::onRender(NUIRenderer& renderer)
{
    (void)renderer;
}

bool InsertSlot::onMouseEvent(const NUIMouseEvent& event)
{
    if (event.pressed && event.button == NUIMouseButton::Left)
    {
        if (onActivate_)
            onActivate_();
        return true;
    }
    return false;
}

void InsertSlot::setPluginName(const std::string& name)
{
    pluginName_ = name;
    repaint();
}

void InsertSlot::setOnActivate(std::function<void()> callback)
{
    onActivate_ = std::move(callback);
}


MeterStrip::MeterStrip()
{
    setChannelCount(2);
}

ChannelStrip::ChannelStrip()
{
    fader_ = std::make_shared<Fader>();
    panKnob_ = std::make_shared<PanKnob>();
    trackLabel_ = std::make_shared<TrackLabel>();
    muteButton_ = std::make_shared<MuteButton>();
    soloButton_ = std::make_shared<SoloButton>();
    armButton_ = std::make_shared<ArmButton>();
    meterStrip_ = std::make_shared<MeterStrip>();

    addChild(fader_);
    addChild(panKnob_);
    addChild(trackLabel_);
    addChild(muteButton_);
    addChild(soloButton_);
    addChild(armButton_);
    addChild(meterStrip_);
}

void ChannelStrip::setPlatformBridge(NUIPlatformBridge* bridge)
{
    m_platformBridge = bridge;
    if (panKnob_) {
        panKnob_->setPlatformBridge(bridge);
    }
}

void ChannelStrip::onRender(NUIRenderer& renderer)
{
    (void)renderer;
}

void ChannelStrip::addInsert()
{
    auto slot = std::make_shared<InsertSlot>();
    inserts_.push_back(slot);
    addChild(slot);
}

MixerPanel::MixerPanel() = default;

void MixerPanel::onRender(NUIRenderer& renderer)
{
    (void)renderer;
}

void MixerPanel::addChannelStrip(std::shared_ptr<ChannelStrip> strip)
{
    if (!strip)
        return;
    channels_.push_back(strip);
    addChild(strip);
}

} // namespace AestraUI

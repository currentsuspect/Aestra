// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIComponent.h"
#include "NUITypes.h"
#include <functional>
#include <string>

namespace AestraUI {

/**
 * NUIProgressBar - A progress indicator component
 * Supports determinate and indeterminate progress with various styles
 * Replaces juce::ProgressBar with AestraUI styling and theming
 */
class NUIProgressBar : public NUIComponent
{
public:
    // Progress bar styles
    enum class Style
    {
        Linear,         // Horizontal linear progress bar
        Circular,       // Circular progress indicator
        Indeterminate   // Animated indeterminate progress
    };

    // Progress bar orientations
    enum class Orientation
    {
        Horizontal,
        Vertical
    };

    NUIProgressBar();
    ~NUIProgressBar() override = default;

    // Component interface
    void onRender(NUIRenderer& renderer) override;
    void onThemeChanged(const NUIThemeProperties& theme) override;
    void onUpdate(double deltaTime) override;

    // Progress properties
    void setProgress(double progress);
    double getProgress() const { return progress_; }

    double getMinValue() const { return minValue_; }

    double getMaxValue() const { return maxValue_; }

    bool isIndeterminate() const { return indeterminate_; }

    void setAnimated(bool animated);
    bool isAnimated() const { return animated_; }

    double getAnimationSpeed() const { return animationSpeed_; }

    // Visual properties
    void setStyle(Style style);
    Style getStyle() const { return style_; }

    Orientation getOrientation() const { return orientation_; }

    void setBackgroundColor(const NUIColor& color);
    NUIColor getBackgroundColor() const { return backgroundColor_; }

    NUIColor getProgressColor() const { return progressColor_; }

    void setBorderColor(const NUIColor& color);
    NUIColor getBorderColor() const { return borderColor_; }

    void setTextColor(const NUIColor& color);
    NUIColor getTextColor() const { return textColor_; }

    void setBorderWidth(float width);
    float getBorderWidth() const { return borderWidth_; }

    float getBorderRadius() const { return borderRadius_; }

    float getThickness() const { return thickness_; }

    // Text display
    void setTextVisible(bool visible);
    bool isTextVisible() const { return textVisible_; }

    const std::string& getTextFormat() const { return textFormat_; }

    const std::string& getCustomText() const { return customText_; }

    NUIEasing getEasing() const { return easing_; }

    bool isSmoothProgress() const { return smoothProgress_; }

    double getSmoothSpeed() const { return smoothSpeed_; }

    // Utility
    void reset();
    std::string getDisplayText() const;

protected:
    // Override these for custom progress bar styles
    NUIRect slotRect() const; ///< the 6px sunk slot (Design Spec, Progress)
    virtual void drawLinearProgress(NUIRenderer& renderer);
    virtual void drawCircularProgress(NUIRenderer& renderer);
    virtual void drawIndeterminateProgress(NUIRenderer& renderer);
    virtual void drawText(NUIRenderer& renderer);

    // Animation helpers
    virtual double applyEasing(double t) const;
    virtual void updateAnimation(double deltaTime);

private:
    void triggerProgressChange();
    void triggerComplete();
    void updateIndeterminateAnimation(double deltaTime);

    // Progress values
    double progress_ = 0.0;
    double minValue_ = 0.0;
    double maxValue_ = 1.0;
    double targetProgress_ = 0.0;
    double currentProgress_ = 0.0;

    // Animation state
    bool indeterminate_ = false;
    bool animated_ = true;
    double animationSpeed_ = 1.0;
    double indeterminatePhase_ = 0.0;
    double smoothProgress_ = true;
    double smoothSpeed_ = 5.0;
    NUIEasing easing_ = NUIEasing::EaseOut;

    // Visual properties
    Style style_ = Style::Linear;
    Orientation orientation_ = Orientation::Horizontal;
    NUIColor backgroundColor_ = NUIColor::fromHex(0xff2a2d32);
    NUIColor progressColor_ = NUIColor::fromHex(0xffa855f7);
    NUIColor borderColor_ = NUIColor::fromHex(0xff666666);
    NUIColor textColor_ = NUIColor::fromHex(0xffffffff);
    bool customColors_ = false;
    float borderWidth_ = 1.0f;
    float borderRadius_ = 4.0f;
    float thickness_ = 8.0f;

    // Text properties
    bool textVisible_ = true;
    std::string textFormat_ = "{0}%";
    std::string customText_;

    // Animation timing
    double animationTime_ = 0.0;
    double animationDuration_ = 0.0;
    bool isAnimating_ = false;

    // Callbacks
    std::function<void(double)> onProgressChangeCallback_;
    std::function<void()> onCompleteCallback_;
};

} // namespace AestraUI

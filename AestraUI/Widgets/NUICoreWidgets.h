// Ã‚© 2025 Aestra Studios Ã¢â‚¬â€ All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIComponent.h"
#include "NUIButton.h"
#include "NUITextInput.h"
#include "NUIIcon.h"
#include "NUITypes.h"
#include <functional>
#include <string>
#include <vector>

namespace AestraUI {

class NUIToggle : public NUIComponent {
public:
    enum class State {
        Off,
        On,
        Disabled
    };

    NUIToggle();

    void onRender(NUIRenderer& renderer) override;
    bool onMouseEvent(const NUIMouseEvent& event) override;
    void onMouseEnter() override;
    void onMouseLeave() override;

    void setState(State state);
    State getState() const { return state_; }

    void setAnimated(bool animated);
    bool isAnimated() const { return animated_; }

    void setOnToggle(std::function<void(bool)> callback);

    bool isOn() const { return state_ == State::On; }
    void setOn(bool enabled);

private:
    void updateVisualState();

    State state_;
    bool animated_;
    bool hovered_;
    bool pressed_{false};
    std::function<void(bool)> onToggle_;
};

} // namespace AestraUI

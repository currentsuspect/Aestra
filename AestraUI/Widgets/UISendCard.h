// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIComponent.h"
#include "NUISegmentedControl.h"
#include "UIParamBar.h"

#include <functional>
#include <memory>
#include <string>

namespace AestraUI {

/**
 * @brief One send, opened under its row in the mixer inspector: where it goes, how loud, where it is tapped and whether it
 *        is heard or only drives a sidechain.
 *
 * It shows what setState() last gave it and reports what the user did; it keeps no copy of the routing.
 */
class UISendCard : public NUIComponent {
public:
    struct State {
        std::string destination;
        NUIColor color;
        float gain{1.0f}; ///< linear
        bool postFader{true};
        bool sidechain{false};
    };

    UISendCard();

    void setState(const State& state);
    /// A sidechain has no level, so its card is a row shorter.
    static float heightFor(bool sidechain);

    void onRender(NUIRenderer& renderer) override;
    bool onMouseEvent(const NUIMouseEvent& event) override;
    void onMouseLeave() override;

    std::function<void(const NUIRect& field)> onPickDestination; ///< open the list from this field
    std::function<void(float gain, bool commit)> onLevel;        ///< @p commit false while dragging
    std::function<void(bool post)> onTap;
    std::function<void(bool sidechain)> onKind;
    std::function<void()> onRemove;

    // Hit areas, for tests.
    NUIRect destinationRect() const { return m_field; }
    NUIRect removeRect() const { return m_remove; }
    NUIRect levelRect() const { return m_level->getBounds(); }
    void dropLevelDrag() { m_level->dropDrag(); } ///< the level in hand was settled elsewhere (an undo)
    float shownLevelDb() const { return m_level->value(); }
    NUIRect tapRect() const { return m_tap->getBounds(); }
    NUIRect kindRect() const { return m_kind->getBounds(); }

    /// The level bar runs from here (silent) to +12 dB, the loudest a send can be set.
    static constexpr float kMinDb = -60.0f;

private:
    void layout();

    State m_state;
    std::shared_ptr<UIParamBar> m_level;
    std::shared_ptr<NUISegmentedControl> m_tap;
    std::shared_ptr<NUISegmentedControl> m_kind;
    NUIRect m_field{}, m_remove{};
    bool m_fieldHovered{false}, m_removeHovered{false};
};

} // namespace AestraUI

// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "AestraMarkPainter.h"
#include "JustifiedText.h"
#include "NUIComponent.h"
#include "NUITypes.h"

#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace AestraUI {
class NUIRenderer;
}

namespace Aestra {

class AboutPanel : public AestraUI::NUIComponent {
public:
    AboutPanel();
    ~AboutPanel() override = default;

    void show();
    void hide();
    bool isDialogVisible() const { return m_isVisible; }

    void onRender(AestraUI::NUIRenderer& renderer) override;
    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override;
    bool onKeyEvent(const AestraUI::NUIKeyEvent& event) override;

    static constexpr const char* kProductName = "Aestra";
    static constexpr const char* kTagline = "Make music, not excuses";
    static constexpr const char* kTitle = "About";

    static const std::string& bodyText();

    /// The three readings under the logo, filled in when it opens.
    struct Facts {
        std::string version, system, sound;
    } facts;
    std::function<void(const std::string&)> onOpen; ///< a web address, or the licences file
    std::function<void()> onCopyDetails;

private:
    struct Button {
        AestraUI::NUIRect rect;
        std::string label;
        std::function<void()> action;
    };
    void layout();
    int buttonAt(const AestraUI::NUIPoint& p) const;
    void renderLetter(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& area);
    void renderLicences(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& area);

    bool m_isVisible = false;
    bool m_licences = false; ///< the right side lists what Aestra is built with instead of the letter
    int m_hovered = -1, m_pressed = -1;
    std::vector<Button> m_buttons; ///< the close cross first
    AestraUI::NUIRect m_dialogRect, m_logoRect;
    AestraMarkPainter m_mark;
    std::chrono::steady_clock::time_point m_shownAt{};
};

} // namespace Aestra

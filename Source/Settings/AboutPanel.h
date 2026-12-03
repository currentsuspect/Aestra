// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "JustifiedText.h"
#include "NUIComponent.h"
#include "NUISVGParser.h"
#include "NUITypes.h"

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

private:
    void drawJustified(AestraUI::NUIRenderer& renderer, const std::string& text, const AestraUI::NUIRect& area,
                       float fontSize, float lineHeight, const AestraUI::NUIColor& color);

    bool m_isVisible = false;
    bool m_closeHovered = false;
    AestraUI::NUIRect m_dialogRect;
    std::shared_ptr<AestraUI::NUISVGDocument> m_logo;
};

} // namespace Aestra

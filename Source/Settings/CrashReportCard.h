// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "ModalSheet.h"
#include "../AestraUI/Widgets/HistorySheet.h"

#include <array>
#include <functional>
#include <string>
#include <vector>

namespace Aestra {

/**
 * @brief After a crash: may Aestra send a report about it? Asked for every crash (owner, 28 Dec 2026).
 *
 * Only the Send button sends. Escape and the cross mean no, and Enter does nothing: a key meant for something else must
 * not send anything. "See what is in it" shows the report itself, word for word.
 */
class CrashReportCard : public ModalSheet {
public:
    CrashReportCard() { setVisible(false); }

    /// @p hasDump: it holds a memory dump, which the question must say (Windows).
    void show(std::string report, bool hasDump, std::function<void(bool send)> onAnswer);
    bool isDialogVisible() const override { return m_visible; }

    void onRender(AestraUI::NUIRenderer& renderer) override;
    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override;
    bool onKeyEvent(const AestraUI::NUIKeyEvent& event) override;
    bool onCharacter(unsigned int, AestraUI::NUIModifiers) override { return true; }

private:
    enum Control { None = -1, Send, See, Dont, Close, kControls };

    void layout(AestraUI::NUIRenderer* renderer);
    void scrollTo(float y);
    Control at(AestraUI::NUIPoint point) const;
    std::string seeLabel() const { return m_open ? "Hide it" : "See what is in it"; }
    void answer(bool send);

    std::string m_report, m_message;
    std::function<void(bool)> m_onAnswer;
    std::vector<std::string> m_titleLines, m_messageLines, m_reportLines;
    float m_reportWrappedAt = -1.0f; ///< the width m_reportLines is for: a long log is wrapped once, not every frame
    AestraUI::NUIRect m_card, m_reportRect;
    std::array<AestraUI::NUIRect, kControls> m_controls{};
    float m_scroll = 0.0f;
    Control m_hovered = None, m_pressed = None;
    bool m_visible = false, m_open = false;
};

} // namespace Aestra

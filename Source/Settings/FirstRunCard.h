// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "ModalSheet.h"
#include "../Core/FirstRun.h"

#include <functional>
#include <string>
#include <vector>

namespace Aestra {

/**
 * @brief Muse's greeting, shown once (SPEC-021 v1): hello, two questions, what was set.
 *
 * Nothing is chosen for the person: a question starts with no answer lit, and a skipped one stays unanswered. Nothing
 * is set until Start, so Back always works. Arrows and Enter answer; Esc skips the rest.
 */
class FirstRunCard : public ModalSheet {
public:
    enum class Step { Hello, Experience, MakeFirst, Setup };

    FirstRunCard();

    void show(std::string demoNote);
    bool isDialogVisible() const override { return m_shown; }
    /// Start: the answers, after the card has gone.
    void setOnStart(std::function<void(const FirstRunAnswers&)> callback) { m_onStart = std::move(callback); }

    void onRender(AestraUI::NUIRenderer& renderer) override;
    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override;
    bool onKeyEvent(const AestraUI::NUIKeyEvent& event) override;
    bool onCharacter(unsigned int, AestraUI::NUIModifiers) override { return true; }

    Step step() const { return m_step; }
    const FirstRunAnswers& answers() const { return m_answers; }

private:
    enum class Role { Primary, Secondary, Option, Quiet };
    /// Everything that can be pressed on the current step, in arrow-key order.
    struct Item {
        Role role;
        std::string label;
        std::string note;
        bool chosen = false;
        std::function<void()> press;
        AestraUI::NUIRect rect{};
    };

    void go(Step step);
    void buildItems();
    void layout(AestraUI::NUIRenderer& renderer);
    void start();
    int itemAt(const AestraUI::NUIPoint& at) const;
    std::string headline() const;

    bool m_shown = false;
    Step m_step = Step::Hello;
    FirstRunAnswers m_answers;
    std::string m_demoNote;
    std::vector<Item> m_items;
    int m_focus = -1; ///< reached with the arrow keys
    int m_hover = -1;
    int m_pressed = -1;
    AestraUI::NUIRect m_card;
    std::vector<std::string> m_headlineLines;
    float m_headlineY = 0.0f;
    float m_rowsY = 0.0f;
    std::function<void(const FirstRunAnswers&)> m_onStart;
};

} // namespace Aestra

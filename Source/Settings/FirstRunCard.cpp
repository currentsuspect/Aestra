// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "../../AestraUI/Core/NUISkin.h"
#include "../../AestraUI/Graphics/NUIDepth.h"
#include "FirstRunCard.h"

#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "../AestraUI/Widgets/HistorySheet.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Aestra {

using namespace AestraUI;
namespace HS = AestraUI::HistorySheet;

namespace {
constexpr float kWidth = 460.0f, kPad = 32.0f, kGap = 24.0f, kHeadline = 18.0f;
constexpr float kHeaderH = 12.0f, kButtonH = 36.0f, kOptionH = 40.0f, kNotedOptionH = 52.0f, kRowH = 28.0f;

struct Choice { const char* value; const char* label; const char* note; };
constexpr Choice kExperience[] = {
    {"never", "Never", ""}, {"little", "A little", ""}, {"regular", "Yes, regularly", ""}, {"work", "It's my work", ""}};
constexpr Choice kMakeFirst[] = {{"beat", "A beat", "A new project at 140 BPM"},
                                 {"record", "Record something", "Vocals or an instrument: one audio track, armed"},
                                 {"look", "Just look around", ""}};
} // namespace

/// @p text, or as much of it as fits @p width with an ellipsis (a very narrow window).
static std::string fitted(NUIRenderer& renderer, std::string text, float size, float width) {
    if (renderer.measureText(text, size).width <= width) return text;
    while (!text.empty() && renderer.measureText(text + "...", size).width > width) HS::dropLastCharacter(text);
    return text + "...";
}

FirstRunCard::FirstRunCard() { setVisible(false); }

void FirstRunCard::show(std::string demoNote) {
    m_demoNote = std::move(demoNote);
    m_answers = {};
    m_shown = true;
    setVisible(true);
    go(Step::Hello);
}

void FirstRunCard::go(Step step) {
    m_step = step;
    m_hover = m_pressed = m_focus = -1;
    buildItems();
    // An answer given before is where the arrows pick up again after Back.
    for (size_t i = 0; i < m_items.size(); ++i)
        if (m_items[i].chosen) m_focus = static_cast<int>(i);
    setDirty(true);
}

void FirstRunCard::buildItems() {
    m_items.clear();
    const auto question = [this](const auto& choices, std::string FirstRunAnswers::* answer, Step next) {
        for (const auto& c : choices)
            m_items.push_back({Role::Option, c.label, std::string(c.value) == "look" ? m_demoNote : c.note,
                               m_answers.*answer == c.value, [this, answer, next, value = std::string(c.value)] {
                                   m_answers.*answer = value;
                                   go(next);
                               }});
    };
    switch (m_step) {
    case Step::Hello:
        m_items.push_back({Role::Primary, "Let's go", "", false, [this] { go(Step::Experience); }});
        m_items.push_back({Role::Secondary, "Skip, set me up with the usual", "", false, [this] {
                               m_answers.skipped = true;
                               go(Step::Setup);
                           }});
        break;
    case Step::Experience:
        question(kExperience, &FirstRunAnswers::experience, Step::MakeFirst);
        m_items.push_back({Role::Quiet, "Back", "", false, [this] { go(Step::Hello); }});
        m_items.push_back({Role::Quiet, "Skip", "", false, [this] {
                               m_answers.experience = "none";
                               go(Step::MakeFirst);
                           }});
        break;
    case Step::MakeFirst:
        question(kMakeFirst, &FirstRunAnswers::makeFirst, Step::Setup);
        m_items.push_back({Role::Quiet, "Back", "", false, [this] { go(Step::Experience); }});
        m_items.push_back({Role::Quiet, "Skip", "", false, [this] {
                               m_answers.makeFirst = "none";
                               go(Step::Setup);
                           }});
        break;
    case Step::Setup:
        m_items.push_back({Role::Primary, "Start", "", false, [this] { start(); }});
        m_items.push_back({Role::Quiet, "Back", "", false, [this] {
                               const bool fromHello = std::exchange(m_answers.skipped, false) &&
                                                      m_answers.experience == "none" && m_answers.makeFirst == "none";
                               go(fromHello ? Step::Hello : Step::MakeFirst);
                           }});
        break;
    }
}

void FirstRunCard::start() {
    m_shown = false;
    setVisible(false);
    if (m_onStart) m_onStart(m_answers);
}

std::string FirstRunCard::headline() const {
    switch (m_step) {
    case Step::Hello:
        return "Hi, I'm Muse. I'm part of Aestra. Two quick questions and I'll set things up around how you work.";
    case Step::Experience: return "Have you made music on a computer before?";
    case Step::MakeFirst: return "What do you want to make first?";
    case Step::Setup: break;
    }
    return m_answers.newcomer()
               ? "When you pause in the piano roll, I'll suggest the next bar. This dot on its ruler means I have one: "
                 "Tab shows it, Tab again keeps it."
               : "I'll stay quiet. When I have an idea, this dot appears on the piano roll's ruler. Tab shows it.";
}

void FirstRunCard::layout(NUIRenderer& renderer) {
    const NUIRect window = getBounds();
    const float width = std::min(kWidth, window.width - 32.0f), inner = width - kPad * 2.0f;
    m_headlineLines = HS::wrap(renderer, headline(), inner, kHeadline);

    float h = kPad + kHeaderH + kGap + HS::lineHeight(kHeadline) * static_cast<float>(m_headlineLines.size()) + kGap;
    const float itemsAt = h;
    const bool question = m_step == Step::Experience || m_step == Step::MakeFirst;
    if (m_step == Step::Hello) h += kButtonH;
    if (m_step == Step::Setup) h += 20.0f + kRowH * 3.0f + 32.0f + 12.0f + kButtonH;
    if (question) {
        for (const auto& item : m_items)
            if (item.role == Role::Option) h += (item.note.empty() ? kOptionH : kNotedOptionH) + 4.0f;
        h += 20.0f + 28.0f;
    }
    h += question ? 20.0f : kPad;

    m_card = {std::round(window.x + (window.width - width) * 0.5f),
              std::round(window.y + std::max(8.0f, (window.height - h) * 0.5f)), width, h};
    m_headlineY = m_card.y + kPad + kHeaderH + kGap;
    m_rowsY = m_card.y + itemsAt;

    const float left = m_card.x + kPad, right = m_card.right() - kPad;
    float x = left, y = m_card.y + itemsAt;
    for (auto& item : m_items) {
        const float text = renderer.measureText(item.label, 12.0f).width;
        if (item.role == Role::Option) {
            const float rowH = item.note.empty() ? kOptionH : kNotedOptionH;
            item.rect = {left, y, inner, rowH};
            y += rowH + 4.0f;
        } else if (m_step == Step::Hello) {
            item.rect = {x, y, std::round(text + 32.0f), kButtonH};
            x = item.rect.right() + 8.0f;
        } else if (m_step == Step::Setup) {
            const float w = std::round(text + (item.role == Role::Primary ? 48.0f : 24.0f));
            const float by = m_card.bottom() - kPad - kButtonH;
            item.rect = item.role == Role::Primary ? NUIRect(right - w, by, w, kButtonH) : NUIRect(left - 12.0f, by, w, kButtonH);
        } else {
            const float w = std::round(text + 24.0f), by = m_card.bottom() - 20.0f - 28.0f;
            item.rect = item.label == "Back" ? NUIRect(left - 12.0f, by, w, 28.0f) : NUIRect(right + 12.0f - w, by, w, 28.0f);
        }
    }
}

void FirstRunCard::onRender(NUIRenderer& renderer) {
    if (!m_shown) return;
    layout(renderer);
    const auto& theme = NUIThemeManager::getInstance().getCurrentTheme();
    HS::drawSheet(renderer, getBounds(), m_card);
    const float left = m_card.x + kPad, right = m_card.right() - kPad, inner = right - left;

    // Muse's sign is the violet dot, the same one its ideas wear on the piano roll's ruler.
    const float headY = m_card.y + kPad;
    renderer.fillCircle({left + 5.0f, headY + 6.0f}, 5.0f, theme.selectionEdge);
    renderer.drawText(Skin::label("MUSE"), {left + 18.0f, renderer.calculateTextY({left, headY, inner, kHeaderH}, 10.0f)}, 10.0f, theme.textMuted);
    if (m_step == Step::Experience || m_step == Step::MakeFirst) {
        const std::string count = m_step == Step::Experience ? "1 OF 2" : "2 OF 2";
        renderer.drawText(count, {right - renderer.measureText(count, 10.0f).width,
                                  renderer.calculateTextY({left, headY, inner, kHeaderH}, 10.0f)}, 10.0f, theme.textMuted);
    }
    float y = m_headlineY;
    for (const auto& line : m_headlineLines) {
        renderer.drawText(line, {left, std::round(y)}, kHeadline, theme.textPrimary);
        y += HS::lineHeight(kHeadline);
    }

    if (m_step == Step::Setup) {
        y = m_rowsY;
        renderer.drawText(AestraUI::Skin::label("YOUR SETUP"), {left, y}, 10.0f, theme.textMuted);
        y += 20.0f;
        const std::string starting = m_answers.makeFirst == "beat"     ? "A new beat at 140 BPM"
                                     : m_answers.makeFirst == "record" ? "One audio track, armed"
                                     : m_answers.makeFirst == "look"   ? "The demo song"
                                                                       : "The window as it is";
        const std::pair<const char*, std::string> rows[] = {
            {"Snap to scale", m_answers.snapsToScale() ? "On; off-key notes are still allowed" : "Off"},
            {"Muse", "Quiet: ideas only when you pause"},
            {"Starting with", starting}};
        for (const auto& [name, value] : rows) {
            const NUIRect row{left, y, inner, kRowH};
            const float ty = std::round(renderer.calculateTextY(row, 12.0f));
            renderer.drawText(name, {left, ty}, 12.0f, theme.textSecondary);
            renderer.drawText(fitted(renderer, value, 12.0f, inner - 112.0f), {left + 112.0f, ty}, 12.0f, theme.textPrimary);
            y += kRowH;
        }
        renderer.drawText("Everything I learn stays on this computer.", {left, y + 12.0f}, 12.0f, theme.textMuted);
    } else if (m_step != Step::Hello) {
        const NUIRect foot{left, m_card.bottom() - 48.0f, inner, 28.0f};
        renderer.drawTextCentered("Esc skips the rest", foot, 12.0f, theme.textMuted);
    }

    for (size_t i = 0; i < m_items.size(); ++i) {
        const auto& item = m_items[i];
        const bool hovered = static_cast<int>(i) == m_hover, focused = static_cast<int>(i) == m_focus;
        const bool pressed = hovered && static_cast<int>(i) == m_pressed;
        if (item.role != Role::Option) {
            const auto kind = item.role == Role::Primary     ? HS::ButtonKind::Primary
                              : item.role == Role::Secondary ? HS::ButtonKind::Secondary
                                                             : HS::ButtonKind::Quiet;
            HS::drawButton(renderer, item.rect, item.label, kind, hovered, pressed, focused);
            continue;
        }
        const bool lit = item.chosen || focused;
        if (Skin::dark() && lit) Depth::lightKey(renderer, item.rect, 8.0f, hovered);
        else if (Skin::dark()) Depth::key(renderer, item.rect, 8.0f, hovered);
        else renderer.fillRoundedRect(item.rect, 5.0f, lit ? theme.selected : hovered ? theme.surfaceRaised : theme.surfaceTertiary);
        const float tx = item.rect.x + 14.0f;
        const NUIColor ink = lit ? (Skin::dark() ? theme.textOnPrimary : theme.selectedText) : theme.textPrimary;
        if (item.note.empty()) {
            renderer.drawText(item.label, {tx, std::round(renderer.calculateTextY(item.rect, 14.0f))}, 14.0f, ink);
        } else {
            renderer.drawText(item.label, {tx, item.rect.y + 9.0f}, 14.0f, ink);
            renderer.drawText(fitted(renderer, item.note, 11.0f, item.rect.width - 28.0f), {tx, item.rect.y + 29.0f}, 11.0f, lit ? ink : theme.textSecondary);
        }
    }
}

int FirstRunCard::itemAt(const NUIPoint& at) const {
    for (size_t i = 0; i < m_items.size(); ++i)
        if (m_items[i].rect.contains(at)) return static_cast<int>(i);
    return -1;
}

bool FirstRunCard::onMouseEvent(const NUIMouseEvent& event) {
    if (!m_shown) return false;
    const int at = itemAt(event.position);
    if (std::exchange(m_hover, at) != at) setDirty(true);
    if (event.button != NUIMouseButton::Left) return true;
    if (event.pressed) {
        m_pressed = at;
        setDirty(true);
    } else if (event.released) {
        // Only a press and a release on the same thing: the second half of a click must not answer the next question.
        const int pressed = std::exchange(m_pressed, -1);
        setDirty(true);
        if (pressed >= 0 && pressed == at) {
            const auto press = m_items[static_cast<size_t>(at)].press; // go() rebuilds the items
            press();
        }
    }
    return true;
}

bool FirstRunCard::onKeyEvent(const NUIKeyEvent& event) {
    if (!m_shown) return false;
    if (!event.pressed) return true;
    const int count = static_cast<int>(m_items.size());
    switch (event.keyCode) {
    case NUIKeyCode::Down:
    case NUIKeyCode::Right:
        m_focus = (m_focus + 1) % count;
        break;
    case NUIKeyCode::Up:
    case NUIKeyCode::Left:
        m_focus = (std::max(m_focus, 0) + count - 1) % count;
        break;
    case NUIKeyCode::Enter: {
        if (event.repeat) return true; // a held Enter must not answer everything
        // With nothing reached yet, Enter is the main button; on a question it waits for a choice.
        const int at = m_focus >= 0 ? m_focus : m_items.front().role == Role::Primary ? 0 : -1;
        if (at < 0) return true;
        const auto press = m_items[static_cast<size_t>(at)].press;
        press();
        break;
    }
    case NUIKeyCode::Escape:
        if (event.repeat) return true;
        if (m_step == Step::Setup) {
            start();
        } else {
            m_answers.skipped = true;
            go(Step::Setup);
        }
        break;
    default:
        return true;
    }
    setDirty(true);
    return true;
}

} // namespace Aestra

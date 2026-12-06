// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "InlineDbEntry.h"

#include "NUIComponent.h"
#include "NUIRenderer.h"
#include "NUITextInput.h"
#include "NUIThemeSystem.h"

#include <cmath>
#include <cstdio>
#include <locale>
#include <sstream>

namespace AestraUI {

InlineDbEntry::~InlineDbEntry()
{
    // Torn down mid-edit: the field's callbacks capture `this`, and the field can outlive us (removeChild defers
    // while an event is dispatching). Drop them so nothing can call back into a dead entry.
    if (m_input) {
        m_input->setOnReturnKey(nullptr);
        m_input->setOnEscapeKey(nullptr);
        m_input->setOnFocusLost(nullptr);
    }
}

std::optional<float> InlineDbEntry::parse(const std::string& text, bool& ok)
{
    ok = true;
    std::string s;
    s.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        // The readouts print a real minus sign (U+2212); accept it back.
        if (text.compare(i, 3, "\xE2\x88\x92") == 0) {
            s += '-';
            i += 2;
            continue;
        }
        s += text[i];
    }
    if (s.find_first_not_of(" \t") == std::string::npos)
        return std::nullopt; // empty: silence

    std::istringstream stream(s);
    stream.imbue(std::locale::classic());
    float parsed = 0.0f;
    stream >> parsed;
    if (stream.fail() || !std::isfinite(parsed)) {
        ok = false;
        return std::nullopt;
    }
    // A trailing unit is fine ("-6 dB"); anything else after the number is not.
    std::string rest;
    stream >> rest;
    if (!rest.empty() && rest != "dB" && rest != "db" && rest != "DB") {
        ok = false;
        return std::nullopt;
    }
    return parsed;
}

void InlineDbEntry::open(NUIComponent& host, const NUIRect& field, float currentDb, float floorDb,
                         const NUIColor& focusEdge)
{
    if (m_input)
        return;
    m_host = &host;

    std::string seed;
    if (currentDb > floorDb) {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%.1f", currentDb);
        seed = buf;
    }

    auto& theme = NUIThemeManager::getInstance();
    m_input = std::make_shared<NUITextInput>(seed);
    // NUITextInput draws at the theme's "m" size with a caret the font's full line tall; a field shorter than that
    // spills its caret, so it is at least that tall, centred on the readout it covers.
    const float needH = std::ceil(theme.getFontSize("m") * 1.9f) + 4.0f;
    const float h = std::max(field.height, needH);
    m_input->setBounds(NUIRect{field.x, field.y + (field.height - h) * 0.5f, field.width, h});
    m_input->setPadding(4.0f); // the default 8 each side leaves almost nothing in a strip
    m_input->setInputType(NUITextInput::InputType::Number);
    m_input->setJustification(NUITextInput::Justification::Center);
    m_input->setTextColor(theme.getColor("textPrimary"));
    m_input->setBackgroundColor(theme.getColor("inputBgDefault"));
    m_input->setBorderColor(theme.getColor("inputBorderFocus"));
    m_input->setBorderWidth(1.0f);
    m_input->setBorderRadius(3.0f);
    m_input->setFocusedBorderColor(focusEdge);

    m_input->setOnReturnKey([this]() { commit(); });
    m_input->setOnEscapeKey([this]() { cancel(); });
    m_input->setOnFocusLost([this]() { commit(); });

    host.addChild(m_input);
    // Typed characters go to the globally focused component, so the field has to take focus.
    m_input->setFocused(true);
    m_input->setCaretPosition(static_cast<int>(seed.length()));
    m_input->selectAll();
    host.repaint();
}

NUIRect InlineDbEntry::fieldRect() const { return m_input ? m_input->getBounds() : NUIRect{}; }

void InlineDbEntry::close()
{
    if (!m_input)
        return;
    auto input = std::move(m_input);
    m_input.reset();
    // A closed field must not keep the focus or its callbacks: otherwise the next field to take focus fires this
    // one's onFocusLost, whose commit() would close that new field while it is still opening.
    input->setOnReturnKey(nullptr);
    input->setOnEscapeKey(nullptr);
    input->setOnFocusLost(nullptr);
    if (input->isFocused())
        input->setFocused(false);
    if (m_host) {
        m_host->removeChild(input);
        m_host->repaint();
    }
    m_closed = std::move(input);
    if (onClosed)
        onClosed();
}

void InlineDbEntry::commit()
{
    if (!m_input)
        return;
    const std::string entered = m_input->getText();
    close();
    bool ok = true;
    const auto value = parse(entered, ok);
    if (ok && onCommit)
        onCommit(value);
}

void InlineDbEntry::cancel() { close(); }

bool InlineDbEntry::onMouseEvent(const NUIMouseEvent& event)
{
    if (!m_input)
        return false;
    if (m_input->onMouseEvent(event))
        return true;
    if (event.pressed && !m_input->getBounds().contains(event.position)) {
        commit();
        return false; // the press still does what it would have done
    }
    return m_input->getBounds().contains(event.position);
}

bool InlineDbEntry::onKeyEvent(const NUIKeyEvent& event) { return m_input ? m_input->onKeyEvent(event) : false; }

void InlineDbEntry::render(NUIRenderer& renderer)
{
    if (m_input)
        m_input->onRender(renderer);
}

} // namespace AestraUI

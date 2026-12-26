// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIComponent.h"
#include "Models/MusicalRole.h"
#include "NUITextInput.h"
#include "NUIContextMenu.h"
#include "UnitManager.h"
#include <functional>

namespace AestraUI {

/**
 * @brief Editable unit name label used inside Arsenal UnitRow.
 *
 * Renders the unit name + type label. Double-click opens its editor.
 * Right-click shows a rename menu. Inline editing swaps in a NUITextInput.
 */
class UnitNameLabel : public NUIComponent {
public:
    explicit UnitNameLabel(const std::string& name, Aestra::Audio::UnitType type);
    /** @brief Compact representation: name only, no type line (responsive density). */
    void setCompact(bool compact) { m_compact = compact; repaint(); }

    void setUnitName(const std::string& name);
    void setUnitType(Aestra::Audio::UnitType type);
    /** @brief What the sound is in the song, shown beside its type: dim when read from the name, brighter when the user chose it. */
    void setRole(const Aestra::Audio::MusicalRole& role) { if (role != m_role) { m_role = role; repaint(); } }
    /** @brief The unit's plugin crashed: the type line reads "Stopped · Restart". On a lit (selected) row both are ink. */
    void setStopped(bool stopped, bool litRow) { if (stopped != m_stopped || litRow != m_litRow) { m_stopped = stopped; m_litRow = litRow; repaint(); } }
    /** @brief The colours the row (UnitRowLook) wants the name and type line drawn in: on a lit row they are ink, not light text. */
    void setInk(const NUIColor& name, const NUIColor& kind, const NUIColor& kindGuess) { m_ink = {name, kind, kindGuess, true}; }
    /** @brief The part of the row its panel shows, in the row's own space. The label clips itself, which replaces the clip it
     *  is drawn under, so without this a row half scrolled away wrote its name below the panel (owner, 22 Dec 2026). */
    void setVisibleBand(float top, float bottom) { m_bandTop = top; m_bandBottom = bottom; }
    /** @brief Y of the middle of the name's capitals, so the row can centre its status dot on the name line. */
    float nameCapCentreY(const NUIRenderer& renderer) const;
    /** @brief True while an inline rename is active (row key handling must not steal Delete/Backspace). */
    bool isRenaming() const { return m_isRenaming; }

    /** @brief Callback fired on double-click to open the unit editor. */
    std::function<void()> m_onOpenEditor;
    /** @brief Callback fired when the name is committed after a rename. */
    std::function<void(const std::string&)> m_onRename;
    /** @brief "Restart" was pressed. */
    std::function<void()> m_onRestart;

    /** @brief Begin inline rename (can be triggered externally, e.g. from row context menu). */
    void beginRename();

public:
    void onRender(NUIRenderer& renderer) override;
    bool onMouseEvent(const NUIMouseEvent& event) override;
    bool onKeyEvent(const NUIKeyEvent& event) override;

private:
    static constexpr float kNameSize = 13.0f;
    static constexpr float kTypeSize = 10.0f;
    static constexpr float kLineStep = 16.0f; ///< top of the name line to the top of the type line
    float nameLineTop(const NUIRenderer& renderer) const;
    void commitRename();
    void cancelRename();

    std::string m_unitName;
    Aestra::Audio::UnitType m_unitType;
    Aestra::Audio::MusicalRole m_role;
    struct Ink { NUIColor name, kind, kindGuess; bool set = false; } m_ink;
    bool m_isRenaming = false;
    bool m_compact = false;
    bool m_stopped = false, m_litRow = false, m_restartHot = false;
    NUIRect m_restartRect{}; ///< where "Restart" was drawn; empty when it is not
    float m_bandTop = -1.0e6f, m_bandBottom = 1.0e6f;
    long long m_lastClickTimeMs = 0;

    std::shared_ptr<NUITextInput> m_textInput;
};

} // namespace AestraUI

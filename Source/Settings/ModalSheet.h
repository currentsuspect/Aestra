// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "../AestraUI/Core/NUIComponent.h"

namespace Aestra {

/**
 * @brief A sheet that takes the whole window while it is up: Open a project, and Aestra's own file picker.
 *
 * The window manager routes input and draws every sheet through this one interface (FD-81: one named path per
 * capability), so a new sheet is one addSheet() call instead of another copy of the routing in each input handler.
 * While a sheet is visible it receives every press, move, key and typed character, and nothing reaches the content
 * underneath (key releases still do, so a note held before the sheet opened is let go).
 */
class ModalSheet : public AestraUI::NUIComponent {
public:
    virtual bool isDialogVisible() const = 0;
    /// A printable character, routed explicitly while root input is blocked (search fields).
    virtual bool onCharacter(unsigned int codepoint, AestraUI::NUIModifiers modifiers) = 0;
};

} // namespace Aestra

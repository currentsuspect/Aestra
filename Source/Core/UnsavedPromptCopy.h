// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// What the "unsaved work" prompt can honestly say, separated from the dialog so it is testable without a window.
//
// The count comes from VersionEdits::measure. When that cannot count — steps were taken back, so the stack no
// longer describes everything that was done — the applied commands sit UNDER steps that are already in a saved
// version. Naming them would report saved work as unsaved ("2 changes aren't in a saved version yet" for two
// commands the user saved and then undid past), so an uncounted stack gets generic wording and no attribution.

#include <algorithm>
#include <cstddef>
#include <string>

namespace Aestra::UnsavedPrompt {

struct Copy {
    std::string message;
    size_t steps = 0;  ///< how many steps the prompt may name; zero when the stack is uncounted
};

/// @p counted and @p countedSteps are what VersionEdits::measure said; @p appliedSteps is how many commands the
/// history still has applied (the most the prompt could name).
/// @p loadedStateDiffersFromSaved is true when the loaded state itself is already unsaved work the undo stack
/// cannot see (a recovered autosave): discarding loses that too, so an exact count of this session's commands
/// would still understate the total and must stay generic.
inline Copy forHistory(bool counted, int countedSteps, size_t appliedSteps, bool loadedStateDiffersFromSaved = false) {
    Copy copy;
    if (!counted || loadedStateDiffersFromSaved) {
        copy.message = "Some changes aren't in a saved version yet.";
        return copy;
    }
    const int positive = std::max(0, countedSteps);
    copy.steps = std::min(appliedSteps, static_cast<size_t>(positive));
    if (copy.steps == 1) copy.message = "1 change isn't in a saved version yet.";
    else if (copy.steps > 1) copy.message = std::to_string(copy.steps) + " changes aren't in a saved version yet.";
    else copy.message = "This project is the saved version.";
    return copy;
}

} // namespace Aestra::UnsavedPrompt

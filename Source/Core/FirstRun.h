// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <string>

namespace Aestra {

/// What someone told Muse the first time (SPEC-021 v1). Kept in Preferences, on this computer only. "none" means the
/// question was skipped: never a guess.
struct FirstRunAnswers {
    /// Goes up when a question is added; people who answered before then see only the new one.
    static constexpr int kVersion = 1;

    int version = 0; ///< 0: not asked yet
    std::string completedAt;
    bool skipped = false;
    std::string experience = "none"; ///< never | little | regular | work
    std::string makeFirst = "none";  ///< beat | record | look

    bool asked() const { return version >= kVersion; }
    bool newcomer() const { return experience == "never" || experience == "little"; }
    /// New patterns start with notes snapping to the scale. A skipped question gets what a regular gets.
    bool snapsToScale() const { return newcomer(); }
};

} // namespace Aestra

// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <string>

namespace Aestra {
namespace Audio {

/**
 * @brief The name a rendered clip gets: @p base with @p suffix, never stacked.
 *
 * Every trailing " <suffix>" is stripped first, which also cleans names already saved as
 * "Kick Reversed Reversed Reversed". A toggling render (Reverse) flips the state once more: reversing a
 * reversed sound gives the original back, so its name loses the suffix. A non-toggling render
 * (Commit) carries the suffix exactly once.
 */
inline std::string renderedName(std::string base, const std::string& suffix, bool toggles) {
    const std::string tail = " " + suffix;
    int stripped = 0;
    while (base.size() > tail.size() && base.compare(base.size() - tail.size(), tail.size(), tail) == 0) {
        base.erase(base.size() - tail.size());
        ++stripped;
    }
    if (base.empty())
        return suffix;
    if (!toggles && base == suffix)
        return suffix;
    if (toggles && stripped % 2 == 1)
        return base;
    return base + tail;
}

} // namespace Audio
} // namespace Aestra

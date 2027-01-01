// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <algorithm>
#include <string>
#include <vector>

namespace Aestra {

/// What Save says when a plugin could not hand over its settings (owner's wording, 26 Dec 2026): the file then holds
/// the older ones. Empty when nothing was missed. Several copies of one plugin are named once.
inline std::string pluginSaveNotice(const std::vector<std::string>& pluginsNotRead) {
    std::vector<std::string> names;
    for (const auto& name : pluginsNotRead)
        if (std::find(names.begin(), names.end(), name) == names.end()) names.push_back(name);
    if (names.empty()) return {};
    std::string whose = names[0] + "'s latest settings";
    if (names.size() == 2) whose = "the latest settings of " + names[0] + " and " + names[1];
    if (names.size() > 2) whose = "the latest settings of " + std::to_string(names.size()) + " plugins";
    return "Saved, but " + whose + " couldn't be read. Save again.";
}

/// What opening a song says when plugins would not take the settings saved in it: they are left off rather than run on
/// their defaults, and the song keeps the settings. Empty when every plugin took its own.
inline std::string pluginLoadNotice(const std::vector<std::string>& pluginsThatRefused) {
    std::vector<std::string> names;
    for (const auto& name : pluginsThatRefused)
        if (std::find(names.begin(), names.end(), name) == names.end()) names.push_back(name);
    if (names.empty()) return {};
    if (names.size() == 1) return names[0] + " couldn't read its saved settings, so it's off. The song still has them.";
    const std::string who = names.size() == 2 ? names[0] + " and " + names[1] : std::to_string(names.size()) + " plugins";
    return who + " couldn't read their saved settings, so they're off. The song still has them.";
}

} // namespace Aestra

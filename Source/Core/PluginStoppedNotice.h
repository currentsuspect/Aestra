// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// What the app says when plugins stop working (owner's pick, 26 Dec 2026). The wording only: no UI, no engine.
#pragma once

#include <string>
#include <vector>

namespace Aestra::PluginStoppedNotice {

struct Stopped {
    std::string name;    ///< the plugin
    std::string channel; ///< the mixer channel it sits on; empty for an instrument in the Arsenal
};

struct Notice {
    std::string text;
    std::string button;
};

/// One message for everything that has stopped: a second one would push the first off, and its Restart with it.
/// @p stopped is not empty.
inline Notice notice(const std::vector<Stopped>& stopped) {
    const Stopped& first = stopped.front();
    if (stopped.size() == 1) {
        const std::string effect = first.channel.empty() ? "It is silent until you restart it." : first.channel + " plays on without it.";
        return {first.name + " stopped working. " + effect, "Restart"};
    }
    if (stopped.size() == 2 && first.name != stopped[1].name)
        return {first.name + " and " + stopped[1].name + " stopped working.", "Restart both"};
    return {std::to_string(stopped.size()) + " plugins stopped working.", stopped.size() == 2 ? "Restart both" : "Restart all"};
}

} // namespace Aestra::PluginStoppedNotice

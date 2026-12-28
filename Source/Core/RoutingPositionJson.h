// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// Where a channel's box sits in the routing graph, inside the channel's "routing" object. Written only for a box the user
// placed; a file without it (or with a broken one) lets the graph place the box.

#include "AestraJSON.h"
#include "Core/MixerChannel.h"

#include <cmath>

namespace Aestra {

inline void routingPositionToJson(JSON& routing, const Audio::MixerChannel& channel) {
    const auto& at = channel.routingPosition();
    if (!at) return;
    routing.set("graphX", JSON(static_cast<double>(at->x)));
    routing.set("graphY", JSON(static_cast<double>(at->y)));
}

inline void routingPositionFromJson(const JSON& routing, Audio::MixerChannel& channel) {
    if (!routing.has("graphX") || !routing["graphX"].isNumber() || !routing.has("graphY") || !routing["graphY"].isNumber())
        return;
    const double x = routing["graphX"].asNumber(), y = routing["graphY"].asNumber();
    if (std::isfinite(x) && std::isfinite(y) && std::abs(x) <= 20000.0 && std::abs(y) <= 20000.0)
        channel.setRoutingPosition(Audio::MixerChannel::RoutingPosition{static_cast<float>(x), static_cast<float>(y)});
}

} // namespace Aestra

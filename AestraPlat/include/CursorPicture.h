// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <cstdint>
#include <vector>

namespace Aestra {

/** @brief A pointer for the system to draw: RGBA bytes, alpha not multiplied in, and the pixel that is the point. */
struct CursorPicture {
    int width = 0;
    int height = 0;
    int hotX = 0;
    int hotY = 0;
    std::vector<std::uint8_t> rgba;
};

} // namespace Aestra

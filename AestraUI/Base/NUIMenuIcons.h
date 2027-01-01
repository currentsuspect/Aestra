// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIIcon.h"

#include <memory>

namespace AestraUI {

/**
 * @brief The leading glyphs of menu rows (polish pass): 24-unit line drawings at a 1.75 stroke, tinted by the menu
 * to the row's own colour (muted, destructive or disabled), so a menu reads by shape before words.
 *
 * Check and radio rows keep their tick in the same slot and take no glyph.
 */
namespace MenuIcons {

inline std::shared_ptr<NUIIcon> make(const char* body) {
    std::string svg = R"(<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.75" )"
                      R"(stroke-linecap="round" stroke-linejoin="round">)";
    svg += body;
    svg += "</svg>";
    return std::make_shared<NUIIcon>(svg);
}

inline std::shared_ptr<NUIIcon> rename() { return make(R"(<path d="M4 20h4L19 9l-4-4L4 16z"/><path d="M14 6l4 4"/>)"); }
inline std::shared_ptr<NUIIcon> duplicate() {
    return make(R"(<rect x="8" y="8" width="12" height="12" rx="2"/><path d="M16 8V6a2 2 0 0 0-2-2H6a2 2 0 0 0-2 2v8a2 2 0 0 0 2 2h2"/>)");
}
inline std::shared_ptr<NUIIcon> moveUp() { return make(R"(<path d="M12 19V5"/><path d="M6 11l6-6 6 6"/>)"); }
inline std::shared_ptr<NUIIcon> moveDown() { return make(R"(<path d="M12 5v14"/><path d="M6 13l6 6 6-6"/>)"); }
inline std::shared_ptr<NUIIcon> freeze() { // a snowflake: three axes, a small branch at each end
    return make(R"(<path d="M12 3v18M4.2 7.5l15.6 9M19.8 7.5l-15.6 9"/><path d="M9.5 4.5L12 7l2.5-2.5M9.5 19.5L12 17l2.5 2.5"/>)");
}
inline std::shared_ptr<NUIIcon> trash() {
    return make(R"(<path d="M4 7h16"/><path d="M9 7V4h6v3"/><path d="M6 7l1 13h10l1-13"/><path d="M10 11v6M14 11v6"/>)");
}
inline std::shared_ptr<NUIIcon> listen() {
    return make(R"(<path d="M4 15v-3a8 8 0 0 1 16 0v3"/><rect x="3" y="14" width="4" height="6" rx="1.5"/><rect x="17" y="14" width="4" height="6" rx="1.5"/>)");
}
inline std::shared_ptr<NUIIcon> routing() {
    return make(R"(<circle cx="6" cy="6" r="2.5"/><circle cx="6" cy="18" r="2.5"/><circle cx="18" cy="12" r="2.5"/><path d="M8.5 6.5C12 7 12 11 15.5 11.5M8.5 17.5C12 17 12 13 15.5 12.5"/>)");
}
inline std::shared_ptr<NUIIcon> selectAll() {
    return make(R"(<path d="M5 4h2M11 4h2M17 4h2M5 20h2M11 20h2M17 20h2M4 5v2M4 11v2M4 17v2M20 5v2M20 11v2M20 17v2"/><rect x="8" y="8" width="8" height="8" rx="1"/>)");
}

} // namespace MenuIcons
} // namespace AestraUI

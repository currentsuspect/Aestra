// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The one way a cursor is painted: the registry's glyph in the theme's own two colours, the ground filling it and the text
// outlining it, so every cursor reads on every theme and none is a stray white one (owner, 22 Dec 2026).
#pragma once

#include "../Base/NUIIcon.h"
#include "../../AestraPlat/include/CursorPicture.h"
#include "../Graphics/NUIRenderer.h"
#include "../Graphics/NUISVGParser.h"
#include "NUICursorRegistry.h"
#include "NUIThemeSystem.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>

namespace AestraUI {

struct NUICursorInk {
    NUIColor fill, edge;
    static NUICursorInk current() {
        const auto& t = NUIThemeManager::getInstance().getCurrentTheme();
        return {t.backgroundPrimary, t.textPrimary};
    }
    static std::string hex(const NUIColor& c) {
        char text[8];
        const auto byte = [](float v) { return static_cast<unsigned>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
        std::snprintf(text, sizeof text, "#%02x%02x%02x", byte(c.r), byte(c.g), byte(c.b));
        return text;
    }
};

/// While one lives, a cursor that would be painted goes to @p take instead, as a picture for the system to draw. The
/// picture stays for good: its address says whether the cursor changed. A theme's colours make their own.
class NUICursorHandover {
public:
    using Take = std::function<void(const Aestra::CursorPicture&)>;
    explicit NUICursorHandover(Take take) { current() = std::move(take); }
    ~NUICursorHandover() { current() = nullptr; }
    NUICursorHandover(const NUICursorHandover&) = delete;
    NUICursorHandover& operator=(const NUICursorHandover&) = delete;

    static bool give(const char* svg, NUICursorHotspot hotspot, int size) {
        if (!current()) return false;
        static std::map<std::tuple<const char*, float, float, std::string, std::string>, Aestra::CursorPicture> pictures;
        const NUICursorInk ink = NUICursorInk::current();
        const std::string fill = NUICursorInk::hex(ink.fill), edge = NUICursorInk::hex(ink.edge);
        const auto [at, added] = pictures.try_emplace({svg, hotspot.x, hotspot.y, fill, edge});
        if (added)
            at->second = {size, size, static_cast<int>(std::lround(hotspot.x)), static_cast<int>(std::lround(hotspot.y)),
                          NUISVGRenderer::toRGBA(nuiCursorSvgInked(svg, fill, edge), size)};
        current()(at->second);
        return true;
    }

private:
    static Take& current() {
        static Take take;
        return take;
    }
};

/// Paints the two-colour glyph @p svg (static storage: the cache keys on its address) with @p hotspot on @p at. Main thread only.
inline void drawNuiCursorSvg(NUIRenderer& renderer, const char* svg, const NUIPoint& at, NUICursorHotspot hotspot = {12.0f, 12.0f}) {
    constexpr float kSize = 24.0f; // the glyphs' own box, so a hotspot is in pixels
    if (NUICursorHandover::give(svg, hotspot, static_cast<int>(kSize))) return;
    static std::unordered_map<const char*, std::shared_ptr<NUIIcon>> icons;
    static std::string fill, edge;
    const NUICursorInk ink = NUICursorInk::current();
    if (const std::string f = NUICursorInk::hex(ink.fill), e = NUICursorInk::hex(ink.edge); f != fill || e != edge) {
        icons.clear(); // another theme
        fill = f;
        edge = e;
    }
    auto& icon = icons[svg];
    if (!icon)
        icon = std::make_shared<NUIIcon>(nuiCursorSvgInked(svg, fill, edge));
    icon->setBounds({at.x - hotspot.x, at.y - hotspot.y, kSize, kSize});
    icon->onRender(renderer);
}

/// Paints @p style. A style with no glyph of its own draws the arrow.
inline void drawNuiCursor(NUIRenderer& renderer, NUICursorStyle style, const NUIPoint& at) {
    // One address per style: nuiCursorSvg hands back the same literal each time.
    if (nuiCursorSvg(style) == nullptr)
        style = NUICursorStyle::Arrow;
    drawNuiCursorSvg(renderer, nuiCursorSvg(style), at, nuiCursorHotspot(style));
}

} // namespace AestraUI

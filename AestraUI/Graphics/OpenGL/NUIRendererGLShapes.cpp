// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Filled shapes with colour that varies across them: gradients, a cap lit from above, and the inner shadow of a sunk
// well (Design Spec, FD-79). Split from NUIRendererGL.cpp, which is pinned by the file-size ratchet; the shader
// branches they rely on (primitive types 1, 9 and 10) stay with the shader source there.
#include "NUIRendererGL.h"

#include <glad/glad.h>
#include "../../Core/NUISkin.h"

#include <algorithm>
#include <cmath>

namespace AestraUI {

void NUIRendererGL::setRoundClip(const NUIRect& rect, float radius) {
    flush();
    float x1 = rect.x, y1 = rect.y, x2 = rect.right(), y2 = rect.bottom();
    if (!transformStack_.empty()) composedTransform_.applyToRect(x1, y1, x2, y2);
    const float scale = rect.width > 0.0f ? (x2 - x1) / rect.width : 1.0f;
    const float h = static_cast<float>(height_);
    roundClip_[0] = x1;
    roundClip_[1] = h - y2;
    roundClip_[2] = x2;
    roundClip_[3] = h - y1;
    roundClipRadius_ = std::max(0.0f, radius * scale);
}

void NUIRendererGL::clearRoundClip() {
    flush();
    roundClipRadius_ = 0.0f;
}

namespace {
/// How far in from its sides a rounded shape is surely solid: the corner's deepest cut, and a margin for soft edges.
float solidInset(float radius) { return std::max(0.0f, radius) * 0.3f + 3.0f; }
constexpr float kWorthSkipping = 20000.0f; // square pixels: a mixer strip gains, a track header does not (measured 30 Dec 2026)
} // namespace

void NUIRendererGL::setCovered(const NUIRect& rect, float radius) {
    if (globalOpacity_ < 1.0f) return; // a see-through cover hides nothing
    const float in = solidInset(radius);
    covered_ = {rect.x + in, rect.y + in, rect.width - in * 2.0f, rect.height - in * 2.0f};
}

void NUIRendererGL::clearCovered() { covered_ = {0.0f, 0.0f, 0.0f, 0.0f}; }

bool NUIRendererGL::addHollowQuad(const NUIRect& quad, const NUIColor& color, float w, float h, float radius, float blur,
                                  float strokeWidth, float type) {
    if (!transformStack_.empty() && composedTransform_.scale < 1.0f) return false; // the margins are in screen pixels
    NUIRect hole = covered_;
    if (type == 3.0f || type == 9.0f || type == 10.0f) { // an outline or an inner shadow never reaches the middle
        const float reach = type == 3.0f ? strokeWidth : std::abs(blur) + std::abs(strokeWidth);
        const float in = solidInset(radius) + reach;
        hole = {quad.x + (quad.width - w) * 0.5f + in, quad.y + (quad.height - h) * 0.5f + in, w - in * 2.0f, h - in * 2.0f};
    } else if (type != 1.0f && type != 8.0f) {
        return false;
    }
    const float x1 = std::max(quad.x, std::ceil(hole.x)), y1 = std::max(quad.y, std::ceil(hole.y));
    const float x2 = std::min(quad.right(), std::floor(hole.right())), y2 = std::min(quad.bottom(), std::floor(hole.bottom()));
    if (x2 <= x1 || y2 <= y1 || (x2 - x1) * (y2 - y1) < kWorthSkipping) return false;

    const auto band = [&](float left, float top, float right, float bottom) {
        const auto corner = [&](float x, float y) {
            addVertex(x, y, (x - quad.x) / quad.width, (y - quad.y) / quad.height, color, w, h, quad.width, quad.height, radius, blur,
                      strokeWidth, type);
        };
        if (right <= left || bottom <= top) return;
        corner(left, top);
        corner(right, top);
        corner(right, bottom);
        corner(left, bottom);
        pushQuadIndices(static_cast<uint32_t>(vertices_.size()) - 4);
    };
    band(quad.x, quad.y, quad.right(), y1);
    band(quad.x, y1, x1, y2);
    band(x2, y1, quad.right(), y2);
    band(quad.x, y2, quad.right(), quad.bottom());
    return true;
}

void NUIRendererGL::sendRoundClip() {
    // A texture being filled has its own pixels: it is cut when it is drawn, not while it is made.
    const float radius = renderingToTexture_ ? 0.0f : roundClipRadius_;
    glUniform1f(primitiveShader_.roundClipRadiusLoc, radius);
    if (radius > 0.0f) glUniform4fv(primitiveShader_.roundClipLoc, 1, roundClip_);
}

void NUIRendererGL::fillRoundedRectVertical(const NUIRect& rect, float radius, const NUIColor& top,
                                            const NUIColor& bottom) {
    // The same squircle as fillRoundedRect, with the colour running from top to bottom: a cap lit from above.
    AestraUI::NUIRect snapped{std::floor(rect.x), std::floor(rect.y), std::round(rect.width), std::round(rect.height)};
    if (snapped.width <= 0.0f || snapped.height <= 0.0f)
        return;
    constexpr float kAASafePad = 1.5f;
    const AestraUI::NUIRect quad{snapped.x - kAASafePad, snapped.y - kAASafePad, snapped.width + kAASafePad * 2.0f,
                                 snapped.height + kAASafePad * 2.0f};
    const float safeRadius = std::min(radius, std::min(snapped.width * 0.5f, snapped.height * 0.5f));
    if (currentTextureId_ != 0) {
        flush();
        currentTextureId_ = 0;
    }
    // The pad sits outside the shape, so stretch the ramp over the quad to keep the shape's own ends exact.
    const float t0 = -kAASafePad / snapped.height;
    const float t1 = 1.0f + kAASafePad / snapped.height;
    const NUIColor qTop = NUIColor::lerp(top, bottom, t0);
    const NUIColor qBottom = NUIColor::lerp(top, bottom, t1);
    const float w = snapped.width, h = snapped.height, edge = Skin::edgeBlur(1.0f);
    addVertex(quad.x, quad.y, 0.0f, 0.0f, qTop, w, h, quad.width, quad.height, safeRadius, edge, 0.0f, 1.0f);
    addVertex(quad.right(), quad.y, 1.0f, 0.0f, qTop, w, h, quad.width, quad.height, safeRadius, edge, 0.0f, 1.0f);
    addVertex(quad.right(), quad.bottom(), 1.0f, 1.0f, qBottom, w, h, quad.width, quad.height, safeRadius, edge, 0.0f, 1.0f);
    addVertex(quad.x, quad.bottom(), 0.0f, 1.0f, qBottom, w, h, quad.width, quad.height, safeRadius, edge, 0.0f, 1.0f);
    pushQuadIndices(static_cast<uint32_t>(vertices_.size()) - 4);
}

void NUIRendererGL::drawInnerShadow(const NUIRect& rect, float radius, float offset, float blur,
                                    const NUIColor& color, bool verticalOnly) {
    if (rect.width <= 0.0f || rect.height <= 0.0f || color.a <= 0.0f)
        return;
    constexpr float kAASafePad = 1.5f;
    const AestraUI::NUIRect quad{rect.x - kAASafePad, rect.y - kAASafePad, rect.width + kAASafePad * 2.0f,
                                 rect.height + kAASafePad * 2.0f};
    const float safeRadius = std::min(radius, std::min(rect.width * 0.5f, rect.height * 0.5f));
    addQuad(quad, color, rect.width, rect.height, quad.width, quad.height, safeRadius, Skin::edgeBlur(blur), offset,
            verticalOnly ? 10.0f : 9.0f);
}

void NUIRendererGL::fillRectGradient(const NUIRect& rect, const NUIColor& colorStart, const NUIColor& colorEnd, bool vertical) {
    ensureBasicPrimitive();
    if (vertical) {
        addVertex(rect.x, rect.y, 0, 0, colorStart);
        addVertex(rect.right(), rect.y, 1, 0, colorStart);
        addVertex(rect.right(), rect.bottom(), 1, 1, colorEnd);
        addVertex(rect.x, rect.bottom(), 0, 1, colorEnd);
    } else {
        addVertex(rect.x, rect.y, 0, 0, colorStart);
        addVertex(rect.right(), rect.y, 1, 0, colorEnd);
        addVertex(rect.right(), rect.bottom(), 1, 1, colorEnd);
        addVertex(rect.x, rect.bottom(), 0, 1, colorStart);
    }
    
    uint32_t base = static_cast<uint32_t>(vertices_.size()) - 4;
    pushQuadIndices(base);
}

void NUIRendererGL::fillCircleGradient(const NUIPoint& center, float radius, const NUIColor& colorInner, const NUIColor& colorOuter) {
    ensureBasicPrimitive();
    // Simple radial gradient
    // These vertices have never had indices, so they have never drawn. Keep it
    // that way here: on the quad-only path they would be drawn as quads.
    useExplicitIndices();
    const int segments = 32;
    const float angleStep = 2.0f * 3.14159f / segments;
    
    for (int i = 0; i < segments; ++i) {
        float angle1 = i * angleStep;
        float angle2 = (i + 1) * angleStep;
        
        addVertex(center.x, center.y, 0.5f, 0.5f, colorInner);
        addVertex(center.x + std::cos(angle1) * radius, center.y + std::sin(angle1) * radius, 0, 0, colorOuter);
        addVertex(center.x + std::cos(angle2) * radius, center.y + std::sin(angle2) * radius, 1, 1, colorOuter);
    }
}

// ============================================================================
// Effects (Simplified for now)
// ============================================================================

} // namespace AestraUI

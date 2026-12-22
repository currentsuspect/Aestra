// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// The corner every rounded shape has, as a piece of the fragment shader (NUIRendererGL.cpp).
#define AESTRA_SQUIRCLE_GLSL R"(
// A squircle: the corner eases out of the edge instead of starting abruptly, as an ordinary rounded corner does (this
// function drew one of those until 22 Dec 2026). It is a superellipse that begins half as far again along the edge and
// passes through the same point on the diagonal, so a radius keeps its apparent size. With no edge left to ease into (a
// circle, or a pill's end) the exponent comes out as 2, and circles stay circles.
float sdSquircle(vec2 p, vec2 b, float r) {
    float halfMin = min(b.x, b.y);
    r = min(r, halfMin);
    float reach = min(r * 1.5, halfMin);
    vec2 q = abs(p) - b + vec2(reach);
    vec2 c = max(q, 0.0);
    float inner = min(max(q.x, q.y), 0.0);
    if (reach <= r * 1.001 || c.x <= 0.0 || c.y <= 0.0) return length(c) + inner - reach;
    float n = -1.0 / log2(1.0 - 0.29289 * r / reach);
    float m = max(c.x, c.y);
    vec2 u = c / m;
    float len = m * pow(pow(u.x, n) + pow(u.y, n), 1.0 / n);
    // Divided by its slope, so strokes and soft edges keep an even width round the corner.
    vec2 slope = pow(c / len, vec2(n - 1.0));
    return (len - reach) / max(length(slope), 0.5);
}
)"

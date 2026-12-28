// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// The corner every rounded shape has, as a piece of the fragment shader (NUIRendererGL.cpp).
//
// A squircle: the corner eases out of the edge instead of starting abruptly, as an ordinary rounded corner does (this
// function drew one of those until 22 Dec 2026). It is a superellipse that begins half as far again along the edge and
// passes through the same point on the diagonal, so a radius keeps its apparent size. With no edge left to ease into (a
// circle, or a pill's end) the exponent comes out as 2, and circles stay circles.
//
// Quoted line by line: GCC 11, which builds the Linux package, cannot read a multi-line raw string inside a #define.
// Divided by its slope, so strokes and soft edges keep an even width round the corner.
#define AESTRA_SQUIRCLE_GLSL \
    "\n" \
    "float sdSquircle(vec2 p, vec2 b, float r) {\n" \
    "    float halfMin = min(b.x, b.y);\n" \
    "    r = min(r, halfMin);\n" \
    "    float reach = min(r * 1.5, halfMin);\n" \
    "    vec2 q = abs(p) - b + vec2(reach);\n" \
    "    vec2 c = max(q, 0.0);\n" \
    "    float inner = min(max(q.x, q.y), 0.0);\n" \
    "    if (reach <= r * 1.001 || c.x <= 0.0 || c.y <= 0.0) return length(c) + inner - reach;\n" \
    "    float n = -1.0 / log2(1.0 - 0.29289 * r / reach);\n" \
    "    float m = max(c.x, c.y);\n" \
    "    vec2 u = c / m;\n" \
    "    float len = m * pow(pow(u.x, n) + pow(u.y, n), 1.0 / n);\n" \
    "    vec2 slope = pow(c / len, vec2(n - 1.0));\n" \
    "    return (len - reach) / max(length(slope), 0.5);\n" \
    "}\n"

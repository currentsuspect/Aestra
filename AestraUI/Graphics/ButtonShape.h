// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

namespace AestraUI {

/// The one corner every button, key, chip, field and segment switch has (owner, 22 Dec 2026: "consistent, and that
/// squircle feel"). It grows with the height, so a small key and a large button are the same shape at two sizes; typed-in
/// radii had drifted to ten different corners. The renderer draws it as a squircle (sdSquircle in NUIRendererGL.cpp).
inline constexpr float buttonRadius(float height) { return height * 0.36f; }

} // namespace AestraUI

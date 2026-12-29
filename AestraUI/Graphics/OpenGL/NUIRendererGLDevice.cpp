// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Which graphics card and driver are drawing (NUIRenderer::deviceDescription), for the log and bug reports.
#include "NUIRendererGL.h"

#include <glad/glad.h>

#include <string>

namespace AestraUI {

std::string NUIRendererGL::deviceDescription() const {
    return vao_ == 0 ? std::string() : currentDevice(); // before initialize(); another renderer may have loaded OpenGL already
}

std::string NUIRendererGL::currentDevice() {
    if (!glGetString) return {};
    const auto text = [](GLenum name) {
        const auto* value = reinterpret_cast<const char*>(glGetString(name));
        return std::string(value ? value : "?");
    };
    return text(GL_RENDERER) + " (" + text(GL_VENDOR) + "), OpenGL " + text(GL_VERSION);
}

} // namespace AestraUI

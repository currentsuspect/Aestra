// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// RendererNeverStartedTest: a graphics driver without OpenGL 3.3 is refused before the fonts are set up. Closing the renderer
// then must not touch them: it crashed before the message that says what is wrong (review, #1727). No graphics needed.
#include "NUIRendererGL.h"

#include <cstring>
#include <iostream>
#include <memory>
#include <new>

int main() {
    // Memory that was used before, as a busy heap gives it: a member without a starting value reads as "set".
    alignas(AestraUI::NUIRendererGL) static unsigned char memory[sizeof(AestraUI::NUIRendererGL)];
    unsigned char* volatile used = memory; // volatile: the fill is not optimised away
    std::memset(used, 0x5a, sizeof(memory));
    std::destroy_at(::new (static_cast<void*>(used)) AestraUI::NUIRendererGL());
    std::cout << "PASS: a renderer that never started closes" << std::endl;
    return 0;
}

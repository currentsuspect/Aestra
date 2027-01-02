# AestraPlat

The part of Aestra that talks to the operating system: windows, OpenGL contexts, input, file dialogs, the clipboard, displays and thread priority. The rest of Aestra uses the interfaces in `include/AestraPlatform.h` and doesn't see the system underneath.

| Interface | Windows | Linux |
| --- | --- | --- |
| `IPlatformWindow` | `PlatformWindowWin32` (Win32, WGL) | `PlatformWindowLinux` (SDL2, with X11 where SDL isn't enough) |
| `IPlatformUtils` | `PlatformUtilsWin32` | `PlatformUtilsLinux` (file dialogs through the XDG portal) |

There is no macOS window yet. The audio engine builds on macOS without this module's window.

## Example

```cpp
#include "AestraPlatform.h"

#include <memory>

using namespace Aestra;

int main() {
    if (!Platform::initialize()) return 1;

    std::unique_ptr<IPlatformWindow> window(Platform::createWindow());

    WindowDesc desc;
    desc.title = "Aestra";
    desc.width = 1280;
    desc.height = 720;
    if (!window->create(desc) || !window->createGLContext()) return 1;
    window->makeContextCurrent();

    window->setKeyCallback([](KeyCode key, bool pressed, const KeyModifiers& mods) {
        // handle a key
    });

    window->show();
    while (window->pollEvents()) {
        // draw a frame
        window->swapBuffers();
    }

    window->destroy();
    Platform::shutdown();
}
```

## File dialogs

The dialog functions on `IPlatformUtils` wait until the person answers. On Linux that would freeze the window, so call them through `runFileDialogDetached` in `AestraFileDialog.h`, which runs them on another thread and hands the answer back. A filter is pairs of a name and a pattern with a zero byte after each, so build the string with its length, as `Source/App/MidiFileMenu.cpp` does. A plain literal stops at the first zero.

## Adding to a window

- Every window method must be called from the thread that created the window. The Windows cursor and key-state calls assert it in debug builds.
- `getCurrentModifiers()` returns the keys held now, never a remembered state. Ctrl, Shift and Alt with the mouse wheel depend on it.
- A new method with a default in `IPlatformWindow` must still do the right thing on a system that doesn't override it.

## Test

`PlatformWindowTest` opens a real window, so run it by hand on a computer with a screen:

```bash
cmake --build build --target PlatformWindowTest
```

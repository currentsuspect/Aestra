# Icons

Aestra's icons are small SVG drawings kept in the code, so they stay sharp at any size and take their color from the theme.

## One family

They are all in `AestraUI/Core/NUIAppIcons.h`. Put a new icon there, not next to the control that uses it, so the family stays one family. The rules:

- **Small icons:** a 16-unit grid and one 1.0 line, drawn at exactly 16 px, so straight edges land on whole pixels.
- **The rest:** a 24-unit grid and one 1.5 line.
- Square line ends and sharp corners.
- At most one solid part, and it is the part that does the work.
- `stroke="currentColor"`.

## Using one

```cpp
#include "NUIAppIcons.h"
#include "NUIIcon.h"

auto icon = std::make_shared<AestraUI::NUIIcon>(AestraUI::Icons::kFolder);
icon->setIconSize(16.0f, 16.0f);
icon->setColorFromTheme("textSecondary");
icon->setPosition(x, y);
icon->onRender(renderer);
```

- **Size:** `setIconSize(width, height)`, or `NUIIconSize::Small`, `Medium`, `Large` or `XLarge` for 16, 24, 32 and 48 px. The default is 24.
- **Color:** the whole drawing gets one color. `setColorFromTheme(name)` follows the theme when it changes. `setColor(color)` is fixed. `clearColor()` goes back to the drawing's own colors. The names are on the [colors page](AESTRA_COLOR_SYSTEM.md).
- **The same icon many times:** make one, and call `renderAt(renderer, rect, color)` for each place. Moving one icon around with `setBounds()` makes the window redraw for nothing. The file browser draws its rows this way.
- **Ready-made ones:** `NUIIcon` can also make cut, copy, paste, settings, close, minimize, maximize, check, chevron and trash icons, such as `NUIIcon::createCloseIcon()`.

## An SVG of your own

`loadSVG(text)` takes the drawing as text, and `loadSVGFile(path)` reads a file. ThorVG draws it, so most of SVG works. Keep to shapes and lines all the same. Always give it a `viewBox`.

Each drawing is turned into pixels once for its size and color, and kept. So changing the size or color on every frame is slow, and drawing the same icon again is not.

## When one doesn't show

- **Nothing there:** check the `viewBox`, and that the color differs from what is behind it.
- **Wrong color:** call `setColorFromTheme()` on the icon. Without a color, the drawing keeps its own.
- **Blurred:** draw a 16-unit icon at 16 px, on whole pixels.

# Colors

Every color in Aestra has a name, and each theme gives the names their values. Draw with the name, and your component works in every theme.

```cpp
auto& theme = AestraUI::NUIThemeManager::getInstance();
renderer.fillRect(bounds, theme.getColor("backgroundSecondary"));
```

## The themes

There are five, and each comes in dark, light and high contrast: Ink, Ember, Obsidian Moss, Solace and Monolith. Monolith dark is the default in the app.

Their values are in `AestraUI/Core/NUIKitThemes.inc`. Don't edit that file by hand: `tools/theme/gen_kit_themes.py` writes it from the theme kit, where colors are designed and checked for contrast. This page leaves the values out, because they change and the names don't.

## The names

**Surfaces**, from the back to the front:

| Name | Where |
| --- | --- |
| `backgroundPrimary` | The bed behind everything |
| `backgroundSecondary` | Panels and cards |
| `surfaceTertiary` | Dialogs, menus and controls |
| `surfaceRaised` | Something lifted above a panel |

**Accent and selection.** The accent means one of three things: this is selected, this is the playhead, or this is text to act on.

| Name | Where |
| --- | --- |
| `primary`, `primaryHover`, `primaryPressed` | The main button, and its states |
| `selected`, `selectedText` | A selected item and the text on it |
| `selectionFill`, `selectionTint`, `selectionEdge` | Inside, behind and around a selection |
| `hoverSelected` | A selected item under the pointer |
| `accentText` | Accent-colored text |
| `playhead` | The playhead |

**Text:** `textPrimary`, `textSecondary`, `textMuted`, `textDisabled`, `textLink`, `textCritical`, and `textOnPrimary` for text on the accent.

**Lines:** `borderSubtle`, `borderStrong`, `borderActive`, `divider` and `focusRing`.

**Any control:** `hover` and `pressed`.

**What a track is doing:** `armed`, `recording`, `muted`, `soloed` and `bypassed`. These are separate from selection, so a muted track and a selected one never look alike.

**Messages:** `success`, `warning`, `error` and `info`.

The full list is in `NUIThemeProperties` (`AestraUI/Core/NUIThemeSystem.h`). The hex values in its comments are from an older theme.

## Rules

- **Never write a color value in a component.** Add a name if none fits.
- **Don't tint the accent yourself.** `getColor("primary").withAlpha(0.2f)` ignores what the theme chose for a selection. Use the selection names. `SelectionTokenGuardTest` fails when a file does this.
- **Look at it in a light and a high contrast theme too,** not only in the dark one.

## Trying a change

[Previewing a theme](../../developer/ui-theme-preview.md) shows how to see a color in the real app, without changing any code.

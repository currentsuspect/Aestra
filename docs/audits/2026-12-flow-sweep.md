# Flow sweep audit — selection and editing gestures by surface (2026-12)

Read from the code on `develop` at `249674f`, except the Audio clip editor pieces row, whose
citations are to this PR's head tree (its Ctrl+A cells describe the change itself, so baseline
line numbers would point at the wrong code). The Automation points and Automation clips rows
were likewise updated to the Prompt 1 automation-editing PR's head tree (marquee, Delete key
and body right-click describe that change); all other rows remain the `249674f` snapshot.
One word per cell, with the file:line that proves it:

- **yes** — the gesture works on this surface.
- **no** — the gesture is absent on this surface.
- **menu** — right-click opens a context menu.
- **erase** — right-click removes the item immediately.

"Delete" means the Delete/Backspace **key**. "Undo" means the surface's edits (at least its
deletes) land in the command history as one undoable step.

| Surface | Click select | Ctrl/Shift+click | Marquee | Ctrl+A | Delete | Right-click | Undo |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Timeline clips | yes — TrackUIComponent.cpp:2940 | yes — TrackUIComponent.cpp:2933 | yes — TrackManagerUIEvents.cpp:592 | yes — TrackManagerUIEvents.cpp:1167 | yes — TrackManagerUIEvents.cpp:1116 | erase — TrackUIComponent.cpp:3002 | yes — TrackManagerUIClipOps.cpp:1204 |
| Automation points | yes — TrackUIComponent.cpp:2395 | yes — TrackUIComponent.cpp:2388 | yes — TrackUIComponentAutomationRow.cpp:310 | menu — TrackUIComponentAutomationRow.cpp:481 | yes — TrackManagerUIEvents.cpp:1163 | menu — TrackUIComponent.cpp:2373 | yes — TrackUIComponentAutomationRow.cpp:452 |
| Automation clips | yes — AutomationClipLayer.cpp:235 | no — AutomationClipLayer.cpp:249 | no — AutomationClipLayer.cpp:194 | no — TrackManagerUIEvents.cpp:1220 | yes — AutomationClipLayer.cpp:137 | menu — AutomationClipLayer.cpp:219 | yes — AutomationClipLayer.cpp:160 |
| Piano roll notes | yes — PianoRollNoteLayer.cpp:1307 | yes — PianoRollNoteLayer.cpp:1259 | yes — PianoRollNoteLayer.cpp:1406 | yes — PianoRollNoteLayer.cpp:1729 | yes — PianoRollNoteLayer.cpp:1672 | erase — PianoRollNoteLayer.cpp:1014 | yes — PianoRollPanel.cpp:626 |
| Arsenal rows/steps | yes — ArsenalPanel.cpp:751 | yes — ArsenalPanel.cpp:742 | no — UnitRow.cpp:1111 | rows yes · steps no — ArsenalPanel.cpp:2031, UnitRow.cpp:1523 | yes — ArsenalPanel.cpp:2106 | menu — UnitRow.cpp:984 | yes — UnitRow.cpp:811 |
| Audio clip editor pieces | yes — ClipPiecesView.cpp:286 | no — ClipPiecesView.cpp:286 | no — ClipPiecesView.cpp:248 | yes — AudioClipEditorPanelPieces.cpp:635 | yes — AudioClipEditorPanelPieces.cpp:672 | no — ClipPiecesView.cpp:263 | yes — AudioClipEditorPanelPieces.cpp:287 |
| Markers | yes — TrackManagerUIMarkers.cpp:244 | no — TrackManagerUIMarkers.cpp:354 | no — TrackManagerUIMarkers.cpp:354 | no — TrackManagerUI.cpp:773 | yes — TrackManagerUIEvents.cpp:1083 | menu — TrackManagerUIMarkers.cpp:234 | yes — TrackManagerUIMarkers.cpp:378 |
| Takes | yes — TakesPanel.cpp:846 | no — TakesPanel.h:294 | no — TakesPanel.h:294 | no — TakesPanel.cpp:451 | no — TakesPanel.cpp:451 | no — TakesPanel.cpp:829 | no — TakeManager.cpp:747 |
| Audition queue | yes — AuditionQueuePage.cpp:212 | no — AuditionQueuePage.cpp:200 | no — AuditionQueuePage.cpp:165 | no — AuditionQueuePage.h:27 | no — AuditionQueuePage.cpp:205 | menu — AuditionQueuePage.cpp:197 | no — AuditionQueuePage.cpp:151 |
| Pattern browser | yes — PatternBrowserPanel.cpp:790 | no — PatternBrowserPanel.cpp:790 | no — PatternBrowserPanel.cpp:844 | no — PatternBrowserPanel.h:68 | no — PatternBrowserPanel.cpp:207 | menu — PatternBrowserPanel.cpp:812 | no — PatternManager.h:201 |
| Mixer inserts | no — PluginBrowserPanel.cpp:1136 | no — PluginBrowserPanel.cpp:1136 | no — PluginBrowserPanel.cpp:1162 | no — PluginBrowserPanel.h:365 | no — PluginBrowserPanel.cpp:1197 | menu — PluginBrowserPanel.cpp:1169 | yes — MixerViewModel.cpp:1289 |

## Notes on the close calls

- **Timeline clips:** Shift+click adds to the selection (TrackUIComponent.cpp:2933); a plain
  Ctrl+click behaves like a plain click. Plain right-click on a clip deletes it at once
  (TrackUIComponent.cpp:3002, undoable); Shift+right-click opens the routing menu instead
  (TrackUIComponent.cpp:3000).
- **Automation points:** Shift+click and Ctrl+click toggle a point (TrackUIComponent.cpp:2388);
  a plain press on an already-selected point keeps the group so the drag moves it together
  (TrackUIComponentAutomationRow.cpp:393). Ctrl+drag on empty lane space marquee-selects
  (TrackUIComponentAutomationRow.cpp:310, `AutomationLaneEditing.h:224`); a plain press still adds
  a point. There is no Ctrl+A key for points — "Select All Points" is a right-click menu item
  (TrackUIComponentAutomationRow.cpp:481), deliberately menu-only: there is no single
  focused-lane signal to route a key to without a new focus mechanism. The Delete key reaches
  points only after the clip/marker branches (TrackManagerUIEvents.cpp:1163), so outside
  automation it still deletes clips/markers; selected points win over a selected automation
  clip. Right-click opens the menu (TrackUIComponent.cpp:2373) and never deletes at once.
  Escape clears the point selection (TrackManagerUIEvents.cpp:1178).
- **Automation clips:** click selection lives on the header grip and the menu on header or body
  (AutomationClipLayer.cpp:235, :219); Ctrl+drag copies the clip rather than extending a
  selection (AutomationClipLayer.cpp:249). The Delete key now deletes a selected clip when no
  point selection wins (AutomationClipLayer.cpp:137, routed at TrackManagerUIEvents.cpp:1163).
- **Piano roll notes:** Ctrl+click toggles one note (PianoRollNoteLayer.cpp:1259), Shift+click
  adds (PianoRollNoteLayer.cpp:1303). Right-click and right-drag erase notes
  (PianoRollNoteLayer.cpp:1014), committed as one undo step on release.
- **Arsenal rows/steps:** rows and steps share the row. Steps: click on a placed note selects,
  Shift+click adds (UnitRow.cpp:793), drag paints/erases rather than marquee-selecting
  (applyRangeSelection at UnitRow.cpp:1111 has no caller), right-drag erases crossed pads while
  right-click on the row body opens the row menu (UnitRow.cpp:960, :984). Ctrl+A is split, too:
  when Arsenal owns the selection keys it selects all units (or all patterns in pattern mode,
  ArsenalPanel.cpp:2031); steps have their own row-level Ctrl+A (UnitRow.cpp:1523) that the
  panel handler pre-empts, so selecting all steps from the panel is a gap.
- **Audio clip editor pieces:** a press picks one piece (ClipPiecesView.cpp:286; the handler
  never reads modifiers) and a drag moves the piece (ClipPiecesView.cpp:248). Ctrl+A picking
  every piece is this PR's change (AudioClipEditorPanelPieces.cpp:635); Delete/Reverse/Duplicate
  and the piece knobs then act on the whole pick. The strips take the left button only
  (ClipPiecesView.cpp:263) — no right-click menu.
- **Markers:** selection is a single marker id (TrackManagerUIMarkers.cpp:354), so there is no
  modifier-click, marquee or Ctrl+A form. Delete reaches a marker only when no clip selection
  owns the key (TrackManagerUIEvents.cpp:1083).
- **Takes:** the single selected row is an int (TakesPanel.h:294). The panel's key handler is
  rename-only (TakesPanel.cpp:451): no Ctrl+A, no Delete key (deleting a take is the dock's
  Delete button), and the mouse handler takes the left button only (TakesPanel.cpp:829).
  Take deletes edit the on-disk manifest (TakeManager.cpp:747) outside the command history, so
  they are not undoable — bringing rows over from an older take is the exception, one undo step.
- **Audition queue:** a click plays the row — now-playing is the only selection state
  (AuditionQueuePage.cpp:212). Dragging a row reorders it (AuditionQueuePage.cpp:165). There is
  no key handler at all (AuditionQueuePage.h:27 declares the mouse handler only): removal is the
  row's × button or the menu (AuditionQueuePage.cpp:205, :151), both straight engine calls with
  no undo step.
- **Pattern browser:** single selection, left-click pick (PatternBrowserPanel.cpp:790), drag
  onto the timeline past a threshold (PatternBrowserPanel.cpp:844) instead of a marquee, no key
  handler (PatternBrowserPanel.h:68). Deleting a pattern is the footer button / menu calling
  PatternManager::removePattern (PatternBrowserPanel.cpp:207), a direct erase from the pattern
  map (PatternManager.h:201) — not an undoable command on this path.
- **Mixer inserts:** a single press on a slot starts a reorder drag and a double-click opens the
  editor (PluginBrowserPanel.cpp:1136, :1158) — there is no persistent slot selection to extend,
  Ctrl+A or Delete-key. Removal is the right-click menu's Delete (PluginBrowserPanel.cpp:1197),
  which lands as RemovePluginCommand (MixerViewModel.cpp:1289), so it is undoable.

## Follow-up list (the "no" cells)

- **Automation points:** Ctrl+A key (menu-only by design, see the note above).
- **Automation clips:** Ctrl/Shift+click, marquee, Ctrl+A.
- **Arsenal rows/steps:** marquee; steps' panel-level Ctrl+A (selects units/patterns instead).
- **Audio clip editor pieces:** Ctrl/Shift+click, marquee, right-click.
- **Markers:** Ctrl/Shift+click, marquee, Ctrl+A.
- **Takes:** Ctrl/Shift+click, marquee, Ctrl+A, Delete key, right-click, undo.
- **Audition queue:** Ctrl/Shift+click, marquee, Ctrl+A, Delete key, undo.
- **Pattern browser:** Ctrl/Shift+click, marquee, Ctrl+A, Delete key, undo.
- **Mixer inserts:** click select (persistent), Ctrl/Shift+click, marquee, Ctrl+A, Delete key.

Timeline clips and piano roll notes are the only surfaces with no gaps.

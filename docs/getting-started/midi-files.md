# MIDI Files: Import and Export

Aestra reads and writes Standard MIDI Files (`.mid` / `.midi`), so a bassline, a drum groove or a
chord progression made somewhere else can become an Arsenal pattern, and a pattern can leave as a
file another DAW will open.

Both commands live in the **File** menu, and you can also drag a MIDI file in.

## Import MIDI File...

**File → Import → MIDI file...** turns a MIDI file into patterns.

- **One pattern per MIDI track that has notes.** Each track becomes a pattern in the Arsenal, named
  after the track. A track with no name takes the file's name (`Song`, `Song 2`, ...).
- **Tempo-only tracks are skipped.** The file's tempo map and time signatures are read, but they are
  not turned into patterns.
- **All the notes land on one row.** They go to the row you are editing: the active pattern's row,
  else the row you have selected, else the first row. A file's tracks are *not* spread across separate
  rows, and a file never creates rows.
- **The whole import is one undo step.** A file with five tracks is five patterns, and one **Undo**
  removes all of them. **Redo** puts them back, so anything that remembered a pattern keeps working.
- **Pattern length** rounds up to a whole 4/4 bar after the last note, never under one bar.
- **The file's tempo** is applied *only* when the project is empty (no notes in any pattern, nothing on
  the timeline). The tempo is part of the same undo step. When the project already has music, its
  tempo is left alone and Aestra tells you the file's tempo instead.

### Dragging a file in

Drag a `.mid` or `.midi` file from the file browser or your desktop:

- **Onto the timeline:** the patterns are imported and placed as clips where you drop them. With more than
  one, each goes on its own track, and Aestra adds tracks when there is no empty one.
- **Onto an Arsenal row:** the notes go to that row, and the first new pattern opens.

Either way it is one undo step, and the rules on this page still apply.

### Before you import

Aestra needs somewhere to put the notes, so **the Arsenal must have at least one row**. If it is
empty, the import stops and says so rather than creating patterns that no instrument can play. Add an
instrument to the Arsenal first, then import.

### What is rejected

Aestra says what is wrong instead of importing half a file:

| File | Result |
| --- | --- |
| Not a MIDI file (no `MThd` header) | Rejected |
| Format 2 (independent sequences) | Rejected — format 0 and 1 are supported |
| SMPTE time division | Rejected — PPQ files only |
| Fewer tracks than the header declares | Rejected — the file is incomplete |
| A track that stops before its End of Track | Rejected — the file is truncated |
| Running status, velocity-0 note-offs, sysex, unknown meta events | Read or skipped correctly |

Notes still sounding when a track ends are closed at the end of that track rather than dropped.

## Export a pattern as MIDI

**File → Export → Selected pattern as MIDI...** writes the active pattern.

- Select a pattern that has notes first; with none selected, the export stops and tells you.
- The file is **format 1** at **480 ticks per quarter note**, with the project's tempo on beat 0. Beat
  positions on the 1/480 grid survive the round trip exactly.
- **One track per row** the pattern plays, named after the row, so a pattern that spans a kick and a
  hat comes back as two tracks. A pattern that plays one row takes the pattern's name.
- Writing is atomic: the file is written next to the target and only then renamed over it, so a failed
  export never leaves half a file where your old one was.

## What is not there yet

- Import does not create Arsenal rows, and it does not pick an instrument for you.
- A file's time signatures are read but not applied to the project.

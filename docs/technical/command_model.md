# Commands and undo

Every edit in Aestra is a command, and the history keeps the commands so they can be undone. This page says how that works today. The code is in `AestraAudio/include/Commands/`.

## A command

A command is a class that derives from `ICommand` (`ICommand.h`):

| Method | What it does |
| --- | --- |
| `execute()` | Makes the change |
| `undo()` | Takes it back |
| `redo()` | Makes it again. It has no default, so decide whether it is the same as `execute()` |
| `getName()` | The words the Edit menu and the Versions steps show |
| `getSizeInBytes()` | About how much memory it holds, for the history's limit |
| `changesProjectState()` | Whether the project counts as changed. True unless you say otherwise |
| `isUndoable()` | Whether the last run changed anything. If not, it is not kept |
| `footprint()` | What it touched, for undoing one step and keeping the later ones. Without it, the command counts as touching everything |
| `type()`, `serialize()` | A name and data, for commands that are saved or listed |

Two rules keep undo right:

1. **Save what undo needs before you change it.** Undo puts back the values the command saved. It never asks the model what the old value was, because by then the model may have moved on.
2. **Hold ids, not pointers.** A clip or a track can be deleted and brought back between an edit and its undo.

## The history

`TrackManager` owns one `CommandHistory` for the project.

| Call | When to use it |
| --- | --- |
| `pushAndExecute(cmd)` | The usual way: runs the command and keeps it |
| `pushExecuted(cmd)` | The change is already made, for example after a drag. It returns false when the command was not kept |
| `undo()`, `redo()` | One step |
| `undoTo(index)`, `redoTo(index)` | Several steps, from the steps list |
| `undoJust(index)` | Undoes one older step and keeps the later ones, or says which later steps depend on it. Tested, but nothing in the app calls it yet |
| `clear()` | A project was opened or closed, or an older version was brought back |

It keeps up to 100 steps and about 100 MB. Past either limit, the oldest step goes.

A new edit clears the redo steps.

## Several edits as one step

- **`MacroCommand`:** you have all the commands at the start. Add them and push the macro.
- **`CommandTransaction`:** the same, and it can also take commands that have already run. Call `markExecuted()` on it, then `pushExecuted()`. Dropping a MIDI file works this way, because each clip needs the track made just before it.

Both undo their commands in reverse order.

## When something fails

`CommandHistory` catches what a command throws, and writes it to the error output. `undo()` and `redo()` return false; `pushAndExecute()` tells the caller nothing.

- **`execute()` throws:** the command is not kept.
- **`undo()` throws:** the step stays on the undo side.
- **`redo()` throws:** the step stays on the redo side.

A command that can be refused should check first, and answer false from `isUndoable()` when it changed nothing.

## Threads

Commands run on the interface thread. The sound thread never runs one, and sound does not stop for an edit: the command changes the model, a new audio graph is built from it, and the engine swaps to that between blocks. The [threading model](THREADING_MODEL.md) has the rules.

The history runs each command without holding its lock, so a command may ask the history something.

## Listening for changes

`addOnStateChanged(callback)` runs after every change to the history. Listeners add up, and there is no way to replace them all, because several parts of the app listen and don't know about each other.

`TrackManager` listens to its own history and marks the project as changed. So an edit that goes through the history doesn't call `markModified()` itself.

## In the app

| Keys | What happens |
| --- | --- |
| **Ctrl+Z** | Undo |
| **Ctrl+Y** or **Ctrl+Shift+Z** | Redo |

The Edit menu names the step. A text box that you are typing in keeps its own undo until you leave it.

Muse, the command line and the local socket make the same commands, through `CommandRegistry` and `MuseService`. So anything they do can be undone too.

## Adding a command

1. Look in `AestraAudio/include/Commands/` first. There are over eighty, and yours may exist.
2. Save the old values, and give the command a footprint.
3. Test: run it, undo it, redo it, and compare the model each time.
4. If Muse should have it, add it to `CommandRegistry.cpp` and `MuseGrammar.cpp`.

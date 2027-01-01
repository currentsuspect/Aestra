# Project loader: what is left

What could still be better in how `ProjectSerializer` opens an `.aes` file. Checked against the code on 1 January 2027.

## Still to do

- **Load beside, then swap.** Loading checks the whole file first, without touching the open project. After that it clears the project and builds the new one in its place. If that fails, it goes back with a private copy it saved just before. Building the new project separately and swapping it in at the end would not need that copy.
- **Report every problem the same way.** `ProjectLoadReport` has the clips, notes, routing and clip timing that were repaired. Missing sounds and plugins have lists of their own. Other problems, such as an automation curve whose target isn't recognized, only go to the log.
- **More damaged projects in the tests.** `ProjectDamageSweepTest` changes, removes and cuts bytes in about two thousand ways. Nothing yet makes random files that are well formed but point at patterns, channels or plugins that don't exist.

## Done since this list was first written

- **A missing pattern keeps its clip.** The clip gets a silent placeholder pattern, and its own name is left alone.
- **Finding moved sounds.** Aestra asks for the new place of a sound it can't find, and opens the song without it if you prefer.
- **Tests for damaged files, old versions and routing that points nowhere.**

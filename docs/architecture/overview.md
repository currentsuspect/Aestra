# Architecture

How Aestra is put together, and where to look for a thing. Names on this page are real classes and folders, so you can search for them.

## The modules

```mermaid
graph TD
    App["Source: the app"] --> UI[AestraUI]
    App --> Audio[AestraAudio]
    App --> License[AestraLicense]
    UI --> Audio
    UI --> Plat[AestraPlat]
    Audio --> Plat
    License --> Core[AestraCore]
    Plat --> Core
```

An arrow means "uses". The audio engine never uses the interface, so it builds and runs without a window. The interface does use the engine: its mixer, piano roll and plugin editors read the engine's classes directly. Some of its mixer widgets also include headers from `Source/Components/`, a lower folder reaching up into the app.

| Folder | What it holds | More |
| --- | --- | --- |
| `AestraCore/` | Files, JSON, logging, threads and math | [README](https://github.com/currentsuspect/Aestra/blob/develop/AestraCore/README.md) |
| `AestraPlat/` | Windows, input, dialogs and the clipboard, on Windows and Linux | [README](https://github.com/currentsuspect/Aestra/blob/develop/AestraPlat/README.md) |
| `AestraAudio/` | The engine, the song model, every edit, playback, plugin hosting, recording and export | [README](https://github.com/currentsuspect/Aestra/blob/develop/AestraAudio/README.md) |
| `AestraUI/` | The interface toolkit, and widgets such as the mixer and the piano roll | [README](https://github.com/currentsuspect/Aestra/blob/develop/AestraUI/README.md) |
| `AestraLicense/` | Accounts, signed licenses and the update client | `AestraLicense/include/` |
| `AestraPlugins/` | Aestra Rumble. The other built-in effects are in `AestraAudio/` under `Plugin/` | `AestraPlugins/AestraRumble/` |
| `Source/` | The app: startup, the window, panels, settings and project files | below |

## The programs

| Program | What it is |
| --- | --- |
| `Aestra` | The app |
| `AestraPluginHost` | Opens VST3 and CLAP plugins in a process of its own, so a plugin that crashes doesn't take the app with it |
| `AestraUpdater` | Swaps in a new version after the app closes |
| `AestraCrashHelper` | Writes down a crash on Windows |
| `AestraHeadless` | Runs the engine without a window, for tests and offline renders |
| `AestraHeadlessExport` | Makes a short test song from a template and writes it to a WAV file, without a window |
| `muse` | Sends Muse commands to a running Aestra from the command line |
| `muse-agent` | Lets a language model you choose drive Aestra with those commands. Built only when libcurl is found |
| `MuseRepl` | Takes the same commands without the app, and draws the pictures Muse uses to check its work |

## The app

| Class | Job |
| --- | --- |
| `AestraApp` (`Source/App/`) | Starts everything, runs the main loop, and owns the menus, saving and recovery |
| `AestraWindowManager` (`Source/Core/`) | The window and the renderer |
| `AestraAudioController` (`Source/Core/`) | Opens the sound device and connects it to the engine |
| `AestraContent` (`Source/Core/`) | Everything inside the window: the panels and how they work together |
| `ProjectSerializer` (`Source/Core/`) | Reads and writes `.aes` files |

## The song

The model is in `AestraAudio/include/Models/`. `TrackManager` is the way in: it holds the mixer channels, the patterns (`PatternManager`), the timeline (`PlaylistModel`) and the Arsenal's sounds (`UnitManager`).

A **pattern** holds notes or audio. A **clip** is a place on the timeline that points at a pattern, so clips of the same pattern change together.

## An edit

1. You do something: a click, a key, or a command from Muse or a script.
2. It becomes a command (`AestraAudio/include/Commands/`) that knows how to do and undo one thing.
3. `CommandHistory` runs it and keeps it for undo. Several commands can go in one `MacroCommand`, which is one undo step.
4. The command changes the model, and asks for a new audio graph when the sound has to change.

Muse, the command line and the local socket all go through `MuseService`, which uses the same commands. So anything a script does can be undone.

## The sound

```mermaid
graph LR
    Model[Song model] -->|AudioGraphBuilder| Graph[Audio graph snapshot]
    Graph --> Engine["AudioEngine::processBlock"]
    Queue[AudioCommandQueue] --> Engine
    Engine --> Driver[AudioDeviceManager]
    Driver --> Out[Speakers]
```

- The interface thread builds an unchanging copy of the mixer and the clips, and the engine swaps to it between blocks.
- Small changes, like play, stop and volume, go through a lock-free queue.
- `PatternPlaybackEngine` schedules notes a little ahead of time, so a slow frame doesn't drop one.
- `AudioExporter` renders through the same engine, so an export matches playback.
- Each channel has an `EffectChain`. VST3 and CLAP plugins in it are `OutOfProcessPluginInstance`s that talk to `AestraPluginHost`.

## Threads

The sound thread never allocates, locks, reads a file or waits. The interface thread and the workers do that for it. The [threading model](../technical/THREADING_MODEL.md) has the rules and the ways threads may talk to each other.

## Before you change something

| Area | Read first |
| --- | --- |
| Anything | [Engineering health](../technical/engineering-health.md) |
| The engine | [Who owns an engine](../technical/audio/AUDIO_ENGINE_OWNERSHIP.md) |
| Volume and pan | [Pan law](../technical/audio/PAN_LAW_POLICY.md) |
| Loading sounds | [Decode failures](../technical/audio/DECODE_FAILURE_POLICY.md) |
| The interface | [Coordinates in AestraUI](../technical/ui/COORDINATE_SYSTEM_QUICK_REF.md) |
| Tests | [Testing](../technical/testing_ci.md) |

# API reference

Aestra is an app, not a library, so its headers are not a stable API. They can change in any version. The reference is for people who read or change the code.

## Read it in the code

Start at the header. Most classes say what they are for and which thread may call them.

| You want | Look in |
| --- | --- |
| The engine, devices and the audio graph | `AestraAudio/include/Core/` |
| Tracks, clips, patterns and units | `AestraAudio/include/Models/` |
| Edits and undo | `AestraAudio/include/Commands/` |
| Plugin hosting and the built-in effects | `AestraAudio/include/Plugin/` |
| Reading, recording and exporting audio | `AestraAudio/include/IO/` |
| Windows, input and dialogs | `AestraPlat/include/AestraPlatform.h` |
| Interface components and drawing | `AestraUI/Core/NUIComponent.h`, `AestraUI/Graphics/NUIRenderer.h` |
| Files, JSON, logging and threads | `AestraCore/include/` |

Engine code is in the namespace `Aestra::Audio`, interface code in `AestraUI`, and the rest in `Aestra`.

## Build the reference

With [Doxygen](https://www.doxygen.nl/) installed, run this in the repository root:

```bash
doxygen Doxyfile
```

Then open `docs/api-reference/html/index.html`. Graphviz adds diagrams. The [API documentation guide](https://github.com/currentsuspect/Aestra/blob/main/docs/API_DOCUMENTATION_GUIDE.md) has more on writing comments for it.

## Control Aestra from a script

That is a different thing, and needs no C++: a running Aestra takes commands through Muse's command line, `muse`. Build it, start Aestra with a port, and give `muse` the same one:

```bash
cmake --build build --target muse
AESTRA_MUSE_PORT=41952 ./build/bin/Aestra

# in another terminal
./build/bin/muse --port 41952 list_units
./build/bin/muse --port 41952 set_bpm --value 140
```

See [Muse and scripts](https://github.com/currentsuspect/Aestra#muse-and-scripts) in the repository's README.

See also the [architecture](../architecture/overview.md).

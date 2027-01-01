# Check your build

A quick way to see that what you built works, after following [Building Aestra](building.md).

## The app

Start it (`./build/bin/Aestra`, or `.\build\bin\Aestra.exe` on Windows). On a first start it asks two short questions, then opens the Timeline. Two things worth looking at:

- **Sound:** open **File > Settings...**, go to **Audio** and press **Test sound**.
- **Plugins:** if VST3 or CLAP plugins you have installed don't appear, see [VST3 plugins don't show up](building.md#vst3-plugins-dont-show-up-in-my-build).

## The engine, without a screen or speakers

`AestraHeadless` opens a project, renders it the way Export does, and says whether the result is right. It's built by both the app and the headless configuration:

```bash
cmake --build build --target AestraHeadless
./build/bin/AestraHeadless --check my-song.aes
```

It prints a short report as JSON and sets its exit code:

| Exit code | Meaning |
| --- | --- |
| 0 | The song rendered and passed every check |
| 1 | It rendered, but failed a check. By default a silent render, a missing or changed sound file and a missing plugin all count as failures |
| 2 | It couldn't be checked: the project can't be read, or the render failed |

Add `--out song.wav` to keep the render and listen to it.

## The tests

```bash
cmake --build build --target CommandHistoryTest
ctest --test-dir build -R CommandHistoryTest --output-on-failure
```

[Testing and CI](../technical/testing_ci.md) covers the full suite.

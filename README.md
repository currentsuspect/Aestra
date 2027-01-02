# Aestra

**Make music, not excuses.**

Aestra is a DAW for people who want to make music without buying an expensive computer or expensive software first. It runs on Windows and Linux, and it is free to download.

**[Download the beta](https://www.aestra.studio/download)** · [Website](https://www.aestra.studio) · [Docs](https://www.aestra.studio/docs) · [Discord](https://discord.gg/WW4JSNex4u)

<picture>
  <source media="(prefers-color-scheme: light)" srcset="docs/images/readme/timeline-light.png">
  <img src="docs/images/readme/timeline-dark.png" alt="The timeline with a whole song on it: drums, bass, chords, stabs and pads in twelve tracks">
</picture>

These are real pictures of the app, playing a song made in Aestra. They follow your GitHub theme, light or dark.

## Start with a beat

The Arsenal holds your sounds and your patterns. Tap in steps, play notes, put a plugin next to a sample, then press **Place in timeline** when it feels right.

<picture>
  <source media="(prefers-color-scheme: light)" srcset="docs/images/readme/arsenal-light.png">
  <img src="docs/images/readme/arsenal-dark.png" alt="The Arsenal: a drum and bass pattern with kick, snare, clap and hi-hat rows">
</picture>

## Write the notes

The piano roll names your chords as you write and shows which notes fit the key. Muse listens to your pattern and offers ideas for the next bar. You can take one, or turn it off.

<picture>
  <source media="(prefers-color-scheme: light)" srcset="docs/images/readme/roll-light.png">
  <img src="docs/images/readme/roll-dark.png" alt="The piano roll with chord names over each bar and three ideas from Muse for the next one">
</picture>

## Mix it

Every channel has inserts, sends and a real meter. The master shows loudness and true peak, so you know where you stand before you export.

<picture>
  <source media="(prefers-color-scheme: light)" srcset="docs/images/readme/mixer-light.png">
  <img src="docs/images/readme/mixer-dark.png" alt="The mixer while the song plays, with channel meters and loudness on the master">
</picture>

## What is inside

- **Plugins:** VST3 and CLAP. Each one runs apart from Aestra, so if a plugin crashes, you get a Restart button and your song stays open.
- **Your own sounds:** WAV, AIFF, FLAC, MP3, OGG and more. Drag them in from your computer.
- **Recovery:** Aestra saves copies as you work, and offers them back after a crash.
- **An engine of our own:** C++17, with the audio, the effects and the interface built together, so it stays quick on modest computers.
- **Themes:** five of them, each in light and dark.

## Muse and scripts

Muse is also a way to control a running Aestra from outside, using the same commands the interface uses. Scripts and AI agents can work on a project with you.

The `muse` command isn't in the download, so you need a [build from source](#building). Aestra listens only when you start it with a port:

```bash
cmake --build build --target muse
AESTRA_MUSE_PORT=41952 ./build/bin/Aestra
```

Then, in another terminal:

```bash
export AESTRA_MUSE_PORT=41952
./build/bin/muse list_units
./build/bin/muse set_bpm --value 140
./build/bin/muse render_pattern --pattern 1 --file /tmp/loop.wav
```

## Where it is today

Aestra is in **beta** (0.9). You can make a whole song in it, and you will still find rough edges. Keep backups of the songs you care about.

- Windows and Linux are supported. The engine is tested on macOS too, but there is no Mac app yet.
- Found a bug? Post it on [Discord](https://discord.gg/WW4JSNex4u) or [open an issue](https://github.com/currentsuspect/Aestra/issues). Say what you did and what happened.

## Building

Aestra uses CMake and a C++17 compiler. On Linux:

```bash
git clone https://github.com/currentsuspect/Aestra.git
cd Aestra

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target Aestra AestraPluginHost --parallel
./build/bin/Aestra
```

Install [the packages it needs](docs/getting-started/building.md#2-install-what-it-needs) first, or configuring stops with an error. The [Build Guide](docs/getting-started/building.md) has those, the Windows steps, VST3 support, the tests and troubleshooting.

## Documentation

- [Documentation home](docs/README.md)
- [Build guide](docs/getting-started/building.md)
- [Contributor guide](docs/developer/contributing.md)
- [Testing and CI](docs/technical/testing_ci.md)
- [Engineering health](docs/technical/engineering-health.md) — the properties a change must not break
- [Audio engine ownership](docs/technical/audio/AUDIO_ENGINE_OWNERSHIP.md) — who owns an engine, and who only borrows one
- [Changelog](CHANGELOG.md)

User guides: https://www.aestra.studio/docs

## Contributing

Aestra is developed in the open, and contributions are welcome.

Before making changes, read [CONTRIBUTING.md](CONTRIBUTING.md) and the [contributor guide](docs/developer/contributing.md).

## License

The code is public to read, but Aestra is **not open source**. It uses the Aestra Studios Source-Available License (ASSAL) v1.2.

The music you make with Aestra is 100% yours, and you can sell it.

You can use Aestra, build it, and change your own copy for personal and educational use. You cannot share modified versions, use the software commercially, or build a competing product from it without written permission. This is a summary; the license is what counts:

- [LICENSE](LICENSE): the agreement itself
- [LICENSING.md](LICENSING.md): a plain-language guide
- [NOTICE](NOTICE): third-party notices

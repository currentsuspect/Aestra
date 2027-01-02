# AestraAudio

Everything that makes, plays, records, saves and hosts sound. It builds and runs without a window, which is how the tests and `AestraHeadless` use it.

## What is where

Headers are in `include/` and sources in `src/`, under the same names.

| Folder | What it holds |
| --- | --- |
| `Core/` | `AudioEngine`, the audio graph, routing, device management and autosave |
| `Models/` | The song: tracks, clips, patterns, units and mixer channels |
| `Commands/` | Every edit that can be undone |
| `Playback/` | Pattern playback, the metronome, previews and Audition |
| `DSP/` | Resampling, oversampling, metering, dither and pan law |
| `Plugin/` | Aestra's own effects, VST3 and CLAP hosting, and the separate process they run in |
| `Presets/` | Preset files and the library |
| `IO/` | Reading audio, recording and export |
| `Midi/`, `Music/`, `Harmony/` | MIDI files, keys, scales and chords |
| `Analysis/`, `Denoise/`, `Muse/` | Audio analysis, noise removal and Muse's ideas |
| `Drivers/`, `src/Win32/`, `src/Linux/` | Talking to sound hardware |
| `External/` | Code from other projects, each with its license |

## Sound hardware

| System | Drivers |
| --- | --- |
| Windows | ASIO, WASAPI exclusive, WASAPI shared, and RtAudio as a fallback |
| Linux | RtAudio, over PulseAudio or ALSA. JACK is off unless you build with `-DRTAUDIO_API_JACK=ON`, and isn't supported yet. |

A silent driver is always there as a last resort, so the app still opens on a computer with no sound device. ASIO support is described in [the ASIO page](../docs/technical/audio/MINIMAL_ASIO_STRATEGY.md).

## The rules of the audio thread

- It never allocates, locks, reads a file or waits.
- Other threads talk to it through lock-free queues and published snapshots.
- Functions it calls are marked `AESTRA_RT_NONBLOCKING`, and CI checks them (`scripts/ci/check-rt-effects.sh`).

Read these before you change it:

- [Engineering health](../docs/technical/engineering-health.md)
- [Threading model](../docs/technical/THREADING_MODEL.md)
- [Who owns an engine](../docs/technical/audio/AUDIO_ENGINE_OWNERSHIP.md)
- [Pan law](../docs/technical/audio/PAN_LAW_POLICY.md)

## Tests

```bash
ctest --test-dir build-ci -L '^contract:audio$' --output-on-failure
```

[Testing](../docs/technical/testing_ci.md) explains the build and the labels.

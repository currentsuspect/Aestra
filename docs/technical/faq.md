# Frequently asked questions

- [Using Aestra](#using-aestra)
- [When something is wrong](#when-something-is-wrong)
- [Building and contributing](#building-and-contributing)
- [License](#license)

## Using Aestra

### What is Aestra?

A digital audio workstation (DAW): an app for writing, recording, arranging and mixing music. It runs on your own computer, and it's written in C++17 with its own audio engine, effects and interface. Dylan Makori in Kenya makes it, with help from contributors.

### Is it free?

**Yes.** The whole app is free, and so are its own plugins and anything that runs on your computer, including Muse's help when it runs there. There is no export limit, time limit or watermark.

Supporter is an optional paid tier that isn't on sale yet. It pays only for things that cost money each time they're used, such as hosting shared projects. The [pricing page](https://www.aestra.studio/pricing) has the details.

### Can I sell the music I make with it?

Yes, and you own all of it. That covers releases, client work and everything else you make with Aestra.

### Which computers does it run on?

64-bit Windows 10 or 11, and 64-bit Linux. There is no version for Mac yet.

### Does it open my plugins?

It opens **VST3** and **CLAP** plugins on Windows and Linux. They run outside the app, so a plugin that crashes doesn't take your song with it. It doesn't open VST2 or Audio Unit plugins.

### What can I bring in and take out?

- **In:** WAV, AIFF, FLAC, MP3, OGG and Opus audio, and [MIDI files](../getting-started/midi-files.md)
- **Out:** WAV, separate files for each track, and MIDI files. FLAC and MP3 are there when your computer has the libraries for them.

### Does it need the internet?

Not for making music. The [privacy page](https://www.aestra.studio/privacy) explains what Aestra connects to, and when.

### Which audio drivers can I use?

| System | Drivers |
| --- | --- |
| Windows | WASAPI (exclusive or shared), and ASIO if your interface has an ASIO driver. ASIO support is still new, so some interfaces may not work with it yet. |
| Linux | PulseAudio (PipeWire answers as PulseAudio on most systems) and ALSA |

JACK is off unless you turn it on when you build Aestra (`-DRTAUDIO_API_JACK=ON`), and it isn't supported yet.

## When something is wrong

### The sound crackles or cuts out

Open **Settings > Audio** and choose a bigger **Buffer**, such as 512 or 1024. If it still happens, close other apps that use a lot of the processor, and press `F12` to see how hard Aestra is working.

### There is no sound

In **Settings > Audio**, check the **Output** and press **Test sound**. If you hear nothing, try another **Driver**. On Windows, an app that holds the sound device in exclusive mode can keep others out.

### My notes sound late

Choose a smaller **Buffer**. On Windows, WASAPI exclusive or your interface's ASIO driver has less delay than WASAPI shared.

### Aestra crashed

Open it again. It offers the recovery copy of your project, and asks whether you want to send a report.

### It won't open, or the window is empty

Aestra draws with OpenGL 3.3. Update your graphics driver first.

### Something else

See [how to report a bug](../developer/bug-reports.md), ask on [Discord](https://discord.gg/WW4JSNex4u), or write to support@aestra.studio.

## Building and contributing

### How do I build it?

Follow the [building guide](../getting-started/building.md). It lists the packages and commands for Linux and Windows, and the common errors.

### What does `Aestra_CORE_MODE` do?

Nothing at the moment. The build sets it, but no code reads it, so turning it on or off gives you the same Aestra. It is left from when Aestra was split between a public and a private repository.

### How can I help?

Report bugs, suggest features, test builds, fix the docs or send code. [CONTRIBUTING.md](https://github.com/currentsuspect/Aestra/blob/main/CONTRIBUTING.md) says how, and the [coding style guide](../developer/coding-style.md) covers the code.

### Do I have to sign anything to contribute?

No separate form. Sending a pull request means you accept [section 5 of the license](https://github.com/currentsuspect/Aestra/blob/main/LICENSE). You keep the copyright in what you wrote, and you give Aestra Studios a permanent licence to use it, including in versions under other terms.

### How do the threads fit together?

One thread runs the interface and another makes the sound. The sound thread never waits for a lock, a file or memory. Plugins run in a separate process. See the [threading model](THREADING_MODEL.md).

## License

### Is Aestra open source?

No. The code is public to read, under the Aestra Studios Source-Available License (ASSAL) v1.2. [LICENSE](https://github.com/currentsuspect/Aestra/blob/main/LICENSE) is the agreement, and these answers only point to parts of it.

### Can I change the code?

Yes, in your own copy, for personal or educational use. You can't share changed versions publicly or use them commercially without written permission.

### Can I fork it?

Yes, to prepare a contribution. You can't publish a fork as its own version.

### Can I use the code in my own project?

Not without written permission from Aestra Studios.

---

See also the [glossary](glossary.md) and the [license reference](../about/license-reference.md).

# Welcome to Aestra

<div class="hero-section" markdown="1">

# 🧭 Aestra

A free DAW for Windows and Linux, built to run well on modest computers. It's in **beta** (0.9): [download it](https://www.aestra.studio/download).

These pages are about building Aestra, how it works inside, and working on it. For guides to making music with it, see [aestra.studio/docs](https://www.aestra.studio/docs).

<div class="cta-buttons" markdown="1">
[Get Started](getting-started/index.md){ .cta-button }
[View on GitHub](https://github.com/currentsuspect/Aestra){ .cta-button .secondary }
</div>

</div>

## What's in Aestra

<table class="module-status-table">
  <thead>
    <tr>
      <th>Part</th>
      <th>What it does today</th>
    </tr>
  </thead>
  <tbody>
    <tr>
      <td><strong>Timeline</strong></td>
      <td>Audio, pattern and automation clips on tracks, with markers, crossfades, comping and Bounce in Place</td>
    </tr>
    <tr>
      <td><strong>Arsenal</strong></td>
      <td>Your sounds and patterns: a step sequencer with swing, chance and ratchets</td>
    </tr>
    <tr>
      <td><strong>Piano roll</strong></td>
      <td>Names your chords, follows the key, and offers Muse's ideas for the next bar</td>
    </tr>
    <tr>
      <td><strong>Mixer and routing</strong></td>
      <td>Inserts, sends, loudness and true peak on the master, and a graph of where sound goes</td>
    </tr>
    <tr>
      <td><strong>Audition and Versions</strong></td>
      <td>Compare a mix with a reference, and go back to any saved state or step of a song</td>
    </tr>
    <tr>
      <td><strong>Recording</strong></td>
      <td>Audio with loop record and takes; MIDI keyboards and typed notes play live</td>
    </tr>
    <tr>
      <td><strong>Aestra's own plugins</strong></td>
      <td>The Rumble 808, a sampler and twelve effects, each with presets. All free</td>
    </tr>
    <tr>
      <td><strong>Other plugins</strong></td>
      <td>VST3 and CLAP, each in a separate process, so a crash doesn't take your song with it</td>
    </tr>
    <tr>
      <td><strong>Files</strong></td>
      <td>Exports WAV with an optional loudness target, FLAC and MP3 where the computer has those libraries, and stems as one file per track. Reads and writes MIDI files</td>
    </tr>
    <tr>
      <td><strong>Muse</strong></td>
      <td>Ideas in the piano roll, and a command line for scripts and AI agents to work on a running project</td>
    </tr>
  </tbody>
</table>

For what each release added, see the [changelog](https://www.aestra.studio/changelog). For what's next, see the [roadmap](https://www.aestra.studio/roadmap).

## Build it from source

On Linux, after installing [the packages it needs](getting-started/building.md#2-install-what-it-needs):

```bash
git clone https://github.com/currentsuspect/Aestra.git
cd Aestra
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target Aestra AestraPluginHost --parallel
./build/bin/Aestra
```

The [building guide](getting-started/building.md) has the Windows steps, VST3 support and the tests.

## Why Aestra exists

Making music should not mean fighting your tools first. Aestra exists to care for the people who make music, and the music they make, especially people working on modest computers and modest budgets. The [philosophy](https://github.com/currentsuspect/Aestra/blob/main/philosophy.md) says what it promises and what it won't do.

## 📚 Documentation Navigation

<div class="feature-grid" markdown="1">

<div class="feature-card" markdown="1">
### 🚀 Getting Started
New to Aestra? Start here for setup guides, build instructions, and quickstart tutorials.

[Explore →](getting-started/index.md)
</div>

<div class="feature-card" markdown="1">
### 🏗️ Architecture
Deep dive into Aestra's modular design, audio pipeline, and rendering system.

[Learn More →](architecture/overview.md)
</div>

<div class="feature-card" markdown="1">
### 👨‍💻 Developer Guide
Contributing to Aestra? Find coding standards, debugging tips, and best practices here.

[Start Contributing →](developer/contributing.md)
</div>

<div class="feature-card" markdown="1">
### 📖 Technical Reference
FAQ, glossary, and how the harder parts work.

[Browse Docs →](technical/faq.md)
</div>

<div class="feature-card" markdown="1">
### 🔌 API Reference
Where the public headers are, and how to generate the reference.

[View API →](api/index.md)
</div>

<div class="feature-card" markdown="1">
### 🧪 Testing & Verification
How the tests are organised, how to run the one you need, and what CI checks.

[See Testing & CI →](technical/testing_ci.md)
</div>

<div class="feature-card" markdown="1">
### 🤝 Community
Code of conduct, support channels, and security policy.

[Join Community →](community/code-of-conduct.md)
</div>

</div>

## 🌍 Join the Community

<div class="community-section" markdown="1">

## Help Shape Aestra's Future

Aestra is built by musicians, for musicians. Your feedback, contributions, and support make this project possible.

<div class="community-buttons" markdown="1">
[Report Bugs](https://github.com/currentsuspect/Aestra/issues){ .community-button }
[Join Discussions](https://github.com/currentsuspect/Aestra/discussions){ .community-button }
[Join Discord](https://discord.gg/WW4JSNex4u){ .community-button }
</div>

</div>

## 📜 License

Aestra is licensed under the **Aestra Studios Source-Available License (ASSAL) v1.2**.

The source code is publicly visible for transparency and education, but is **NOT open-source**. All rights reserved by Dylan Makori / Aestra Studios.

[Learn More About Licensing →](about/licensing.md)

---

<div style="text-align: center; margin-top: 3rem; padding: 2rem; background: var(--md-code-bg-color); border-radius: 1rem;">

**Built by musicians, for musicians. Crafted with intention.** 🎵

*Copyright © 2027 Dylan Makori / Aestra Studios. All rights reserved.*

</div>

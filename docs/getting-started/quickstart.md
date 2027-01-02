# Quickstart

Your first session in Aestra: get sound, make a beat, put it in a song and save it. [Download the beta](https://www.aestra.studio/download) if you haven't yet, or [build it yourself](building.md).

## 1. Open it

The first time, Muse, the helper inside Aestra, asks two questions and sets up the project for what you want to make. You can skip them.

Three places do most of the work, and the tabs at the top switch between them:

- **Arsenal:** your sounds and the patterns you make with them
- **Timeline:** the song, where patterns and recordings sit as clips on tracks
- **Audition:** for listening, next to a reference if you have one

The mixer, the piano roll and the sound browser open and close on top of these.

## 2. Check the sound

1. Open **File > Settings...** and go to **Audio**.
2. Choose your speakers or headphones next to **Output**, and a microphone or interface next to **Input** if you'll record.
3. Press **Save changes**, then **Test sound**.

If the sound crackles, choose a bigger **Buffer**. If notes arrive late when you play, choose a smaller one. The time beside it is the delay it adds.

## 3. Make a beat

1. Press **Arsenal**.
2. Find a sound in the browser on the left, in **Sounds**. To add a folder of your own, press the small place button under the search box and choose **+ Add a folder...**
3. Drag a sound onto a row, or onto the empty space below for a new one.
4. Click steps to switch them on, and press `Space` to hear the pattern loop.

Aestra reads WAV, AIFF, FLAC, MP3, OGG and Opus files. `F7` opens the piano roll when you want melodies and chords instead of steps.

## 4. Put it in a song

1. Press **Place in timeline**.
2. Press **Timeline**. Your pattern is there as a clip.
3. Click the clip and press `Ctrl+D` to repeat it.

Clips of the same pattern change together: edit it once and every copy follows. To change one alone, right-click it with the Select tool and choose **Make unique**.

## 5. Save

Press `Ctrl+S`. Projects are `.aes` files, and go in the **Aestra** folder in your Documents unless you choose another place in **Settings > General**.

Aestra also keeps a recovery copy while you work, every 30 seconds unless you change that, and offers it back after a crash. It never overwrites your saved file. `Ctrl+H` opens **Versions**, where you can go back to an earlier save or step.

## Shortcuts

| Key | What it does |
| --- | --- |
| `Space` | Play and stop |
| `R` * | Get ready to record |
| `Ctrl+S` | Save |
| `Ctrl+Z` / `Ctrl+Y` | Undo / redo |
| `Ctrl+H` | Versions |
| `F3` | Mixer |
| `F4` | Sound browser |
| `F6` | Arsenal |
| `F7` | Piano roll |
| `F12` | Performance numbers |
| `Caps Lock` | Computer keys play notes, on or off |

On the Timeline:

| Key | What it does |
| --- | --- |
| `1` `2` `3` `4` | Select, Draw, Split, Mute |
| `5` `6` `7` `8` | Stretch, Brush, Slip, Erase |
| `Ctrl+D` | Repeat the selected clip |
| `Enter` | Open the selected clip |
| `M` * | Add a marker |
| `Ctrl`+wheel, `Shift`+wheel, `Alt`+wheel | Zoom, move sideways, track height |

\* While computer keys play notes, letters are notes. Press `Caps Lock` to use them as shortcuts.

## Make it look how you like

**Settings > Look** has five themes, each in dark, light and high contrast.

## When something is wrong

- **No sound:** go back to [step 2](#2-check-the-sound) and press **Test sound**. If that plays but your song doesn't, look for a track or row with **M** lit, or another with **S** lit.
- **It breaks up when the song gets big:** choose a bigger **Buffer** in **Settings > Audio**.
- **The window won't open:** Aestra draws with OpenGL 3.3. Update your graphics driver.
- **Something else:** see [how to report a bug](../developer/bug-reports.md), or ask on [Discord](https://discord.gg/WW4JSNex4u).

## Next

- [MIDI files](midi-files.md): bring patterns in from other apps, and take them out
- [Guides on the website](https://www.aestra.studio/docs)
- [FAQ](../technical/faq.md)

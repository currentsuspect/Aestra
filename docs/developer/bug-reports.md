# Reporting a bug

A good report says what you did, what you expected and what happened instead. The rest of this page helps you find the details that make it quick to fix.

- **Aestra closed or froze:** [open a crash report](https://github.com/currentsuspect/Aestra/issues/new?template=crash_report.md).
- **Something else is wrong:** [open a bug report](https://github.com/currentsuspect/Aestra/issues/new?template=bug_report.md).
- **You'd rather not use GitHub:** the [Recovery Center](https://www.aestra.studio/recovery) walks you through a report, and also helps with a project that won't open. You can post in [Discord](https://discord.gg/WW4JSNex4u) too.
- **It's a security problem:** don't open an issue. Follow the [security policy](../community/security.md).

## Before you report

1. Check that you have the newest version: **Settings > Updates**, or the [download page](https://www.aestra.studio/download).
2. [Search the issues](https://github.com/currentsuspect/Aestra/issues?q=is%3Aissue) for the same problem. If it's there, add what you saw.
3. See if you can make it happen again, in a new project if possible.

## What to include

**The steps.** Number them, starting from an open project, and say which one goes wrong:

```text
1. Open a new project and drag a 48 kHz WAV onto the Timeline.
2. Press Space.
3. The sound stops after 3 seconds. The file is 10 seconds long.
```

"I played a file and it stopped" is hard to fix. The same report with the kind of file and its length usually isn't.

**Your version and computer.** In Aestra, choose **Help > Copy details for a bug report** and paste. It has your Aestra version, system, graphics and sound settings. It names no device and no project.

**The log.** Aestra writes one file each time it runs, named after the time it started, such as `aestra-20270101-142530.log`. It keeps the last 20. Attach the one from the run that went wrong:

| System | Folder |
| --- | --- |
| Windows | `%LOCALAPPDATA%\Aestra\logs\` |
| Linux | `$XDG_STATE_HOME/aestra/`, or `~/.local/state/aestra/` when that isn't set |
| macOS | `~/Library/Logs/Aestra/` |

A log can hold the names of your files and folders. Read it before you post it in public.

**It depends on the problem:**

- **It looks wrong:** a screenshot of the whole window.
- **It sounds wrong:** a short recording, and the sound file if you can share it.
- **It's slow:** press `F12` and take a screenshot with the numbers showing.
- **A plugin is involved:** its name and version, and whether it's VST3 or CLAP.
- **A project is involved:** the `.aes` file, if you can share it.

## After a crash

The next time you open Aestra it asks whether to send a report. **See what is in it** shows the report first, and nothing goes unless you press **Send report**. It also offers the recovery copy of your project, if there is one.

An issue still helps, because only you know what you were doing at the time.

## If you build Aestra yourself

Add the commit (`git rev-parse HEAD`), the build type and your compiler. For a crash, run a `Debug` or `RelWithDebInfo` build in your debugger and add the stack trace.

The [debugging guide](debugging.md) helps you work out which part of Aestra is responsible.

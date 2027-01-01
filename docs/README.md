# Aestra's documentation

These are the docs for people who build and work on Aestra. They're published as a site from `main`, and [index.md](index.md) is its front page.

If you only want to make music, the guides on [aestra.studio/docs](https://www.aestra.studio/docs) are a better start.

## Start here

- [Building Aestra](getting-started/building.md) and [checking your build](getting-started/validate-core-build.md)
- [Quickstart](getting-started/quickstart.md) and [MIDI files](getting-started/midi-files.md)
- [Contributing](developer/contributing.md) and [coding style](developer/coding-style.md)
- [FAQ](technical/faq.md) and [glossary](technical/glossary.md)

## Working on the code

- [Engineering health](technical/engineering-health.md): what a change must not break
- [Testing](technical/testing_ci.md) and [CI workflows](technical/ci_workflows.md)
- [Threading model](technical/THREADING_MODEL.md)
- [Audio engine ownership](technical/audio/AUDIO_ENGINE_OWNERSHIP.md), [pan law](technical/audio/PAN_LAW_POLICY.md) and [decode failures](technical/audio/DECODE_FAILURE_POLICY.md)
- [Debugging](developer/debugging.md) and [reporting a bug](developer/bug-reports.md)

## Older notes

Some pages are kept as a record of an earlier plan and don't describe Aestra today. The [roadmap](technical/roadmap.md), the [v1 beta task list](technical/v1_beta_task_list.md) and the [Rumble MVP plan](technical/RUMBLE_MVP_PLAN.md) are three of them. For what exists now, read the code, the tests and the [changelog](../CHANGELOG.md).

## Writing docs

- Check every command, path, key and button name against the code before you write it down.
- Say a thing in one place, and link to it from the others.
- Run `scripts/docs-check.sh` before you open a pull request.
- The [documentation style guide](developer/style-guide.md) has the rest, and [TEMPLATE/](TEMPLATE/) has starting points.

## License

Aestra is source-available, not open source. [LICENSE](../LICENSE) is the agreement, and the [license reference](about/license-reference.md) explains how it fits the app.

# Contributing to Aestra

This is the current contributor workflow for the public repository.

## Before You Start

- Read [Building Aestra](../getting-started/building.md)
- See what's planned on the [roadmap](https://www.aestra.studio/roadmap) and in the [issues](https://github.com/currentsuspect/Aestra/issues)
- Read how tests are run in [Testing and CI](../technical/testing_ci.md)

## Repository Workflow

- Default integration branch: `develop`
- Stable branch: `main`
- Feature work should usually branch from `develop`

Example:

```bash
git checkout develop
git pull upstream develop
git checkout -b docs/update-build-guidance
```

## Local Setup

```bash
git clone https://github.com/YOUR_USERNAME/Aestra.git
cd Aestra
git remote add upstream https://github.com/currentsuspect/Aestra.git
python3 scripts/install_hooks.py          # Windows: pwsh -File scripts/install-hooks.ps1
```

Then follow [Building Aestra](../getting-started/building.md) from step 2. It has the packages and commands for Linux and Windows, and the difference between an app build and a headless one.

## Pull Request Expectations

- Keep each PR focused on one change area
- Update docs when behavior, build steps, or contributor workflow changes
- Add or update tests when behavior changes
- Use the [pull request template](https://github.com/currentsuspect/Aestra/blob/develop/.github/pull_request_template.md). If you're not on the core team, leave its decision citation as it is: a maintainer fills that in
- Add a short note under `Unreleased` in [CHANGELOG.md](https://github.com/currentsuspect/Aestra/blob/main/CHANGELOG.md) for notable changes

## Documentation Maintenance Rules

- Prefer canonical docs in `docs/` over historical notes in `meta/`
- Check relative links after editing Markdown
- Run [scripts/docs-check.sh](https://github.com/currentsuspect/Aestra/blob/main/scripts/docs-check.sh) when you change docs structure or links
- Keep build instructions aligned with the root [CMakeLists.txt](https://github.com/currentsuspect/Aestra/blob/main/CMakeLists.txt)

If you touch public headers or API docs, regenerate documentation with:

```bash
doxygen Doxyfile
```

## Commit and Branch Naming

Use concise, reviewable commits. Conventional prefixes are preferred:

- `feat:`
- `fix:`
- `docs:`
- `refactor:`
- `test:`
- `chore:`

Branch examples:

- `feature/arsenal-pattern-routing`
- `fix/project-roundtrip-regression`
- `docs/build-and-contributing-refresh`

## Security and Licensing

- Security issues should be reported privately per [SECURITY.md](https://github.com/currentsuspect/Aestra/blob/main/SECURITY.md)
- Contributions are accepted under the repository's ASSAL v1.2 terms in [LICENSING.md](https://github.com/currentsuspect/Aestra/blob/main/LICENSING.md)

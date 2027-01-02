# CI workflows map

Every GitHub Actions workflow in `.github/workflows/`, what starts it and what it is for.

## Build and test

### `ci.yml`: CI

Runs on every push and pull request to `main` and `develop`, and by hand. Each lane first looks at what changed and skips itself when the change can't affect it, such as a docs-only pull request. When it isn't sure, it runs.

| Lane | What it checks |
| --- | --- |
| Linux (GCC) | Headless build, the whole test suite, then the security tests again by label |
| Linux (UI/App compile) | The full app builds, and the interface tests pass |
| Plugin hosting (VST3 + CLAP compile) | The Linux plugin host builds, and its tests pass |
| Windows (MSVC) | Same as Linux (GCC), on Windows |
| Plugin hosting (Windows) | Same as the Linux plugin lane, on Windows. Not on pull requests: it runs after the merge, and by hand |
| CI classifier self-test | The "what changed" logic still picks the right lanes |
| Test contract coverage | Every registered test has one contract label (see [Testing](testing_ci.md)) |
| ThreadSanitizer (TSan) | No data races |
| Formatting, Static Analysis, ASan/UBSan, LSan | Advisory: they report and don't fail the run |

### `nightly.yml`: Nightly Build

Every night at 23:00 UTC: a headless build with ASan and UBSan, and the macOS build and tests. It opens an issue when something fails. This is the only place macOS is built.

### `rt-effects.yml`: RT Effects

Every pull request. Clang checks that code marked as running on the audio thread never allocates, locks or blocks.

### `windows-real-plugins.yml`: Real plugins on Windows

Nightly, and on pull requests that change its test. Loads freely released Windows plugins and tries to break them.

### `worker-ci.yml`: Worker CI (license-signing)

Installs, tests and packages the license-signing worker in `workers/`, and tests the update and crash report worker in `tools/update/worker/`.

### `public-ci.yml`: Public Main Guard

Pushes to `main`. Refuses private folders and certificates in the public tree, then builds core mode on Windows.

### `aestra-reverb-simd-lab.yml` and `dsp-benchmark.yml`

Measure the speed of the reverb and of resampling when their code changes.

## Repository rules

| Workflow | What it checks |
| --- | --- |
| `decision-citation.yml` | The pull request cites the decision it serves (see the pull request template) |
| `script-layer.yml` | CI and hooks use the Python scripts, and `.ps1` files only wrap them |
| `gitleaks-pr.yml`, `gitleaks.yml` | No secrets in a pull request, or on `main` and `develop` |

## Documentation

| Workflow | What it does |
| --- | --- |
| `docs-check.yml` | Runs `scripts/docs-check.sh` on pull requests: Doxygen, links and spelling |
| `deploy-docs.yml` | Builds this site with MkDocs, and publishes it from `main` |
| `api-docs.yml` | Builds the Doxygen API reference when C++ files change. From `main` it also puts the HTML on the `gh-pages` branch, which the site doesn't use: `deploy-docs.yml` publishes that |

## Releases

### `beta-installer.yml`: Beta Installer
- Triggers: pull requests that touch `installer/**`, the in-app update or the workflow, pushes to `release/**`, manual (`workflow_dispatch`, optional `version`, `publish`: `no`, `test` or `stable`)
- Purpose: the Windows installer (`Aestra-<version>-windows-x64-setup.exe`, from `installer/installer.iss`) and the Linux download (`Aestra-<version>-linux-x64.AppImage`, built from the same app folder with a hash-pinned appimagetool 1.9.1 and type2-runtime 20251108; 256 px icon and `.aes` MIME type included), plus the Linux package (`Aestra-<version>-linux-x64.tar.gz` with `installer/linux/install.sh`; the update feed uses it) and the Windows zip, as workflow artifacts kept 14 days
- Notes:
  - publishes nothing unless run by hand with `publish: stable` from `develop`, `main` or `release/**`; then, after every smoke test passes, the `publish` job puts the zip and tar.gz on update.aestra.studio's public stable channel (`tools/update/publish.sh`, signed feed) and the setup.exe and AppImage behind `update.aestra.studio/download/<windows|linux>` (`tools/update/publish_installer.sh`), then checks both links answer. Needs the `AESTRA_UPDATE_SIGNING_KEY` and `AESTRA_UPDATE_UPLOAD_KEY` secrets
  - `publish: test` (same branches) posts a test build in Discord's #test-builds: `tools/update/test_build.py` writes the post from the `fixed` and `try` boxes, the two installers get their own links on update.aestra.studio, and the website's buttons and the update feed do not change. The version must be newer than the public one and not a release's number (after `0.9.0-beta.2`: `0.9.0-beta.2.1`), or Aestra would offer testers the older build as an update. Needs `DISCORD_TEST_BUILDS_WEBHOOK` and `AESTRA_UPDATE_UPLOAD_KEY`
  - each platform installs, checks and uninstalls its own output on a clean runner (Windows also starts the installed app)
  - the `linux-appimage-check` job downloads the artifact on a fresh ubuntu-22.04 runner, runs `--appimage-extract` and checks the contents and that every library resolves, then starts the AppImage (`APPIMAGE_EXTRACT_AND_RUN=1`, no FUSE on runners) under `xvfb-run` on software OpenGL for 25 s; it must still be running and its log must show the window came up (Linux has no "OpenGL core context created" line, that one is Windows-only)
  - the Windows setup uses Inno Setup's dark wizard (6.6.0 or later; the job upgrades the runner's copy when it is older) with Aestra's banner and corner pictures from `installer/wizard/`, drawn by `installer/wizard/make_images.py` from the logo and Archivo
  - the AppImage is read-only, so testers update by downloading the next one; the tar.gz stays the in-app update package
  - tester walkthrough: `windows-walkthrough` and `linux-walkthrough` download the finished files on fresh runners and do what a tester does, with a screenshot at every stage (artifacts `Aestra-<version>-windows-walkthrough` and `-linux-walkthrough`, listed in the job summary). Windows runs the setup with no switches and clicks through the wizard (license, Install, Finish with "Launch Aestra") by sending clicks straight to its buttons, since UI Automation cannot see the themed wizard's controls, watches the app open for 30 s, closes its window, then runs the uninstaller and answers its prompts. Mesa llvmpipe is copied into the installed folder before Finish because runners have no GPU. Linux, on a fresh ubuntu-22.04 runner, runs the AppImage (unpacked, no FUSE on runners) and the tar.gz (install.sh, the app-menu entry checked with `desktop-file-validate` and started from its `Exec`, then uninstalled)
  - the `windows-update` job installs the setup, swaps in the same program built to call itself `0.0.1` and to trust a key made for that run, and serves the real package to it as `update.aestra.studio` on the runner itself. `tools/ci/windows_update_check.py` then starts Aestra from the Start menu, presses Check now, Download and install, and Restart and update with a real mouse, and checks that the new version opens, that files a producer kept in the program folder are still there, and that the next start clears the old version (artifact `windows-update-check`). Nothing is published unless it passes
  - installs per user (Windows `%LOCALAPPDATA%\Programs\Aestra`, Linux `~/.local/share/aestra-app/Aestra`), because the in-app updater swaps the app folder and needs to write beside it
  - signing is optional, never runs for pull requests, and is skipped when `CODESIGN_PFX_BASE64` / `CODESIGN_PFX_PASSWORD` are absent


### `private-release.yml`: Private Release

By hand only. Packages a build that needs the private folders. Signing is skipped when its secrets are missing.

### `release-changelog-reminder.yml`: Release changelog reminder

Opens an issue for each `v*` tag, with a draft of the website's changelog entry.

## Housekeeping

`artifact-retention.yml` deletes old build artifacts every day. `cache-janitor.yml` keeps the compiler cache under its budget, and clears a pull request's caches when it closes.

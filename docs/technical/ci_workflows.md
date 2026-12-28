# CI Workflows Map

This is the canonical map of GitHub Actions workflows for Aestra.

## Core Pipelines

### 1) `ci.yml` — **Aestra Build & Test**
- Triggers: push + PR on `main`/`develop`
- Purpose: primary engineering signal
- Lanes:
  - Linux build + stable CTest suite (**blocking**)
  - Windows build (**blocking**)
  - macOS build preview (**non-blocking**, currently `continue-on-error`)
  - formatting + clang-tidy lanes (**advisory**, not blocking)

### 2) `public-ci.yml` — **Public CI (Aestra Core)**
- Triggers: push to `main`
- Purpose: guardrail for public distribution hygiene
- Key checks:
  - rejects private folders in public tree
  - builds core mode on Windows

## Documentation Pipelines

### 3) `deploy-docs.yml` — **Deploy Documentation**
- Triggers: docs/mkdocs changes on push + PR
- Purpose: build MkDocs and deploy docs/pages on push

### 4) `api-docs.yml` — **Generate API Documentation**
- Triggers: source/header changes + Doxyfile updates
- Purpose: Doxygen generation + quality report + artifacts

### 5) `docs-check.yml` — **Documentation Check**
- Triggers: PR docs/source changes
- Purpose: link/docs consistency checks via `scripts/docs-check.sh`

## Security Pipelines

### 6) `gitleaks-pr.yml` — **PR Secret Scan**
- Triggers: PR opened/synchronize/reopened
- Purpose: secret scanning in pull requests with report artifact

### 7) `gitleaks.yml` — **Gitleaks (mainline push scan)**
- Triggers: push to `main`/`develop`
- Purpose: baseline branch protection scan

## Release Pipeline

### 8) `private-release.yml` — **Private Release (Aestra Plus)**
- Triggers: manual (`workflow_dispatch`) only
- Purpose: private packaging/signing workflow for plus/internal distribution
- Notes:
  - requires private folders to exist
  - signing is optional and skipped when secrets are absent

### 9) `beta-installer.yml` — **Beta Installer**
- Triggers: pull requests that touch `installer/**` or the workflow, pushes to `release/**`, manual (`workflow_dispatch`, optional `version`, `publish`: `no`, `test` or `stable`)
- Purpose: the Windows installer (`Aestra-<version>-windows-x64-setup.exe`, from `installer/installer.iss`) the Linux download (`Aestra-<version>-linux-x64.AppImage`, built from the same app folder with a hash-pinned appimagetool 1.9.1 and type2-runtime 20251108; 256 px icon and `.aes` MIME type included), the Linux package (`Aestra-<version>-linux-x64.tar.gz` with `installer/linux/install.sh`; the update feed uses it), plus the Windows zip, as workflow artifacts kept 14 days
- Notes:
  - publishes nothing unless run by hand with `publish: stable` from `develop`, `main` or `release/**`; then, after every smoke test passes, the `publish` job puts the zip and tar.gz on update.aestra.studio's public stable channel (`tools/update/publish.sh`, signed feed) and the setup.exe and AppImage behind `update.aestra.studio/download/<windows|linux>` (`tools/update/publish_installer.sh`), then checks both links answer. Needs the `AESTRA_UPDATE_SIGNING_KEY` and `AESTRA_UPDATE_UPLOAD_KEY` secrets (the same ones `early-access.yml` uses)
  - `publish: test` (same branches) posts a test build in Discord's #test-builds: `tools/update/test_build.py` writes the post from the `fixed` and `try` boxes, the two installers get their own links on update.aestra.studio, and the website's buttons and the update feed do not change. The version must be newer than the public one and not a release's number (after `0.9.0-beta.2`: `0.9.0-beta.2.1`), or Aestra would offer testers the older build as an update. Needs `DISCORD_TEST_BUILDS_WEBHOOK` and `AESTRA_UPDATE_UPLOAD_KEY`
  - each platform installs, checks and uninstalls its own output on a clean runner (Windows also starts the installed app)
  - the `linux-appimage-check` job downloads the artifact on a fresh ubuntu-22.04 runner, runs `--appimage-extract` and checks the contents and that every library resolves, then starts the AppImage (`APPIMAGE_EXTRACT_AND_RUN=1`, no FUSE on runners) under `xvfb-run` on software OpenGL for 25 s; it must still be running and its log must show the window came up (Linux has no "OpenGL core context created" line, that one is Windows-only)
  - the Windows setup uses Inno Setup's dark wizard (6.6.0 or later; the job upgrades the runner's copy when it is older) with Aestra's banner and corner pictures from `installer/wizard/`, drawn by `installer/wizard/make_images.py` from the logo and Archivo
  - the AppImage is read-only, so testers update by downloading the next one; the tar.gz stays the in-app update package
  - tester walkthrough: `windows-walkthrough` and `linux-walkthrough` download the finished files on fresh runners and do what a tester does, with a screenshot at every stage (artifacts `Aestra-<version>-windows-walkthrough` and `-linux-walkthrough`, listed in the job summary). Windows runs the setup with no switches and clicks through the wizard (license, Install, Finish with "Launch Aestra") by sending clicks straight to its buttons, since UI Automation cannot see the themed wizard's controls, watches the app open for 30 s, closes its window, then runs the uninstaller and answers its prompts. Mesa llvmpipe is copied into the installed folder before Finish because runners have no GPU. Linux, on a fresh ubuntu-22.04 runner, runs the AppImage (unpacked, no FUSE on runners) and the tar.gz (install.sh, the app-menu entry checked with `desktop-file-validate` and started from its `Exec`, then uninstalled)
  - installs per user (Windows `%LOCALAPPDATA%\Programs\Aestra`, Linux `~/.local/share/aestra-app/Aestra`), because the in-app updater swaps the app folder and needs to write beside it
  - signing is optional, never runs for pull requests, and is skipped when `CODESIGN_PFX_BASE64` / `CODESIGN_PFX_PASSWORD` are absent

---

## CI Policy Summary

- **Required for engineering health:** `Aestra Build & Test` (Linux + Windows)
- **Best-effort preview:** macOS build lane
- **Release-specific/manual:** private release workflow
- **Docs and API pipelines:** separate from core build gate

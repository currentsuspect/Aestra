# Building Aestra

How to build Aestra from source on Linux and Windows. You only need this to work on the code: to make music, [download the beta](https://www.aestra.studio/download).

The commands follow the ones CI and the release build run (`.github/workflows/ci.yml` and `beta-installer.yml`). If this page and those files disagree, the workflows are right.

## 1. Get the code

```bash
git clone https://github.com/currentsuspect/Aestra.git
cd Aestra

# VST3 hosting needs Steinberg's SDK, which is a submodule with submodules of its own
git submodule update --init --depth 1 AestraAudio/External/vst3sdk
git -C AestraAudio/External/vst3sdk submodule update --init --depth 1 base pluginterfaces public.sdk
```

Without the second part Aestra still builds, but it can't load VST3 plugins. CLAP is included in the repository.

If you're going to send changes, install the Git hook that checks for secrets before each commit:

```bash
python3 scripts/install_hooks.py          # Windows: pwsh -File scripts/install-hooks.ps1
```

## 2. Install what it needs

Every platform needs Git, CMake 3.22 or newer, and a C++17 compiler.

### Linux

On Ubuntu or Debian:

```bash
sudo apt update
sudo apt install build-essential cmake pkg-config \
                 libasound2-dev libgl1-mesa-dev libx11-dev libsdl2-dev libfreetype-dev \
                 libsodium-dev libsecret-1-dev libcurl4-openssl-dev
```

| Package | What it's for |
| --- | --- |
| `libsodium-dev`, `libsecret-1-dev` | Required in every build, headless too. Configuring stops without them |
| `libasound2-dev` | Sound and MIDI input |
| `libsdl2-dev`, `libx11-dev`, `libgl1-mesa-dev`, `libfreetype-dev` | The window, the drawing and the text. A headless build doesn't need these |
| `libcurl4-openssl-dev` | Optional. Without it Aestra builds, but can't check for updates, and the `muse-agent` tool is skipped |

The Linux release is built on Ubuntu 22.04 with its own GCC.

### Windows

- Visual Studio 2022 with the **Desktop development with C++** workload
- [vcpkg](https://github.com/microsoft/vcpkg), for two libraries:

```powershell
git clone https://github.com/microsoft/vcpkg.git C:\vcpkg
C:\vcpkg\bootstrap-vcpkg.bat
C:\vcpkg\vcpkg.exe install libsodium:x64-windows freetype:x64-windows
```

`libsodium` is required in every build. `freetype` is for the desktop app.

### macOS

There is no Mac app yet. The engine and its tests build there without the interface (see [Headless build](#headless-build)), with `libsodium` and `pkg-config` from Homebrew.

## 3. Build the app

### Building on Linux

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target Aestra AestraPluginHost --parallel
./build/bin/Aestra
```

### Building on Windows

From a **Developer PowerShell for VS 2022**, so CMake finds the Microsoft compiler:

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release `
      -DCMAKE_TOOLCHAIN_FILE=C:\vcpkg\scripts\buildsystems\vcpkg.cmake `
      -DVCPKG_TARGET_TRIPLET=x64-windows
cmake --build build --target Aestra AestraPluginHost --parallel
.\build\bin\Aestra.exe
```

With the Visual Studio generator instead of Ninja, leave out `-G Ninja`, add `--config Release` to the build command, and look for the program in `build\bin\Release`.

### Check that it found everything

Configuring prints what it found. For a complete app, look for:

- `VST3 SDK: Found`
- `CLAP SDK: Found`
- `AestraLicense: libcurl found` (Linux)

`AestraPluginHost` is the separate program that runs plugins. Aestra needs it beside the app to load any VST3 or CLAP plugin.

## Headless build

The engine, the command-line tools and the tests, without the interface:

```bash
cmake -S . -B build-headless -DAESTRA_HEADLESS_ONLY=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build-headless --parallel
```

On Windows, add the same `-G Ninja` and vcpkg options as above.

A headless build proves nothing about the app itself: none of `AestraUI/` and very little of `Source/` is compiled. If you changed those, build the app.

## Run the tests

The app build above makes only the app. To build the tests too, leave out `--target`:

```bash
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

There are several hundred test programs, so on a small machine build one and run it by name:

```bash
cmake --build build --target CommandHistoryTest
ctest --test-dir build -R CommandHistoryTest --output-on-failure
```

See [Testing and CI](../technical/testing_ci.md) for the rest.

## Options

Set with `-D<name>=ON` or `OFF` when you configure. They stay set in that build folder until you change them.

| Option | What it does | Default |
| --- | --- | --- |
| `AESTRA_ENABLE_UI` | Build the desktop app | `ON` |
| `AESTRA_HEADLESS_ONLY` | No interface; turns `AESTRA_ENABLE_UI` off | `OFF` |
| `AESTRA_ENABLE_TESTS` | Build the tests | `ON` |
| `AESTRA_CI` | The settings CI uses: headless, with tests, without the ones that need a sound device | `OFF` |
| `AESTRA_ENABLE_IPO` | Link-time optimisation in Release builds. `OFF` links much faster | `ON` |
| `AESTRA_ALLOW_LICENSE_GATE_OFF` | Let a development build go without the license module | `OFF` |

You'll also see `-DAestra_CORE_MODE=ON` in CI and older instructions. It means "build without premium modules". The public repository forces it on, so passing it changes nothing.

For a debug build, use `-DCMAKE_BUILD_TYPE=Debug`; for an optimised one you can still step through, `RelWithDebInfo`.

## Troubleshooting

### `Package 'libsodium', required by 'virtual:world', not found`

Or the same message about `libsecret-1`. Install the packages in [step 2](#2-install-what-it-needs), delete the build folder and configure again.

### `AestraLicense requires libsodium on Windows`

CMake didn't get vcpkg. Check the `-DCMAKE_TOOLCHAIN_FILE` path, delete the build folder and configure again.

### `FreeType not found`

Install `libfreetype-dev` (Linux) or `freetype:x64-windows` (vcpkg), or use the bundled copy: `git submodule update --init --depth 1 AestraUI/External/freetype_local`.

### VST3 plugins don't show up in my build

Look for `VST3 SDK: Found` when you configure. If it isn't there, run both submodule commands in [step 1](#1-get-the-code): the first alone leaves folders that exist but are empty.

### There's no Aestra program after building

Check that the build folder wasn't configured with `AESTRA_HEADLESS_ONLY=ON` or `AESTRA_CI=ON`. Both turn the interface off, and both are remembered.

### `AESTRA_LICENSE_ENABLE_PREMIUM_LEASES requires ... AESTRA_LICENSE_PUBLIC_KEY_HEX`

Only for builds that turn that option on. They bake in the license verification public key, and need it in the environment **every time CMake configures**, including when it does so by itself after a `CMakeLists.txt` changes:

```bash
export AESTRA_LICENSE_PUBLIC_KEY_HEX=<64 hex chars>   # the public key, not the signing secret
```

Ordinary builds leave the option off and don't need it.

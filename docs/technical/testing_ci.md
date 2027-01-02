# Testing

How to run Aestra's tests, and which ones run by themselves. [CI workflows](ci_workflows.md) lists what GitHub runs.

## Run what CI runs

```bash
cmake -S . -B build-ci -DAESTRA_CI=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build-ci --parallel
ctest --test-dir build-ci --output-on-failure
```

`AESTRA_CI=ON` sets the same options as CI: no interface, no app, and only tests that need neither a sound card nor a particular computer. On Windows, add the vcpkg toolchain from the [building guide](../getting-started/building.md) and `-C Release` to `ctest`.

The interface tests need a build with `-DAESTRA_ENABLE_UI=ON -DAESTRA_ENABLE_TESTS=ON`.

## Run a few

```bash
# One test, or a family of them, by name
ctest --test-dir build-ci -R Rumble --output-on-failure

# Everything that protects one part of Aestra
ctest --test-dir build-ci -L '^contract:durability$' --output-on-failure

# List without running
ctest --test-dir build-ci -N
```

Every test has one **contract label**, which says what it protects:

| Label | Protects |
| --- | --- |
| `contract:application` | The app's own behavior |
| `contract:audio` | What you hear |
| `contract:core` | The foundation other modules stand on |
| `contract:durability` | Saving, loading, recovery and undo |
| `contract:ownership` | Who owns an engine, and when it goes away |
| `contract:plugins` | Aestra's plugins, and hosting other people's |
| `contract:realtime` | The audio thread never waits |
| `contract:security` | Files and updates that can't be trusted |

CI fails when a test has none, or more than one. Benchmarks on an approved list are the exception.

## Tests that are off by default

These are built but not registered with CTest, so a normal run skips them:

| Option | Turns on |
| --- | --- |
| `AESTRA_ENABLE_RUNTIME_TESTS=ON` | Tests that need a sound card, a long run, or the whole project behavior. Examples: `AestraAudioTest`, `AestraAudioSoakTest`, `ArsenalInstrumentAttachmentTest`. |
| `AESTRA_ENABLE_EXPERIMENTAL_TESTS=ON` | Tests that aren't reliable everywhere yet. Examples: `AestraWaveformLockTest`, `AestraAudioCallbackTest`, `AestraSampleRateConverterTest`. |

`AESTRA_CI=ON` forces both off, so leave it out here:

```bash
cmake -S . -B build-full -DAESTRA_ENABLE_TESTS=ON \
  -DAESTRA_ENABLE_RUNTIME_TESTS=ON \
  -DAESTRA_ENABLE_EXPERIMENTAL_TESTS=ON
cmake --build build-full --parallel
ctest --test-dir build-full --output-on-failure
```

CMake prints a line for each test it built but didn't register.

## Export matches playback

`OfflineRenderRegressionTest` renders the same project through the exporter and straight from the engine, and compares the two. There is no stored audio file to keep up to date.

```bash
ctest --test-dir build-ci -R OfflineRenderRegressionTest --output-on-failure
```

## When you add a test

1. Put it beside similar ones in `Tests/`, and register it with `add_test`.
2. Give it one contract label with `set_tests_properties(... LABELS ...)`.
3. Register it without an option unless it really needs a sound card or takes minutes. A test that CI doesn't run protects nobody.

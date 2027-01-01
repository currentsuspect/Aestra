# Coding Style Guide

How Aestra's C++17 code is written: names, formatting and the rules of the audio thread. Older files don't all follow it. Match the file you're in, and use this guide for new ones.

## Quick Reference

| Element | Convention | Example |
|---------|-----------|---------|
| Classes/Structs | PascalCase | `AudioEngine`, `TrackManager` |
| Functions/Methods | camelCase | `initialize()`, `setSampleRate()` |
| Member variables | `m_` and camelCase | `m_sampleRate`, `m_bufferSize` |
| Constants | `k` and PascalCase | `kMaxChannels`, `kDefaultSampleRate` |
| Enums | PascalCase values | `AudioState::Playing` |
| Namespaces | PascalCase | `Aestra`, `Aestra::Audio`, `AestraUI` |
| Files | PascalCase | `AudioEngine.h`, `TrackManager.cpp` |

## Formatting

The rules are in `.clang-format`. CI reports files that differ, without failing the run. Format only what you touch, so that a change stays easy to review:

```bash
# Format the lines you have staged
git clang-format

# Or a whole new file
clang-format -i Source/Core/MyNewFile.cpp
```

CI uses clang-format 18.

Key rules (from `.clang-format`):

- **Indentation**: 4 spaces (no tabs)
- **Line length**: 120 characters max
- **Braces**: Attach style (opening brace on same line)
- **Pointer alignment**: Left (`int* ptr`, not `int *ptr`)
- **Includes**: Sorted within each group (see below)

## Include Order

```cpp
// 1. Corresponding header
#include "AudioEngine.h"

// 2. Aestra project headers
#include "AestraLog.h"
#include "AudioDeviceManager.h"

// 3. Third-party libraries
#include "RtAudio.h"

// 4. Standard library
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
```

## Header Guards

Use `#pragma once`:

```cpp
#pragma once

#include <cstdint>

namespace Aestra {
namespace Audio {

class AudioEngine {
    // ...
};

} // namespace Audio
} // namespace Aestra
```

## Class Structure

Organize class members in this order:

```cpp
class AudioEngine {
public:
    // Types and enums
    enum class State { Stopped, Playing, Paused };

    // Constructors / destructor
    AudioEngine();
    ~AudioEngine();

    // Public interface
    bool initialize(const AudioConfig& config);
    void start();
    void stop();

protected:
    // Protected members

private:
    // Private methods
    void processAudio(float* buffer, int frames);

    // Private data members
    State m_state = State::Stopped;
    uint32_t m_sampleRate = 48000;
};
```

## Real-Time Audio Constraints

The audio thread has strict requirements:

- **No allocations** — No `new`, `malloc`, `std::vector::push_back`, or `std::string` operations
- **No locks** — No `std::mutex::lock()`, use lock-free structures instead
- **No system calls** — No file I/O, no `printf`, no network
- **No exceptions** — Use return codes or `std::optional`

Mark a function that runs on the audio thread with `AESTRA_RT_NONBLOCKING` (`AestraAudio/include/RealtimeThreadGuard.h`). CI then checks everything it calls with Clang (`scripts/ci/check-rt-effects.sh`).

```cpp
// Good: Lock-free, allocation-free audio callback
void AudioEngine::processAudio(float* buffer, int frames) {
    // Read commands from lock-free queue
    AudioCommand cmd;
    while (m_commandQueue.pop(cmd)) {
        handleCommand(cmd);  // Must also be RT-safe
    }

    // Process audio (no allocations, no locks)
    m_mixer.mix(buffer, frames);
}
```

## Error Handling

- Use `bool` for simple success/failure
- Use `std::optional` for nullable returns
- Use an error code or a small result struct for detailed errors (`std::expected` needs C++23)
- No exceptions in real-time paths

```cpp
std::optional<AudioDevice> getDefaultDevice();
bool initialize(const AudioConfig& config);
```

## Documentation

Use `/** */` Doxygen-style comments for public APIs:

```cpp
/**
 * @brief Initialize the audio engine with the given configuration.
 * @param config Audio configuration (sample rate, buffer size, etc.)
 * @return true on success, false if the audio device cannot be opened.
 *
 * Must be called before start(). If initialization fails, check
 * lastError() for details.
 */
bool initialize(const AudioConfig& config);
```

## Commit Messages

Follow conventional commits:

```
type(scope): subject

body (optional)

Closes #issue
```

Types: `feat`, `fix`, `docs`, `style`, `refactor`, `test`, `chore`

Examples:
```
feat(audio): add ASIO exclusive mode support
fix(ui): resolve click-through on dropdown menus
docs: update architecture overview for plugin system
```

## Git hooks

```bash
python3 scripts/install_hooks.py
```

On Windows, `pwsh -File scripts/install-hooks.ps1` does the same. The pre-commit hook looks for secrets and for private or build files that shouldn't be committed. It doesn't format your code.

## Resources

- `.clang-format` — Full formatting rules
- `.clang-tidy` — Static analysis configuration
- [Contributing Guide](contributing.md) — Development workflow
- [Architecture Overview](../architecture/overview.md) — System design

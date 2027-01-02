# AestraCore

The foundation every other module stands on. It depends on nothing but the standard library.

| Header | What it holds |
| --- | --- |
| `AestraConfig.h` | Platform, compiler, build type and SIMD detection |
| `AestraAssert.h` | Assertions that also write to the log |
| `AestraMath.h` | Vectors, matrices, and small helpers such as `lerp`, `clamp` and dB conversion |
| `AestraThreading.h` | `LockFreeRingBuffer` (one writer, one reader), `ThreadPool` and small atomics |
| `AestraAtomicSharedPtr.h`, `PointerRegistry.h` | Sharing objects between threads |
| `AestraFile.h`, `AestraJSON.h` | Files, and the JSON reader and writer that project files use |
| `AestraLog.h` | The log, with console and file output |
| `AestraMemory.h`, `JobScratch.h` | Allocators and temporary buffers |
| `AestraProfiler.h`, `AestraUnifiedProfiler.h` | Timing zones |
| `ChildProcess.h` | Running another program |
| `CPUDetection.h` | What the processor supports, checked while running |

## Example

```cpp
#include "AestraConfig.h"
#include "AestraFile.h"
#include "AestraJSON.h"
#include "AestraLog.h"
#include "AestraThreading.h"

using namespace Aestra;

#if AESTRA_PLATFORM_WINDOWS
// Windows-only code
#endif

LockFreeRingBuffer<float, 1024> meterValues; // safe to write from the audio thread

const std::string text = File::readAllText("settings.json");
const JSON settings = JSON::parse(text);

Log::info("Settings loaded");
AESTRA_LOG_STREAM_WARNING << "Buffer is " << 64 << " frames";
```

Logging, files, JSON and the allocators are not for the audio thread.

## Tests

They build with the rest of Aestra's tests (see [Testing](../docs/technical/testing_ci.md)):

```bash
ctest --test-dir build-ci -L '^contract:core$' --output-on-failure
```

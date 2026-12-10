# Handle Lifecycle Component

`include/soloud_handle_lifecycle.h` is a header-only, fixed-capacity handle lifecycle table for audio voice layers. It uses the same 32-bit handle shape as SoLoud's legacy voice handles:

- Bits `0..11`: `slot + 1`, so handle `0` and low-field `0` are invalid.
- Bits `12..31`: 20-bit generation.
- Each slot stores an atomic packed state/generation word.
- All payload access goes through `Access` or `visit()`, which hold the table mutex for the complete use.
- `release()` is linearizable and returns `true` only for the active incarnation; duplicate, stale-generation, malformed, and out-of-range handles return `false`.

The default capacity is `1024`, matching `VOICE_COUNT`. The compile-time capacity cannot grow; the encoding supports at most `4095` slots.

## Audio-layer integration

```cpp
#include "soloud_handle_lifecycle.h"

using VoiceHandleTable = SoLoud::HandleLifecycle::HandleLifecycleTable<VOICE_COUNT>;

static void releaseVoice(void* payload, SoLoud::HandleLifecycle::Handle handle, void* userData)
{
    delete static_cast<SoLoud::AudioSourceInstance*>(payload);
}

VoiceHandleTable voiceHandles(releaseVoice);

SoLoud::AudioSourceInstance* voice = createVoice();
SoLoud::HandleLifecycle::Handle handle = voiceHandles.acquire(voice);

if (auto access = voiceHandles.access(handle))
{
    auto* current = access.as<SoLoud::AudioSourceInstance>();
    current->setVolume(0.5f);
}

voiceHandles.release(handle);
```

Do not retain the raw payload pointer after the `Access` guard or `visit()` callback ends. A deferred callback should retain only the handle and call `isValid()`, `access()`, or `visit()`; released and reused incarnations are rejected by generation and slot state.

The release callback runs exactly once for a successful release, after the slot is marked releasing and detached but before the slot returns to the free list. If the callback owns the payload, it may delete it.

## Verification

Run the complete local check suite:

```sh
tests/handle_lifecycle/run_checks.sh
```

Or configure the standalone CMake project:

```sh
cmake -S tests/handle_lifecycle -B /tmp/soloud-handle-lifecycle-cmake
cmake --build /tmp/soloud-handle-lifecycle-cmake
ctest --test-dir /tmp/soloud-handle-lifecycle-cmake --output-on-failure
```

The benchmark compares `resolveSlot()` with the legacy decode `(handle & 0xfff) - 1` plus the high 20-bit play index check on the same shuffled 1024-handle workload. It fails if the median new/legacy ratio exceeds `1.05`.

The functional suite covers normal release, duplicate release, use after release, concurrent release of one handle, concurrent release/visit stress, concurrent acquire/release cycles, held `Access` exclusion, deferred post-release callbacks, fake handles, and out-of-range handles. The script also builds a small real `Soloud` core + null-backend smoke test for malformed handles, normal stop, and duplicate stop. The component suite is clean under ThreadSanitizer and AddressSanitizer + UndefinedBehaviorSanitizer.

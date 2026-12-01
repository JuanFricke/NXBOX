# Horizon platform layer (M2)

Edge's host layer is `src/xenia/base/*_posix.cc` / `*_win.cc`, selected by the
`xe_platform_sources()` suffix scheme. Horizon has no such files in the pinned
tree, so NXBOX supplies its own `_horizon` implementations in `platform/`,
outside the `external/xenia-edge` submodule. That keeps the pin clean: upstream
stays untouched, NXBOX code stays in NXBOX.

## Layout

```
platform/
  src/clock_horizon.cc    xe::Clock platform ticks/wall clock
  src/memory_horizon.cc   xe::memory heap allocation/protection
  probe/main.cpp          NRO that exercises the slice and writes a log
```

Build:

```
cmake -S . -B build/platform -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/horizon.cmake \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build/platform --target nxbox-platform-probe_nro
```

The Edge core itself is built separately by `tools/build-horizon.sh`; the two
builds meet when an NRO links `libnxbox-platform.a` plus the Edge archives.

## Slice 1: clock and memory

Implemented and probed:

| Function | Horizon behavior |
| --- | --- |
| `page_size` / `allocation_granularity` | `4096` |
| `AllocFixed(nullptr, ..., kReserveCommit, RW)` | `posix_memalign`-aligned heap block, zeroed |
| `AllocFixed(fixed_address, ...)` | **returns null** — fixed virtual reservations are unavailable from EL0 |
| `AllocFixed(..., kReserve-only, ...)` | **returns null** — no reserve-without-commit |
| `DeallocFixed(kRelease)` | `free` |
| `DeallocFixed(kDecommit)` | **false** |
| `Protect(RW)` | true, no-op |
| `Protect(anything else)` | **false** — no mprotect |
| `Clock::host_tick_frequency_platform` | `19,200,000` |
| `Clock::host_tick_count_platform` | `svcGetSystemTick()` |
| `Clock::QueryHostSystemTime` | newlib `time()` + 1601→1970 offset |
| `QueryHostUptimeMillis` / `QueryHostInterruptTime` | derived from the tick counter |

Deliberately not implemented yet: file mappings/views, `ReserveFileViewPages`,
aliasing, and executable page permissions. These depend on the guest-memory
strategy in #15 and on libnx `jitCreate` (#4).

### Probe result (Ryubing 1.4.0, emulator)

```
NXBOX platform probe
page_size=4096 allocation_granularity=4096
heap alloc -> 0x200001000
heap first=A5 last=A5
dealloc -> 1
fixed 0x10000000 -> 0x0 (expected null)
protect RW -> 1
protect RX -> 0 (expected 0)
ticks delta=300647 (~15 ms at 19.2 MHz)
```

`svcSleepThread(10 ms)` measures ~15 ms under Ryubing; the emulator's scheduling
is not a hardware number. On hardware the delta should track 10 ms closely.

This is **emulator-tested only**; no physical-Switch run yet.

## Findings

- **`posix_memalign` is declared but not provided** by the devkitA64 newlib
  build. Edge's `AlignedAlloc` template uses it, so `memory_horizon.cc` supplies
  a small `posix_memalign` shim over `memalign`. Without it, any Edge code using
  aligned allocation fails at link time.
- **Fixed-address allocation must fail, not lie.** Xenia's memory views assume
  chosen addresses (0xA0000000/0xC0000000/0xE0000000). Returning OS-chosen heap
  memory for those requests would silently corrupt the guest layout, so the
  implementation returns null and logs once. The guest-memory decision is #15.
- **Reserve-only cannot be represented.** There is no `PROT_NONE`-style
  reservation for EL0; committing is the only allocation primitive.
- **Permissions are binary.** Heap is RW; there is no mprotect. Executable code
  must come from libnx `jitCreate`, not from `Protect`.

## Next slices

1. `threading_horizon.cc` — libnx threads, events, mutexes, TLS; #9 owns the
   scheduling questions.
2. File mappings (`CreateFileMappingHandle`/`MapFileView`) once #15 decides
   between aliasing candidates and a software TLB. The honest slice-1 answer is
   "one view, no aliasing".
3. Link `libxenia-base.a` into an NRO with `libnxbox-platform.a` and resolve the
   remaining host-layer symbols; that produces the real missing-function list
   for the next slice.

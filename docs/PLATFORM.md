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

## Slice 2: linking xenia-base and the CPU

```
NXBOX_LINK_EDGE=ON cmake -S . -B build/platform -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/horizon.cmake
cmake --build build/platform --target nxbox-linktest_nro nxbox-cpu-scan
```

Additional pieces needed to satisfy the archives:

| Piece | Why |
| --- | --- |
| `nxbox-core` (`src/xenia/memory.cc`) | guest `Memory`/`BaseHeap`/`PhysicalHeap` live in the loose `xenia-core` files, not in `xenia-base`; also defines the MMIO cvars |
| `nxbox-xbyak` (`xbyak_aarch64_impl.cpp`) | the minimal third-party path had stubbed the assembler as INTERFACE; the a64 backend needs its object code |
| `debugging_horizon.cc` | `Break`/`DebugPrint` via `svcBreak`/`svcOutputDebugString` |
| `filesystem_horizon.cc` | `path_to_utf8`, `to_path`, `OpenFile` over newlib/devoptab |
| `threading_horizon.cc` (minimal) | `Sleep`, `NanoSleep`, `MaybeYield`, `current_thread_system_id`, `SyncMemory` |
| `libc_horizon.cc` | `sysconf` shim (`_SC_PAGESIZE`, `_SC_NPROCESSORS_ONLN`); devkitA64's newlib declares it but does not link it |

Results:

- `nxbox-linktest` links `libxenia-base.a` and runs under Ryubing:
  `page_size=4096`, `guest tick frequency=19200000`, guest ticks advance.
- `nxbox-cpu-scan` links the whole `xenia-cpu` + `xenia-cpu-backend-a64`
  archives (`--whole-archive`). Undefined symbols went **398 → 3 → 0**; the last
  three were `XexModule`, satisfied in the probe by
  `platform/linktest/xex_stub.cc`.
- The stub is explicitly **link-probe only**. The real loader is M5 (#11):
  `xex_module.cc` includes `emulator.h` and hits the GCC 16 anonymous-union
  issue in `kernel_state.h`, so it is excluded from the Horizon build.

## Slice 3: threading

`platform/src/threading_horizon.cc` implements the `xe::threading` surface the
kernel/GPU will need, on libnx primitives:

| API | Horizon implementation |
| --- | --- |
| `Thread::Create/GetCurrentThread/Exit` | libnx `threadCreate`/`threadStart`/`threadWaitForExit`/`threadClose`; handles are system IDs |
| priorities | `svcSetThreadPriority`, mapped into the hbloader 28–59 range |
| suspended start | `threadStart` deferred until `Resume()` |
| `Event` (manual/auto) | flags under the wait lock; auto-reset consumed by one wait |
| `Semaphore` | count with maximum; decrement on wait |
| `Mutant` | owner thread ID + recursion count; recursive acquire, owner-checked release |
| `Wait`/`NanoWait`/`SignalAndWait`/`WaitAny`/`WaitAll` | deadline-based waits; `WaitAll` consumes every handle, `WaitAny` only the winner |
| `Timer` | one worker thread per timer; one-shot/repeating, synchronization vs manual reset |
| TLS | `threadTlsAlloc/Get/Set/Free` |
| `Sleep`/`NanoSleep`/`MaybeYield`/`SyncMemory` | `svcSleepThread`, `dmb ish` |

Design: one process-wide `Mutex` + `CondVar` guards all wait state. That is
simple and correct; the POSIX code uses per-handle locks, so if guest
synchronization becomes a bottleneck this is the first thing to split.

Deviations documented in code:

- `Pulse()` on a manual-reset event is approximated as `Set()`.
- Abandoned-mutant detection (`kAbandoned`) is not implemented.
- `Fiber` is not implemented; only the kernel/exception paths need it.
- One host thread per timer; a shared timer queue is the next optimization.
- `set_name` stores the name but libnx has no current-thread rename API.

### Probe

`platform/threadtest` runs 35 checks: sleep timing, thread ID, TLS, manual/auto
events, semaphore counts, recursive mutant, thread create/join and
`GetCurrentThread`, WaitAny index, WaitAll timeout/consume, one-shot and
repeating timers. Under Ryubing **all 35 pass**; `Sleep(10 ms)` measures ~14 ms
because of emulator scheduling, not hardware.

## What is still missing

- **Full threading API.** Implemented for the API surface in slice 3, with the
  deviations listed above (Fiber, abandoned mutants, Pulse manual-reset,
  per-timer worker). Hardware timing/affinity work is #9.
- **File mappings / guest memory views.** `CreateFileMappingHandle`,
  `MapFileView`, `ReserveFileViewPages` are absent; the code cache and guest
  memory will need them (#4, #15).
- **Real XexModule** and the kernel/emulator chain (M5).
- **Executable permissions.** No `Protect(RX)`; JIT memory must come from
  libnx `jitCreate` (#4).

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

1. Full `threading_horizon.cc` — libnx threads, events, mutexes, TLS,
   `WaitMultiple`; #9 owns the scheduling questions.
2. File mappings (`CreateFileMappingHandle`/`MapFileView`) once #15 decides
   between aliasing candidates and a software TLB. The honest current answer is
   "one view, no aliasing".
3. The real `XexModule`/kernel chain (M5), including the GCC 16 union fix.
4. Link `libxenia-cpu.a` + `libxenia-cpu-backend-a64.a` into a runnable NRO that
   creates a Processor (the scan proves symbol resolution, not runtime).

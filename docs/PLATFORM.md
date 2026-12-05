# Horizon platform layer (M2)

Edge's host layer is `src/xenia/base/*_posix.cc` / `*_win.cc`, selected by the
`xe_platform_sources()` suffix scheme. Horizon has no such files in the pinned
tree, so NXBOX supplies its own `_horizon` implementations in `platform/`,
outside the `external/xenia-edge` submodule. That keeps the pin clean: upstream
stays untouched, NXBOX code stays in NXBOX.

## Layout

```
platform/
  src/a64_code_cache_horizon.cc  Edge A64CodeCache on libnx jitCreate
  src/a64_code_cache_horizon.h   NXBOX accessors used by the probe
  src/capstone_horizon.cc stub for debug disassembly
  src/clock_horizon.cc    xe::Clock platform ticks/wall clock
  src/debugging_horizon.cc xe::debugging + console/message-box stubs
  src/exception_handler_horizon.cc no-op fault registration
  src/fiber_horizon.cc    xe::threading::Fiber over a context switch
  src/fiber_switch_arm64.S AAPCS64 callee-saved context switch
  src/guest_memory_horizon.cc 4 KiB page table + physical/virtual pools
  src/memory_horizon.cc   xe::memory heap allocation/protection/views/JIT
  src/profiling_horizon.cc no-op profiler
  src/stack_walker_horizon.cc no-op stack walker
  probe/main.cpp          NRO that exercises the slice and writes a log
  codecachetest/main.cpp  NRO that places and patches code in the cache
  backendtest/main.cpp    NRO that constructs A64Backend and trampolines
  pagetabletest/main.cpp  NRO that measures the page-table access cost (#15)
  aliasprobe/main.cpp     NRO that tries the aliasing SVCs (#15)
  guestmemtest/main.cpp   NRO for the page-table/mirror prototype
  memorytest/main.cpp     NRO that runs xe::Memory on the page table
  ppctest/main.cpp        NRO that executes one translated PPC function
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

Deliberately not implemented: file mappings/views (`CreateFileMappingHandle`,
`MapFileView`, `ReserveFileViewPages`) return failure, and executable page
permissions are unavailable. Guest memory aliasing depends on the strategy in
#15; JIT memory comes from libnx `jitCreate` (#4) instead of `Protect`.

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
| `Fiber` | per-fiber heap stack + the AAPCS64 context switch in `fiber_switch_arm64.S`; `Create`, `CreateFromThread`, `SwitchTo`, `Restart`, `SetTerminated` |
| TLS | `threadTlsAlloc/Get/Set/Free` |
| `Sleep`/`NanoSleep`/`MaybeYield`/`SyncMemory` | `svcSleepThread`, `dmb ish` |

Design: one process-wide `Mutex` + `CondVar` guards all wait state. That is
simple and correct; the POSIX code uses per-handle locks, so if guest
synchronization becomes a bottleneck this is the first thing to split.

Fiber notes: the context switch saves/restores x19–x30 and d8–d15 and switches
SP. `x18` is platform-reserved and untouched; FPCR/FPSR are not saved, matching
the POSIX implementation. There is no guard page (Horizon has no `mprotect` or
fault handler), so `IsStackOverflowFault()` always returns false. An adopted
thread fiber captures its context on the first switch away; switching a fiber
across host threads is undefined, as in Boost.Context.

Deviations documented in code:

- `Pulse()` on a manual-reset event is approximated as `Set()`.
- Abandoned-mutant detection (`kAbandoned`) is not implemented.
- One host thread per timer; a shared timer queue is the next optimization.
- `set_name` stores the name but libnx has no current-thread rename API.

### Probe

`platform/threadtest` runs 47 checks: sleep timing, thread ID, TLS, manual/auto
events, semaphore counts, recursive mutant, thread create/join and
`GetCurrentThread`, fiber adopt/switch/return/restart, WaitAny index, WaitAll
timeout/consume, one-shot and repeating timers. Under Ryubing **all 47 pass**;
`Sleep(10 ms)` measures ~15 ms because of emulator scheduling, not hardware.

## JIT buffer probe (#4)

`platform/jitprobe` allocates libnx JIT buffers, writes `mov w0, #42; ret`
through the RW alias, flushes caches, transitions to RX, calls the code,
transitions back, patches it to return 7, and calls again.

Ryubing results (emulator, sizes 64 KiB–256 MiB):

| Buffer | `jitCreate` | `TransitionToExecutable` |
| --- | --- | --- |
| 64 KiB | 23 ms (first) | < 1 ms |
| 1 MiB | 1 ms | 1 ms |
| 16 MiB | 1 ms | 12 ms |
| 64 MiB | 5 ms | 40 ms |
| 256 MiB | 21 ms | 146 ms |

All buffers execute and patch correctly. Transition time scales with buffer
size, because a W^X transition is whole-buffer; there is no per-page protection
API. Consequences for the Edge code cache:

- The transition is only needed once, not per patch. Once the RX window exists,
  writes continue through the RW alias (`src_addr` for type 0, the code-memory
  RW mapping for type 1) and only per-range cache maintenance is required. The
  port never calls `jitTransitionToWritable()` after `Initialize()`.
- `JitType_CodeMemory` keeps simultaneous RW/RX aliases; the one-time
  `jitTransitionToExecutable()` flush is the whole-buffer cost measured at
  617 ms for 1 GiB in the code cache probe (below).
- `JitType_SetProcessMemoryPermission` (likely without a kernel patch on ≥5.0)
  pays a map + permission call once instead of the flush, and then behaves the
  same.
- Ryubing reports `type=1` (CodeMemory); real hardware may report type 0
  depending on Atmosphère. Do not treat the emulator value as representative.

These are emulator numbers, not hardware numbers; #4 still needs the Switch
measurement.

## Slice 4: mapped memory

`platform/src/mapped_memory_horizon.cc` implements `xe::MappedMemory::Open`
without `mmap`: files are read into a page-aligned heap buffer, `Flush`/`Close`
copy writes back, and `Slice` works as before. Reads are clamped to the file
size; read-write opens extend the file when needed.

This is for XEX/module-sized files, not multi-gigabyte disc images (the VFS
streams those). `ChunkedMappedMemoryWriter` (trace writing) is not implemented.

Probe (`platform/mappedtest`): 64-byte file, read-only open, slice, read-write
modify + flush, reopen and verify the byte changed — all pass under Ryubing.

## Slice 5: A64 code cache on libnx JIT (#4)

`platform/src/a64_code_cache_horizon.cc` supplies `A64CodeCache::Create()` and
replaces `CodeCacheBase::Initialize()` for Horizon. The base implementation
needs a file mapping and fixed addresses; libnx `jitCreate` already provides the
two views the cache wants:

| Cache concept | Horizon source |
| --- | --- |
| write base | `jitGetRwAddr()` |
| execute base | `jitGetRxAddr()` |
| 1 GiB buffer | `jitCreate(&jit, kGeneratedCodeSize)` (1 GiB after rounding) |
| commit batching | disabled; the JIT buffer is fully committed |
| fast indirection | never; encoded path only |
| indirection table | 512 MiB committed heap block, every chunk marked committed |
| unwind registration | none (`LookupUnwindInfo` is null, `RequestUnwindReservation` is empty) |

W^X: `jitTransitionToExecutable()` is called once at Initialize and never
reversed, because the writable and executable aliases stay mapped for the life
of the cache (both libnx JIT types behave this way once the RX window exists).
Writes go through the RW alias; `FlushCodeRange` then cleans the D-cache by the
RW address and invalidates the I-cache by the RX address. This required making
`A64CodeCache::FlushCodeRange` virtual (`patches/xenia-edge/0002-...`) — CRTP
dispatch previously called the non-virtual base and invalidated only the write
alias, which the probe caught as a stale patch.

Fast indirection is impossible on Horizon: it needs the code below 4 GiB and
the table at fixed `0x80000000`, while libnx placed the probe buffers at
`0x47A810000`/`0x6317BE000` even on the host. Encoded slots only need rel32
offsets inside the cache or tagged indexes into the 64-bit side table, so they
work at any address.

Probe (`platform/codecachetest`): place `mov w0, #42; ret` through
`PlaceHostCode`, execute, patch it to return 7 through `PatchCode`, execute
again, then exercise `CommitExecutableRange`, internal and external
`AddIndirection64`, `ResetIndirectionRange`, and `LookupFunction` by start PC
and by PC inside the function. Under Ryubing **all checks pass** (representative
run; emulator numbers move by roughly 5–10% between runs):

```
Initialize -> 1 in 898 ms
jit type=1 size=1024 MiB
init breakdown: jitCreate=109 ms transition=617 ms table=165 ms
execute_base=0x64ac09000 total=0x3fffffff encoded=1
indirection table=0x240016000 bias=0x1c0016000
PlaceHostCode -> exec=0x64ac09000 write=0x384229000 in 4 ms
PatchCode -> 3 ms
teardown -> 216 ms
failures: 0
```

The 617 ms transition is the whole-buffer `armDCacheFlush` +
`armICacheInvalidate` that libnx performs for `JitType_CodeMemory`. It is paid
once. A per-patch transition at this size would be unusable, which settles the
design: never call `jitTransitionToWritable()` after startup. On hardware with
`JitType_SetProcessMemoryPermission` the one-time cost is a map + permission
call instead. These are emulator numbers; #4 still needs the Switch run.

Memory cost: 1 GiB code buffer + 512 MiB indirection table (~1.5 GiB) before
guest RAM. This fits the emulator's 3.2 GiB full-RAM profile; the hardware
measurement should record the real free-heap margin.

## Slice 6: A64 backend trampolines and exception stubs

`A64Backend` previously allocated its guest trampolines as one RWX heap block,
which Horizon cannot provide, and the constructor asserted. The backend now
uses a second libnx JIT buffer (`xe::memory::CreateJitBuffer`, implemented in
`memory_horizon.cc`):

- 32,768 slots × 68 bytes (~2.1 MiB), separate RW and RX aliases.
- `CreateGuestTrampoline` writes through the RW alias, cleans that range,
  invalidates the RX range, and stores the RX address in the indirection table
  (an external tagged entry, because the trampolines are outside the code
  cache).
- `A64Backend` keeps both bases under `XE_PLATFORM_HORIZON`; other platforms
  still use one RWX allocation and the two members collapse to one.
- `ExceptionHandler::Install`/`Uninstall` are honest no-ops: libnx has no
  resumable user fault handler, so a fault terminates the process. This keeps
  the backend's registration balanced without pretending MMIO faults work.
- Capstone is stubbed (`platform/src/capstone_horizon.cc`): the assembler
  constructs and JIT machine-code dumps are empty. Build the real capstone
  before relying on disassembly for debugging.

Probe (`platform/backendtest`): construct `A64Backend`, initialize the code
cache, create two trampolines, resolve their indirection slots, and verify the
trampoline instructions, the encoded proc/userdata immediates, and that the
slots are 68 bytes apart. Under Ryubing **all checks pass**:

```
PASS backend constructed
PASS code cache initialized
PASS first trampoline is at the guest base
trampoline 1: guest=0x80000000 target=0x7bb440000
PASS trampoline encodes the proc address
trampoline 2: guest=0x80000008 target=0x7bb440044 (delta 68)
PASS trampolines use distinct executable slots (68 bytes apart)
PASS backend destroyed
failures: 0
```

This proves the backend's startup allocation and trampoline path, not
`Initialize(Processor*)`: that still needs the guest memory backend and the
PPC test harness. The probe links the existing `xex_stub.cc` for the three
`XexModule` symbols the backend references; the real loader is still M5. The
addresses are libnx-chosen and differ per run.

## Slice 7: guest memory and translated PPC execution

The page-table prototype is now wired through Edge's `Memory` and the A64
backend (patches 0005, 0006):

- `Memory::SetHorizonMemory(hooks, table)` installs a page table and
  map/unmap/protect callbacks supplied by `platform/src/guest_memory_horizon.cc`.
- `Memory::Initialize()` takes a Horizon path that creates the heaps without a
  file mapping or `membase`; `CommitHostPages` / `ApplyHostProtect` call the
  hooks, and `TranslateVirtual` / `BaseHeap::TranslateRelative` resolve through
  the table.
- `ThreadState` allocates its PPC context from the heap with one page of
  headroom instead of the fixed 0xE0000000-relative reservation. The A64
  backend's `A64BackendContext` sits immediately before it as before.
- Profiling and stack walking are stubs on Horizon (no microprofile, no host
  unwinder), and `Memory::SetMMIOExceptionRecordingCallback` tolerates a null
  MMIO handler.

Probes, both under Ryubing:

- `nxbox-memorytest`: page-table `Memory::Initialize`, heap allocations at
  0x80000000/0x90000000/0x10000000, store/load, protection, unmap-after-reset.
  All checks pass.
- `nxbox-ppctest`: allocates a code page and stack in the page-table memory,
  places `li r3, 42; blr` at 0x80000000, creates a `Processor` with the A64
  backend and a `ThreadState`, resolves the function, and calls it:

```
PASS Processor::Setup
PASS AddModule
PASS ThreadState created
PASS ResolveFunction(0x80000000)
r3 = 0x2a
PASS guest returned 42 in r3
failures: 0
```

This is the first translated PPC instruction execution on Horizon. It is
emulator-tested only; the A57/hardware run is still needed. Teardown after the
run is skipped with `_Exit` because Ryubing crashes in `jitClose`/`mutexLock`
after `main` returns; the execution result is unaffected, but the shutdown path
needs a fix before relying on clean exits.

## What is still missing

- **Threading hardware work.** The API surface is complete (including Fiber);
  `WaitAll`/`WaitAny` consume semantics and timer behavior are host/emulator
  tested. Timing, affinity and spin-wait behavior on hardware are #9.
- **Guest memory aliasing.** `CreateFileMappingHandle`, `MapFileView`,
  `ReserveFileViewPages` return honest failures — these are the guest aliasing
  path, distinct from `MappedMemory` (file contents, implemented). The strategy
  is blocked on #15.
- **Guest memory backend / Processor.** `A64Backend` can be constructed and
  creates trampolines, but `Initialize(Processor*)` still needs a `Memory`
  implementation. Edge's `Memory::Initialize` reserves a 4.5 GiB file mapping,
  which Horizon cannot represent, and its `guest_tlb` mode still assumes a
  contiguous host mapping. A page-table prototype
  (`platform/src/guest_memory_horizon.cc`) handles allocation, the three
  physical mirrors and protection; it passes `nxbox-guestmemtest` under
  Ryubing but is not wired into the A64 emitter or Edge's `Memory` yet. See
  [GUEST_MEMORY.md](GUEST_MEMORY.md).
- **Fault handling.** `ExceptionHandler::Install`/`Uninstall` are no-ops and a
  fault terminates the process. There is no resumable user fault handler, so
  MMIO and write-watching must not depend on faults (#15).
- **Capstone.** Debug disassembly is stubbed out; the real library is needed
  before JIT machine-code dumps are useful.
- **Real XexModule** and the kernel/emulator chain (M5), including the GCC 16
  union fix.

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
  reservation for EL0; committing is the only allocation primitive. The code
  cache therefore pre-commits its whole 512 MiB indirection table; a sparse
  table would need an upstream layout change.
- **Permissions are binary.** Heap is RW; there is no mprotect. Executable code
  must come from libnx `jitCreate`, not from `Protect`.
- **CRTP hid an alias bug.** `CodeCacheBase` dispatches `FlushCodeRange` through
  `A64CodeCache`, so a derived override was never called. The probe's patch test
  caught the stale instruction. Patch 0002 makes the hook virtual.
- **A second JIT buffer is enough for trampolines.** Guest trampolines need a
  writable and an executable view, not one RWX block; `jitCreate` gives both,
  and the code cache's indirection table can point at an arbitrary RX address.
  Patch 0003 carries the split through `A64Backend`.

## Next slices

1. Guest memory backend: replace the contiguous `membase` model with the
   non-contiguous page table described in [GUEST_MEMORY.md](GUEST_MEMORY.md).
   Start with the PPC test runner's 64 MiB footprint, then 512 MiB.
2. File mappings (`CreateFileMappingHandle`/`MapFileView`) once #15 decides
   between aliasing candidates and a software TLB. The honest current answer is
   "one view, no aliasing".
3. The real `XexModule`/kernel chain (M5). `kernel_state.h`'s GCC 16 union
   issue is fixed (patch 0004) and `xex_module.cc` compiles for Horizon; it is
   still excluded from the archive until the kernel/Emulator symbols exist.

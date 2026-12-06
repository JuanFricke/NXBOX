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
  src/content_package_horizon.cc GOD scan + GameInfo.bin parser
  src/debugging_horizon.cc xe::debugging + console/message-box stubs
  src/exception_handler_horizon.cc no-op fault registration
  src/fiber_horizon.cc    xe::threading::Fiber over a context switch
  src/fiber_switch_arm64.S AAPCS64 callee-saved context switch
  src/guest_memory_horizon.cc 4 KiB page table + physical/virtual pools
  src/launch_data_module_horizon.cc reduced xam.xex launch-data exports
  src/xboxkrnl_threading_horizon.cc reduced xboxkrnl.exe thread exports
  src/memory_horizon.cc   xe::memory heap allocation/protection/views/JIT
  src/profiling_horizon.cc no-op profiler
  src/stack_walker_horizon.cc no-op stack walker
  probe/main.cpp          NRO that exercises the slice and writes a log
  codecachetest/main.cpp  NRO that places and patches code in the cache
  backendtest/main.cpp    NRO that constructs A64Backend and trampolines
  pagetabletest/main.cpp  NRO that measures the page-table access cost (#15)
  aliasprobe/main.cpp     NRO that tries the aliasing SVCs (#15)
  guestmemtest/main.cpp   NRO for the page-table/mirror prototype
  memorytest/main.cpp      NRO that runs xe::Memory on the page table
  ppctest/main.cpp        NRO that executes one translated PPC function
  ppcsuite/main.cpp       NRO that runs the multi-instruction PPC suite
  xextest/main.cpp        NRO that loads a generated XEX and runs its entry
  kerneltest/main.cpp     NRO that loads a XEX and launches it on a real XThread
  threadschedtest/main.cpp NRO for GuestScheduler + guest-created threads
  launchertest/main.cpp   NRO for ContentManager, launch data and sysext lookup
  xamlaunchtest/main.cpp  NRO that imports the XAM launch-data exports
  stfstest/main.cpp       NRO that mounts a GOD/STFS package and reads its data
  contenttest/main.cpp    NRO that finds a GOD package and parses GameInfo.bin
  gputest/main.cpp        NRO that clears/presents frames through deko3d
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

## Slice 8: real XEX loader probe

`nxbox-xextest` exercises Edge's actual `XexModule` rather than `RawModule`:

- `tools/make-test-xex.py` builds a minimal XEX with `tools/xex/xexbuild.py`:
  one code page at 0x82010000 containing `li r3, 42; blr`, no imports,
  uncompressed and unencrypted.
- The probe sets up page-table memory, creates `Processor` + A64 backend,
  calls `XexModule::Load`/`LoadContinue`, adds the module, resolves the entry
  point, and calls it.
- AES-CBC and SHA-1 are real mbedtls object code (`nxbox-mbedtls`, configured
  by `xenia_mbedtls_config.h`). The loader-only stubs
  (`platform/xextest/stubs.cc`) still cover mspack LZX, `KernelState`,
  `UserModule`, `XObject` and the VFS kernel wiring for an import-free XEX.
  They are not product code; the real kernel and LZX objects replace them at
  M5.
- Patch 0007 skips the info cache when there is no `KernelState`/`Emulator`.

Under Ryubing the generated XEX loads at 0x82000000 (image size 0x20000) and
returns 42:

```
PASS XexModule::Load
PASS XEX marked loaded
base=0x82000000 image_size=0x20000
PASS AddModule
PASS ResolveFunction(0x82010000)
r3 = 0x2a
PASS XEX entry returned 42 in r3
failures: 0
```

This proves the loader → A64 → page-table path on a synthetic title. The
XBLIG package in the target folder is not a native XEX: it contains a managed
XNA `.exe` and runs through `xna_titlelauncher.xex` from the console's system
files. That launcher, the full kernel, and the GPU are still required before
the game itself can boot.

## Slice 9: STFS/GOD package mount and indie launch data

`nxbox-stfstest` mounts a real installed-content package with Edge's VFS
device, not the host-side parser:

- `platform/src/filesystem_horizon.cc` now implements `FileHandle` over
  newlib `FILE` (offset reads/writes, flush; no `ftruncate`, so `SetLength`
  fails honestly), plus the portable `GetInfo`/`ListFilesUnsorted` pieces.
- `platform/src/libc_horizon.cc` supplies `timegm`; newlib has no UTC
  conversion and STFS FAT timestamps are UTC. Patch 0008 declares it for
  `stfs_xbox.h`.
- `nxbox-vfs` compiles Edge's `XContentContainerDevice`, `StfsContainerDevice`,
  the SVOD sibling, `indie_game.cc`, and pugixml. This is the same device Edge
  mounts; the full `VirtualFileSystem` wrapper is left for the kernel slice.
- `nxbox-stfstest` reads `sdmc:/nxbox/package` (the hash-named GOD payload
  file), validates the XContent/STFS header, lists the package root, reads
  `GameInfo.xml` through the STFS block chain, parses it with
  `ReadIndieGame`, resolves the managed executable, checks its PE32 + CLR
  runtime header, and builds `MakeIndieGameLaunchData`.

Under Ryubing with the target package (`sdmc:/nxbox/package` is the 13,324,288
byte GOD payload), all checks pass:

```
PASS read XContent container header
PASS content type is marketplace content
PASS package is XNA title-launcher content
title_id=0x584E07D2 header_size=0xAD0E blocks=3222 free=0 data_files=0
display_name='I MAED A GAM3 W1TH Z0MB1ES!!!1'
PASS initialize STFS content device
PASS read GameInfo.xml through STFS
PASS GameInfo.xml is UTF-16 with a BOM
584E07D1 children: 2
  [D] Content
      IMAK3Z0MB1EGAEM.exe
PASS resolve managed executable
PASS read managed executable through STFS
PE: machine=0x014c sections=3 optional=0xe0 magic=0x10b dirs=16 CLR=0x2008+0x48
PASS executable is a managed PE32 assembly
indie title_id=0x585502A6 name='I MAED A GAM3 W1TH Z0MB1ES!!!1' virtual_id='f030e2bf95a04d548ef88c2263b78f0c' icon=0xec2
PASS ReadIndieGame parses GameInfo.xml
PASS launch data is 0x34 bytes
PASS launch data has the dashboard magic
PASS launch data round-trips the package file name
PASS launch data carries the device ID
failures: 0
```

The XNA package layout is `584E07D1\IMAK3Z0MB1EGAEM.exe`, with content folders
`Content`, `fx`, `gfx`, and `sfx` beside it; `GameInfo.xml`, the icon, and the
launcher metadata are at the package root. This is emulator-tested only. It
proves package access and launch-data construction, not boot: the game still
needs `xna_titlelauncher.xex` from the user's own system files, the kernel/XAM
chain, and a GPU backend.

## Slice 10: VirtualFileSystem mount and host paths

`nxbox-vfs` now also compiles Edge's `VirtualFileSystem`,
`HostPathDevice`, `HostPathEntry`, and `HostPathFile`. The probe registers the
STFS device at `\Device\Content\00000002` and resolves the root,
`GameInfo.xml`, the launcher folder, and the managed executable through the
same mount table the kernel will use. An unmounted content path is checked to
fail. It also mounts `sdmc:/nxbox` read-only at `\Device\Harddisk0`, creates a
small file there, and reads it back through `HostPathFile` → Horizon
`FileHandle` → `GetInfo`/`ListFilesUnsorted`.

New checks in the same Ryubing run:

```
PASS register STFS device in VirtualFileSystem
PASS resolve package root through VFS
PASS read GameInfo.xml through VFS
PASS resolve managed executable through VFS
PASS read managed executable through VFS
PASS unmounted content device does not resolve
PASS initialize host path device
PASS register host path device in VirtualFileSystem
PASS resolve host path file through VFS
PASS read host path file through VFS
failures: 0
```

Guest-path resolution is now proven. The remaining bridge to the game is
`ContentManager`/`KernelState`: nothing yet maps a launch-record file name to
this mount or passes the launch data to XAM.

## Slice 11: multi-instruction PPC suite and two JIT fixes

`tools/make-ppc-suite.py` uses Edge's `ppcasm` and `xexbuild` to place eight
independent test functions in a code page at 0x82010000 and an address table in
a data page at 0x82020000. `nxbox-ppcsuite` loads the XEX, reads the table
through the guest page table, resolves each function, and checks its result:

| Test | Result |
| --- | --- |
| `add` (100 + 23) | 123 |
| `shift` (1 << 8) | 256 |
| `mul` (6 * 7) | 42 |
| `loop_sum_1_to_10` | 55 |
| `compare_5_lt_7` | 1 |
| `call_helper_plus_1` | 8 |
| `store_load` (stw/lwz 0xDEADBEEF) | 0xDEADBEEF |
| `rotate_mask` (rlwinm 0x12345678 & 0xFF) | 0x78 |

Under Ryubing all eight pass with `failures: 0`. The suite found two real
Horizon issues that the single `li r3, 42` test could not reach:

- **Patch 0009, page-table lookup scratch.** `EmitPageTableLookup` used `w17`
  for the page index while the inline MMIO check path keeps the guest address
  in `w17`. A store could therefore address `(address >> 12)` instead of
  `address`. The lookup now uses reserved `x16` for the index and `x17` for
  the table pointer, leaving `w17` intact.
- **Patch 0010, null MMIO lookup.** The constant-propagation pass asks
  `Memory::LookupVirtualMappedRange` for every constant store address.
  `Memory` has no MMIO handler on Horizon, so the old unconditional
  `mmio_handler_->LookupRange` crashed while compiling the first store.
  The lookup now returns null when no handler is installed.

These fixes are needed before any real title can execute a store, not just the
test suite.

## Slice 12: GOD directory discovery and GameInfo.bin

`platform/src/content_package_horizon.cc` supplies the two pieces the content
manager will need before it can find an installed indie game:

- `FindContentPackage(root)` walks a content root (depth-limited), reads the
  first four bytes of each file, and returns the first `CON `/`LIVE`/`PIRS`
  XContent package.
- `ParseGameInfoBin(data)` parses the XNA `EXEC` block: the virtual title ID at
  0x08, the executable name at 0x29, the platform string at 0x54, then the
  `COMM` title ID and `TITL` UTF-16BE title name chunks.

`nxbox-contenttest` discovers the package in
`sdmc:/nxbox/content/<TitleID>/00000002/<hash>`, mounts it through
`VirtualFileSystem`, parses `GameInfo.bin`, and cross-checks it against
`GameInfo.xml` through `ReadIndieGame`. It also resolves the executable named
by `GameInfo.bin`, checks its PE header, and builds launch data from the real
package file name.

Under Ryubing:

```
PASS find GOD package under content root
package=4385C4E12BC17EA304939F3C11A4C2923C5F9F6658
PASS parse GameInfo.bin EXEC block
virtual_id=f030e2bf95a04d548ef88c2263b78f0c
exe=IMAK3Z0MB1EGAEM.exe platform='Xbox 360.v3.0'
title_id=0x585502A6 name='I MAED A GAM3 W1TH Z0MB1ES!!!1'
PASS GameInfo.xml and GameInfo.bin agree on the virtual title ID
PASS GameInfo.xml and GameInfo.bin agree on the title ID
PASS GameInfo.xml and GameInfo.bin agree on the title name
PASS the named executable exists in the package
PASS launch data round-trips the discovered package name
failures: 0
```

The XNA launcher itself still reads `GameInfo.bin` at runtime; this slice only
proves NXBOX can discover and validate the same metadata.

## Slice 13: real mbedtls for the XEX loader

`nxbox-mbedtls` compiles mbedtls' `aes.c`, `sha1.c` and `platform_util.c` with
the Xenia config (`MBEDTLS_AES_C`, `MBEDTLS_CIPHER_MODE_CBC`,
`MBEDTLS_SHA1_C`). No TLS, entropy or networking modules are built. The
loader stubs no longer fake AES or SHA-1; `nxbox-xextest` checks two known
answers before loading the XEX:

```
PASS mbedtls SHA-1 known answer          (FIPS 180-1 "abc")
PASS mbedtls AES-128-CBC known answer    (NIST SP 800-38A block 1, decrypt)
PASS XEX entry returned 42 in r3
failures: 0
```

The real SHA-1 path is now exercised by `XexModule::LoadContinue`; the AES
path is ready for encrypted XEX input once a fixture exists. mspack LZX is
still a stub, so compressed XEX images are not loadable yet.

## Slice 14: deko3d device, clear and triangle baseline

`nxbox-gputest` brings up the native Switch GPU path with the standard deko3d
sequence: `DkDevice`, two RGBA8 framebuffers, a `DkSwapchain` on
`nwindowGetDefault()`, a command buffer and a graphics queue. Two GLSL
shaders are compiled by UAM to DKSH at build time, packed into the NRO's
RomFS, loaded into a code memory block, and bound for a three-vertex triangle
draw after the clear. It presents 60 frames, waits idle, and destroys every
resource. No Xenos commands or guest GPU data are involved yet.

Under Ryubing:

```
PASS romfs mounted
PASS deko3d device created
PASS framebuffer memory created
PASS swapchain created
PASS shader code memory created
shader romfs:/shaders/triangle_vsh.dksh size=1024
PASS vertex shader loaded
shader romfs:/shaders/color_fsh.dksh size=512
PASS fragment shader loaded
PASS command memory created
PASS command buffer created
PASS render queue created
presented 60 triangle frames in 1641 ms
PASS deko3d triangle loop completed
PASS graphics resources destroyed
failures: 0
```

The timing is the emulator's Vulkan backend, not Switch hardware. This proves
the deko3d toolchain, swapchain, UAM/DKSH shader build, shader binding and draw
path compile and run. It does not yet prove a Xenos shader translator or frame
pacing on a real GPU.

## Slice 15: real KernelState/UserModule loader path

`nxbox-kerneltest` is the first slice that does not stub the kernel. It uses
Edge's real `KernelState`, `UserModule`, `XModule`, `XObject`, the object table,
`native_list`, `XexModule` and the user-settings/data objects it needs, built as
`nxbox-kernel-lite`. The library compiles with `-ffunction-sections` and links
with `--gc-sections`, so unreachable full-kernel code does not pull XAM, the
guest scheduler, xboxkrnl or the UI into the NRO.

The probe:

1. Builds the page-table `Memory`, `A64Backend` and `Processor` as before.
2. Mounts `sdmc:` with `HostPathDevice` and resolves
   `sdmc:\nxbox\test.xex` through `VirtualFileSystem`.
3. Constructs the real `KernelState` with the Horizon loader-only constructor
   `KernelState(Memory*, cpu::Processor*, vfs::VirtualFileSystem*)`.
4. Calls `KernelState::LoadUserModule`, checks the returned `UserModule` owns a
   real `XexModule`, and calls `FinishLoadingUserModule`.
5. Resolves the entry through `GetUserModuleForAddress`/`GetModule`, then calls
   `ResolveFunction(0x82010000)` and the compiled function.

Under Ryubing:

```
PASS real KernelState constructed
PASS KernelState is the shared kernel
PASS KernelState::LoadUserModule
PASS UserModule owns a real XexModule
PASS XEX marked loaded
base=0x82000000 image_size=0x20000 entry=0x00000000
PASS KernelState::FinishLoadingUserModule
PASS entry point is 0x82010000
PASS module table resolves the entry address
PASS module table contains test.xex
PASS GetModule resolves test.xex
PASS ResolveFunction(0x82010000)
r3 = 0x2a
PASS kernel-loaded entry returned 42 in r3
failures: 0
```

`entry=0` before `FinishLoadingUserModule` is expected: `XexModule::Load` only
parses the headers and image; `LoadContinue` caches the entry point.

### What the lite constructor skips

Patch 0011 adds the Horizon-only constructor and treats `emulator_ == nullptr`
as loader-only:

- It allocates `KernelGuestGlobals`, initializes the loaded-module list and the
  idle/system `X_KPROCESS` blocks, and does not create XAM, SMC, NUI, the kernel
  object trampolines or the timestamp timer. Slice 19 patch 0016 does construct
  the real `GuestScheduler` here.
- Subsystem members are type-erased with a no-delete `unique_ptr` in this build,
  so their destructors are not referenced. The lite kernel never constructs XAM,
  SMC, NUI or the timestamp timer; the scheduler is explicitly shut down in the
  lite destructor.
- `FinishLoadingUserModule` skips the `Emulator` patcher, image dump and DLL
  attach path.
- `XexModule::Precompile` returns early in this build. Its `FindSaveRest` scan
  translates `end_address`, which is one past the last mapped page of a small
  XEX in page-table memory; the full implementation needs a page-aware scan.
  Functions are compiled on demand instead.
- The module list uses explicit guest pointers rather than
  `HostToGuestVirtual`. The page-table `Memory` mode has no host-to-guest
  reverse mapping yet.
- The slice-15 loader build stubbed `XThread::GetCurrentThreadHandle`; slice 18
  compiles the real `xthread.cc` and removes that stub. The
  `dump_xex`/`allow_plugins` cvars are still defined locally because the emulator
  and plugin loader are not built. mspack LZX is still a stub; the test XEX is
  uncompressed.

These are real loader-path limitations, not test fakes: the `KernelState`,
`UserModule`, `XexModule` and module table are Edge's implementations. Slice 19
adds guest threads on the real `GuestScheduler` and a reduced xboxkrnl thread
surface; full XAM, full xboxkrnl exports and the real launcher are still
missing.

## Slice 16: ContentManager, launch record and sysext lookup

`nxbox-kernel-lite` now also builds Edge's real `content_manager.cc` and
`system_manifest.cc`. `nxbox-launchertest` covers the content-to-launcher
bridge that the XNA path needs:

1. It mounts `sdmc:` and a read-only host directory at
   `\Device\Harddisk0\SystemExtPartition` through the same `VirtualFileSystem`.
   The fixture lives in `sdmc:/nxbox/sysext-fixture`, not in a real `sysext`
   folder, so the probe cannot overwrite the user's system files.
2. It writes a synthetic `system.manifest` and a synthetic
   `00000001\xna_titlelauncher.xex` (the generated test XEX). This is a
   fixture, not the user's launcher; the probe never copies or commits sysext.
3. `FindSystemExtFile("xna_titlelauncher.xex")` reads the manifest through VFS
   and returns `\Device\Harddisk0\SystemExtPartition\00000001\xna_titlelauncher.xex`.
   The path resolves through VFS, is checked for the XEX2 magic, and is loaded
   and executed through `KernelState::LoadUserModule` (`r3 = 0x2a`).
4. The real `ContentManager` is constructed against the standard XUID content
   root, lists the staged GOD package, and returns its hash file name.
5. `MakeIndieGameLaunchData` builds the 0x34-byte record; its magic and file
   name are checked, and `IndieGameLaunchFileName` round-trips the same name.
6. `ContentManager::IndieGamePackagePath` finds that package, and
   `ContentManager::ResolvePackage("GAME", ...)` mounts it as an STFS device.
   `GAME:\GameInfo.xml` and `GAME:\584E07D1\IMAK3Z0MB1EGAEM.exe` then resolve
   and read through the VFS mount.

Under Ryubing:

```
launcher path=\Device\Harddisk0\SystemExtPartition\00000001\xna_titlelauncher.xex
PASS resolve xna_titlelauncher.xex through system.manifest
PASS launcher resolves through VFS
PASS resolved launcher is a XEX
PASS KernelState::LoadUserModule(launcher)
r3 = 0x2a
PASS ContentManager finds the staged GOD package
package=4385C4E12BC17EA304939F3C11A4C2923C5F9F6658
PASS launch record is 0x34 bytes
PASS launch record round-trips the package file name
PASS ContentManager mounts the package
PASS GAME: resolves through the VFS mount
PASS GameInfo.xml is UTF-16 with a BOM
PASS managed executable is a PE image
failures: 0
```

The content root is staged *outside* the probe:

```
sdmc:/nxbox/content/0000000000000000/584E07D2/00000002/
  4385C4E12BC17EA304939F3C11A4C2923C5F9F6658
```

`0000000000000000` is XUID 0, `584E07D2` is the XNA title launcher's title ID
(`kXN_2002`), `00000002` is marketplace content, and the file name is the GOD
package hash. The probe reads but never creates or copies the package. Patch
0012 makes `FindLibraryTitle` return nothing in the `XENIA_HORIZON_KERNEL_LITE`
build, so `ContentManager` resolves from the content root without an
`Emulator`/UI game library.

What this still does not prove: the real `xna_titlelauncher.xex` loading, XAM
exports (`XamLoaderGetLaunchData`), the managed XNA executable path, guest
threads, or a GPU backend. The sysext fixture only proves the mount, manifest
lookup and kernel load path.

## Slice 17: reduced XAM launch-data surface and the page-table bias fix

`nxbox-xamlaunchtest` closes the launch-data loop without pretending to be the
full XAM port:

- `platform/src/launch_data_module_horizon.{h,cc}` is a reduced
  `KernelModule` on `xam.xex` that registers Edge's real ordinals
  `XamLoaderGetLaunchDataSize` (0x1A7) and `XamLoaderGetLaunchData` (0x1A8).
  It uses the same one-shot semantics as Edge's XAM entry points and is built
  from a real `KernelModule`/`ExportResolver`. Patch 0014 makes the lite
  `KernelModule` constructor take memory, processor and the export resolver
  from `KernelState` instead of the missing `Emulator`.
- `tools/make-launch-data-xex.py` builds a guest test title that imports both
  exports and calls them through the normal `XexModule` import rewrite.
- The probe constructs a real `ExportResolver`, loads the reduced module, puts
  the 0x34 XNA launch record in it, loads the guest XEX through
  `KernelState::LoadUserModule`, and calls its entry.

Under Ryubing:

```
PASS reduced xam.xex launch-data module loaded
PASS imports resolve through XexModule
r3 = 0xcafebabe
PASS guest XamLoaderGetLaunchData returned the record magic
guest size slot = 0x34
PASS guest data page holds the launch record
PASS launch record is handed out once
failures: 0
```

### The bug this exposed

The first run returned 0 and the size slot was overwritten. The store/load
round-trip in `nxbox-ppcsuite` had passed because both the store and the load
used the same wrong address. A host-written guest page was invisible:

- `A64Emitter::EmitPageTableLookup` masked the flags off the table entry and
  left `x16` as the **host page base**. The access sites then added the full
  zero-extended guest address (`x16 + address`), so a guest address
  `0x82020000` read from `host_base + 0x82020000` instead of `host_base`.
- The table-entry convention is a **page bias** (`x16 = host_page_base -
  guest_page_base`), which is what the TLB path already computes in its
  cross-page tail. Patch 0013 subtracts `address & ~0xFFF` in
  `EmitPageTableLookup`, restoring `host_page_base + (address & 0xFFF)`.

Patch 0013 is correctness, not a hot-path cost: it adds three integer
instructions per guest memory access in page-table mode (a second shift, a
left shift and a subtract). The existing PPC suite, XEX, kernel and launcher
probes all pass after it. The full XAM module and the real launcher are still
missing; slice 18 adds the guest thread itself.

## Slice 18: real guest thread execution

`nxbox-kerneltest` no longer resolves and calls the entry point by hand. It now
loads `thread-test.xex`, calls `KernelState::LaunchModule`, resumes the returned
real `XThread`, and waits for it to exit. The probe does not call
`ResolveFunction` or `Function::Call`.

The guest title writes 42 to a data page at 0x82020000, returns 42 in `r3`, and
returns to the sentinel LR. The probe checks the marker, the guest KTHREAD
(`terminated`, `KTHREAD_STATE_TERMINATED`), the returned `r3`, and that
`XThread::is_running()` is false after the host wait completes. Under Ryubing:

```
PASS KernelState::LaunchModule
PASS launched thread is the main thread
PASS main thread starts suspended
PASS main thread has a real cpu::ThreadState
PASS main thread exposes a host wait handle
PASS Resume() starts the guest main thread
PASS guest main thread exited
marker = 0x0000002a
PASS guest entry wrote marker 42 on the guest thread
PASS guest KTHREAD is marked terminated
PASS guest KTHREAD state is terminated
PASS XThread is no longer running
r3 = 0x0000002a
PASS guest entry returned 42 in r3
failures: 0
```

Patch 0015 adds the Horizon kernel-lite thread path:

- The lite stack allocator uses the 0x30000000-0x38000000 title-stack region
  through the normal guest heap instead of the missing
  `MmCreateKernelStack`/`MmDeleteKernelStack` exports.
- `InitializeGuestObject` uses the known KTHREAD guest address instead of
  `Memory::HostToGuestVirtual`, which still has no page-table reverse lookup,
  and links the thread into the title process list without a spinlock in the
  one-thread slice.
- `PPCContext` carries the page-table pointer, so kernel helpers that call
  `context->TranslateVirtual` (the thread/process list code first exposed this)
  resolve through the table instead of the null contiguous `membase`.
- `KernelState::LaunchModule` skips the boot-animation DLL and XAM task pool in
  lite mode; `SetExecutableModule` skips the deferred dispatch worker;
  `OnThreadExecute`/`OnThreadExit` are no-ops until DLL attach/APC support
  exists.

Slice 18 ran the first guest main thread on its own host thread as a stopgap.
Slice 19 patch 0016 replaces that with Edge's real `GuestScheduler` (below).
Both probes are emulator-tested under Ryubing only; no L4T or
physical-Horizon run has happened.

## Slice 19: real GuestScheduler and guest-created threads

Primary 19 could not run: the test SD card's `sdmc:/nxbox/sysext` folder
contained `xna_titlelauncher.xex` with the same SHA-256 as the synthetic
`test.xex` produced by `tools/make-test-xex.py`, so it was not the user's real
launcher. No sysext or launcher was copied into or committed to the repository.
The fallback 19B path is implemented:

- Edge's real `guest_scheduler.cc` is now compiled into `nxbox-kernel-lite`, and
  the lite `KernelState` constructs it. `kernel_flags.cc` supplies the
  `guest_scheduler_quantum_us` cvar. The six per-CPU dispatch host threads, each
  with its idle fiber, are started lazily by the first guest thread.
- Patch 0016 moves lite `XThread::Create` back onto scheduler fibers, makes
  `Resume` ready a fiber, lets affinity migrate a queued fiber, and makes lite
  `Exit` record the KTHREAD exit, signal the fiber exit event, notify the
  scheduler and yield to the dispatcher. The host-thread stopgap is gone.
- `platform/src/xboxkrnl_threading_horizon.{h,cc}` is a reduced
  `KernelModule` on `xboxkrnl.exe` that registers Edge's ordinals for
  `ExCreateThread` (0x0D) and `KeWaitForSingleObject` (0xB0). The shims marshal
  guest arguments into the real `XThread`, object table and cooperative
  `XObject::Wait`; they do not stub the kernel classes. Created threads are
  retained by the module so the probe can inspect their KTHREAD bodies after
  the scheduler has reclaimed them.
- `tools/make-multithread-xex.py` builds `multithread-test.xex`. Its main guest
  thread imports both exports, calls `ExCreateThread` with
  `ReturnKThreadPtr`, waits on the worker KTHREAD with
  `KeWaitForSingleObject`, copies the worker's marker, and returns 42. The
  worker writes 42 to its start context and returns 42. The worker inherits the
  main thread's CPU 0, so the two fibers exercise cooperative scheduling on one
  dispatch thread. The scheduler's timed preemption watchdog also starts, but
  this short run does not demonstrate quantum expiry.

`nxbox-threadschedtest` loads the XEX through `KernelState::LoadUserModule` and
`LaunchModule` and never calls `ResolveFunction`/`Function::Call`. Under
Ryubing:

```
PASS real GuestScheduler constructed
PASS reduced xboxkrnl thread module loaded
PASS KernelState::LoadUserModule(multithread)
PASS imports resolve through XexModule
PASS KernelState::LaunchModule
PASS main thread runs on a scheduler fiber
PASS Resume() readies the guest main thread
PASS guest main thread exited
ExCreateThread calls=1 KeWaitForSingleObject calls=1
PASS module retained exactly one worker XThread
worker tid=2 state=4 exit=0x0000002a
PASS GuestScheduler dispatched the worker at least once
PASS worker KTHREAD state is terminated
PASS worker KTHREAD exit status is 42
PASS worker guest function returned 42 in r3
PASS main KTHREAD state is terminated
PASS main KTHREAD exit status is 42
PASS GuestScheduler dispatched the main thread at least once
PASS worker wrote marker 42 at its start context
PASS main thread observed the worker marker
failures: 0
```

This is the first multiple-guest-thread execution on the real scheduler path.
What remains: APC delivery, DllMain notifications, preemption policy validation
on A57, wait-by-handle surfaces beyond the raw-KTHREAD test, and the real
launcher. The scheduler's 1 ms quantum, polling and fiber-switch cost on Switch
hardware are not measured yet.

## What is still missing

- **Threading hardware work.** The API surface is complete (including Fiber);
  `WaitAll`/`WaitAny` consume semantics and timer behavior are host/emulator
  tested. The real `GuestScheduler` now runs multiple guest fibers, but its
  1 ms quantum, poll cadence, spin-wait and fiber-switch costs are unmeasured
  on A57; timing, affinity and scheduling behavior on hardware are #9.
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
- **The full kernel/emulator chain (M5).** The reduced loader path uses the real
  `KernelState`/`UserModule`/module table and now runs guest threads on the real
  `GuestScheduler` (slice 19B). There is still no product `Emulator`, no full
  XAM or xboxkrnl module, no APC/DllMain delivery, and no GPU. A title that
  imports more than the two thread exports still needs those modules; the GCC
  16 union fix is already in patch 0004.
- **Full XAM and the XNA runtime.** `ContentManager` mounts a package through
  the VFS (slice 16), and a reduced `xam.xex` module now delivers the 0x34
  launch record to guest imports (slice 17). There is still no full
  `XamModule`, `XamState`, profile/content UI, or `xboxkrnl` export table, and
  managed XNA executables are still `X_STATUS_NOT_IMPLEMENTED` in
  `user_module.cc`. The sysext manifest lookup is proven with a synthetic
  launcher; the user's real `xna_titlelauncher.xex` and XAM/xboxkrnl modules
  are still required.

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

1. Load the user's real `xna_titlelauncher.xex` from their sysext mount with
   the reduced launch-data module registered. The content lookup, manifest
   path and guest launch-data import are proven; the real binary will expose
   the next missing `xboxkrnl`/XAM exports. Slice 19 could not do this because
   the test SD card's sysext launcher was the synthetic `test.xex`; stage the
   real console files outside the repository and re-run before claiming it.
2. Grow the kernel slice: replace the reduced `xboxkrnl.exe` surface with more
   real exports (wait-by-handle, events, APC delivery) and add DllMain
   notifications, then the managed-executable path. `user_module.cc` still
   returns `X_STATUS_NOT_IMPLEMENTED` for the `MZ`/`PE` magic.
3. Fix `XexModule::Precompile`/`Memory::SearchAligned` for the page table so
   save/rest discovery and function precompilation work across an image whose
   last byte is at the end of a mapped range. The loader slice skips it.
4. Implement `Memory::HostToGuestVirtual` for the page-table mode (reverse
   lookup), needed by guest object bodies and other host-to-guest paths. The
   module list currently avoids it with explicit guest pointers.
5. File mappings (`CreateFileMappingHandle`/`MapFileView`) once #15 decides
   between aliasing candidates and a software TLB. The honest current answer is
   "one view, no aliasing".
6. deko3d GPU backend and the Xenos shader path for the XNA D3D9 calls.
   `XexModule` itself now loads through the page-table backend (slice 8); the
   remaining kernel symbols are what keep it out of the archive.

# Horizon OS compatibility matrix (M0, issue #2)

- **Baseline:** Xenia Edge `3beb2d88a84a0b877f0a0d77e6f6c60350fdd4d2`
  (see `docs/AUDIT_EDGE.md`) and libnx `34f912a` (`switchbrew/libnx`).
- **Method:** source audit of Edge's host layer plus the libnx API surface and
  the public SVC documentation (switchbrew). No Horizon binary has been built or
  run yet.
- **Ordering rule:** entries are ordered by speed impact, not by porting effort.

Legend: **portable**, **adapt**, **rewrite**, **unavailable**, **open** (needs a
hardware probe).

## 1. Guest memory aliasing (highest priority)

Xenia needs one 512 MiB physical backing mapped three times
(0xA0000000/0xC0000000/0xE0000000) plus a contiguous 4.5 GiB guest
reservation. The host layer uses `memfd_create`/`shm_open` + `mmap(MAP_SHARED |
MAP_FIXED)` (`src/xenia/base/memory_posix.cc:523-600`).

| Mechanism | Availability for an NRO | Evidence | Alias candidate? |
| --- | --- | --- | --- |
| `mmap`/`memfd`/`shm_open` | **unavailable** | not in libnx/newlib; no POSIX VM API | no |
| `shmemCreate` / `svcCreateSharedMemory` (0x50) | **unavailable** | libnx header: "privileged operation; in normal circumstances applications cannot use this function" | no |
| `svcMapSharedMemory` (0x13) | only with a shared-memory handle | handle must come from a service or `CreateSharedMemory` | no |
| `svcMapProcessMemory` (0x74) | **unavailable** | maps another process; needs a process handle and capability | no |
| `svcMapPhysicalMemory` (0x2C) / `Unsafe` (0x48) | **open** | allocates heap at a chosen alias-region address; needs NPDM `SystemResourceSize`; hbloader NPDM likely has none | allocates, does not alias |
| `svcMapMemory` (0x04) | **unavailable** | since 2.0.0 only maps into the **stack region** and reprotects the source to `---` | no |
| `svcMapTransferMemory` (0x51) + `tmemCreateFromMemory` | **open** | `CreateTransferMemory` reprotects the source block and forbids exec; mapping the same tmem handle at several addresses is undocumented | **yes, best candidate** |
| `jitCreate` CodeMemory | code only | separate RW/RX alias of a code buffer; not general data | no |
| 4 KiB page size | yes | Horizon uses 4 KiB pages | enables the existing 4 KiB mirror view |

**Consequence if aliasing fails:** the three mirrors cannot be copies without
sync. Options, in speed order:

1. Software guest TLB (`guest_tlbs_active()`), currently only enabled when
   `UserHostPagesCoarse()` (`src/xenia/memory.h:929`). Enable it on Horizon and
   measure per-access cost.
2. Fastpath + backpatch: direct `x21`-based access for ranges that do not need
   mirrors, TLB lookup for the three physical mirrors. Most titles spend most
   time in 0xA0000000–0xBFFFFFFF, so this is not automatically a win.
3. Mirror sync on write (correct but slow) — fallback only.

The 4.5 GiB reservation is the second half of this problem: Horizon has no
`PROT_NONE` reserve. `virtmem*` is a userspace bookkeeping allocator, not a
kernel reservation; a range can be "reserved" only by never mapping anything
else there. `svcQueryMemory` (0x06) can verify the layout before mapping.

**Probe (issue #15):** create a 512 MiB buffer, `tmemCreateFromMemory`, then call
`svcMapTransferMemory` at three fixed addresses; check that a write through one
is visible through the others. Record `Result` codes for every step.

## 2. Fault handling (second priority)

Edge uses `sigaction` for SIGSEGV/SIGBUS/SIGILL/SIGTRAP and resumes the faulting
context (`src/xenia/base/exception_handler_posix.cc:28-100`); MMIO and memory
write-watching are built on it (`src/xenia/cpu/mmio_handler.cc:26-50`).

| Mechanism | Availability | Evidence |
| --- | --- | --- |
| POSIX signals / `sigaction` | **unavailable** | libnx has no signal API |
| Resumable user fault handler | **unavailable** | no SVC to register one; `svcReturnFromException` (0x28) is kernel-internal with no documented registration path |
| `ThreadExceptionDump` | post-mortem only | libnx `arm/thread_context.h`; populated by the kernel for creport, process does not resume |
| Debugger (`svcDebugActiveProcess`) | **open, but not shippable** | requires debug privileges; a process cannot debug itself in a useful way |

**Consequence:** no fault-driven MMIO on hot paths. Design for:

- **MMIO:** explicit range checks or a page-table-like lookup emitted/backpatched
  in the JIT for the kernel's MMIO ranges, or trap instructions with a small
  set of known call sites (Xenia already has `MMIOHandler::CheckLoad/CheckStore`
  and per-range registration; those are the fallback primitives).
- **Write-watching / texture invalidation:** hashing or explicit dirty-range
  tracking at command-buffer boundaries; never per-access faults.
- **Crash diagnostics:** write the guest/host PC and registers to a log before
  `svcBreak`/abort; do not expect to recover.

This turns Xenia's "faults are rare" assumption into "faults are fatal", which
is a design input for #15, #16, and #10 (filesystem/audio error paths).

## 3. Executable memory (libnx `jit.h`)

| Item | Finding |
| --- | --- |
| API | `jitCreate`, `jitTransitionToWritable`, `jitTransitionToExecutable`, `jitGetRwAddr`, `jitGetRxAddr`, `jitClose` |
| Implementations | `JitType_CodeMemory` (`svcCreateCodeMemory` + `svcControlCodeMemory`) or `JitType_SetProcessMemoryPermission` (unmap/map + `svcSetProcessMemoryPermission`) |
| Fixed address | **no** — libnx picks addresses via `virtmemFindCodeMemory`; Edge's 0xA0000000 execute base and 0x80000000 indirection table cannot be requested |
| CodeMemory on ≥5.0.0 | "only usable with a kernel patch, as `svcControlCodeMemory` now errors if it's used under the same process which owns the object" (`nx/source/kernel/jit.c`) |
| W^X toggling | Once the RX window exists, the RW alias stays writable for both types. Writes need only range cache maintenance; `jitTransitionToExecutable` is whole-buffer when called |
| Cache maintenance | `armDCacheFlush` by the RW alias + `armICacheInvalidate` by the RX alias (different VAs) |
| Size | 1 GiB `jitCreate` verified under Ryubing's full-RAM profile; hardware unmeasured |

**Port consequence:** Edge's code cache runs in encoded-indirection mode
(OS-chosen table and code base), transitions once at startup, and then writes
through the RW alias while invalidating the RX alias. It does not need to batch
writes behind W^X transitions, so the CodeMemory kernel patch is not required
for correctness. `platform/src/a64_code_cache_horizon.cc` and the
`nxbox-codecachetest` probe implement and measure this; hardware is still #4.

## 4. Threads, TLS, affinity, priorities

| Edge need | Horizon | Notes |
| --- | --- | --- |
| `pthread_create`/join | `threadCreate`/`threadStart`/`threadWaitForExit` | `threadCreate(t, entry, arg, stack, stack_size, prio, cpuid)` |
| Native TLS (`pthread_key`) | `threadTlsAlloc/Get/Set/Free`; EL0 TLS via `tpidrro_el0` | `armGetTls()` in libnx `arm/tls.h` |
| 6 guest hardware threads | cores 0–2 only via hbloader | `svcSetThreadCoreMask` (0x0F); NPDM core mask limits 0–2 |
| Priorities | 28–59 for hbloader NRO | `svcSetThreadPriority` (0x0D); 0 is highest |
| Stack overflow detection | `Fiber::IsStackOverflowFault` in Edge relies on signals | not implementable from EL0; Horizon returns false (no guard pages) |
| Fibers | `boost_context` (`src/xenia/base/threading_fiber.cc`) | replaced by an AAPCS64 context switch in `platform/src/fiber_switch_arm64.S`; API verified under Ryubing |
| Host thread handles | kernel handles | `WaitHandle` maps naturally to `KReadableEvent`/`KThread` |

The libnx scheduler has no `sched_setaffinity`-equivalent beyond
`svcSetThreadCoreMask`, and no priority inheritance. Edge's wait-handle/fiber
model is the right shape for Horizon's kernel objects, but the implementation is
a rewrite (`threading_posix.cc` is about 1,280 lines of pthread code).

## 5. Synchronization and timing

| Need | Horizon |
| --- | --- |
| Mutex | libnx `Mutex` (futex-like via `svcArbitrateLock`/`Unlock`) |
| Condition variable | `svcWaitProcessWideKeyAtomic` / `svcSignalProcessWideKey`; libnx `condvar.h` |
| Event / semaphore | libnx `Event`, `LightEvent`, `Semaphore`; `svcWaitSynchronization` with up to 0x40 handles |
| Multi-wait (Edge waits on N handles) | `svcWaitSynchronization` supports up to 0x40 — maps directly to `WaitForMultipleObjects`-style waits |
| Clock | `svcGetSystemTick` (19.2 MHz) or `cntpct_el0`; newlib `clock_gettime` must be checked |
| Sleep | `svcSleepThread(ns)` (negative values yield) |
| Yield | `svcSleepThread(0)` / `(-1)` |

## 6. Filesystem, audio, HID, display, network, lifecycle

| Service | Horizon API | Port notes |
| --- | --- | --- |
| Filesystem | libnx `fs`, newlib devoptab (`sdmc:/`, `nand:/`) | `std::filesystem` works over devoptab paths, but `mmap`, POSIX permissions, `stat` fields, and inotify do not exist |
| Game content | SD card, NSP/XCI dumps | Xenia's `vfs` devices need a host path per device; no `mmap` for large files → read into guest memory |
| Audio output | `audren` + `audout`; libnx `audio` | Edge's SDL/XAudio2 drivers are desktop-only; write an `audren` driver |
| XMA decode | FFmpeg subset (`src/xenia/apu/xma_*`) | CPU cost on A57 must be measured; can move to core 3 (#17) |
| HID | libnx `pad`, `hid` | Edge's SDL/keyboard drivers are desktop-only; map Xbox pad layout once |
| Display | `nwindow` + framebuffer or deko3d swapchain | no wx/ImGui; NRO shell draws its own UI |
| Network | `socket:` service (BSD sockets) | asio may work; not needed before M4 |
| Lifecycle | `applet` (application vs applet), `svcSetThreadActivity` | detect applet mode via `appletGetAppletType`, exit cleanly |
| Memory info | `svcGetInfo` `InfoType_TotalMemorySize` (6) / `UsedMemorySize` (7) | log available memory at startup (#3) |
| Hardware / clocks | `splGetConfig(SplConfigItem_HardwareType)`; `clkrstOpenSession` + `clkrstGetClockRate` per `PcvModule` | Erista vs Mariko; CPU/GPU/mem clocks in every log (#3) |
| Firmware version | `setsysGetFirmwareVersion` / `svcGetInfo` | record in benchmark headers |

## 7. Desktop API assumptions that cannot be used unchanged

- POSIX VM: `mmap`, `mprotect`, `memfd_create`, `shm_open`, `MAP_FIXED`,
  `PROT_NONE` reservations, `madvise`, `mremap`.
- POSIX signals: `sigaction`, `ucontext`, resumable `SIGSEGV`.
- POSIX threads: `pthread_*`, `pthread_jit_write_protect_np`, `sched_*`.
- POSIX I/O: file descriptors, `fdopen`, `stat`, `mmap` of files, `inotify`.
- Win32: `VirtualAlloc`, `CreateFileMapping`, vectored exception handling,
  `WaitForMultipleObjects`, XAudio2, XInput.
- Vulkan/D3D12/Metal: device creation, swapchain, shader compilation
  (`dxc`, `metal`, NVK). None of these exist on Horizon.
- Apple-only: Metal Shader Converter, MoltenVK, `metal-cpp`, `pthread_jit_*`.
- Desktop UI: wxWidgets, ImGui backends, SDL window.

## 8. Prioritized blockers for M1–M4

| Priority | Blocker | Milestone | Test | Owner issue |
| --- | --- | --- | --- | --- |
| 1 | Data aliasing (three physical mirrors) | M2 | tmem multi-map probe | #15 |
| 2 | 4.5 GiB contiguous guest reservation | M2 | `svcQueryMemory` layout probe | #15 |
| 3 | Fault-free MMIO / write-watch design | M2 | MMIO microbenchmark without faults | #15 |
| 4 | JIT W^X model and transition cost | M2 | `jitCreate` + patch benchmark | #4 |
| 5 | 1 GiB code cache / 512 MiB indirection table fit | M2 | allocation test in full-RAM mode | #4 |
| 6 | Threading rewrite on 3 cores | M4 | thread/priority/latency tests | #9 |
| 7 | Null-GPU boot path without Vulkan/window | M5 | headless run on Horizon | new issue, #11 |
| 8 | Xenos → DKSH shader path | M3 | UAM compile + execute | #7 |
| 9 | XMA decode cost | M4 | decode benchmark | #10 |
| 10 | deko3d backend | M3/M6 | trace replay | #16 |

## 9. Notes on evidence quality

- The libnx statements above are from the pinned libnx header/source text; they
  can change with firmware and Atmosphère versions, so every probe must log
  firmware and CFW.
- The switchbrew SVC semantics were read from the public wiki; where the wiki is
  ambiguous (transfer memory multi-map), the matrix says **open** and the probe
  is the deliverable.
- Anything marked **open** is not an assumption to build on. Design for the
  pessimistic case (no aliasing, no faults) and treat a positive probe as a
  speed bonus.

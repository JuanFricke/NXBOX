# Xenia Edge source audit (M0, issue #1)

- **Base:** [has207/xenia-edge](https://github.com/has207/xenia-edge)
- **Pinned commit:** `3beb2d88a84a0b877f0a0d77e6f6c60350fdd4d2`
  (`[Base] Add --helpall and list command-line-only cvars in --help`)
- **Method:** shallow `git fetch` of the pinned commit, full-text source reading.
  Nothing in this document was built or executed. Every claim names the file
  and line it came from, so it can be re-checked at the pinned SHA.
- **Evidence levels used below:**
  - *read* — confirmed by reading the pinned source.
  - *read + host-known* — source plus a well-known platform fact (marked).
  - *open* — needs a hardware or build experiment (see linked issues).

Status: first pass, covers the subsystems named in #1. Deeper per-file audits
(shader translator, render-target cache, kernel) are listed as follow-ups.

## 1. Snapshot

| Item | Value |
| --- | --- |
| Language / standard | C++20 (`CMakeLists.txt:28`) |
| Build system | CMake + `xenia-build.py` (Python), multi-config |
| Targets in tree | Windows, Linux, macOS, Android |
| Source files | 2,399 tracked files (excluding submodules) |
| Third-party | 42 git submodules under `third_party/` + vendored headers |
| CPU backends | `src/xenia/cpu/backend/x64`, `src/xenia/cpu/backend/a64` |
| GPU backends | `vulkan`, `d3d12`, `metal`, `null` |
| Guest kernel | `src/xenia/kernel` (XEX loader, XAM/Xboxkrnl exports) |
| Test suite | `src/xenia/cpu/ppc/testing`, `xenia-cpu-ppc-tests` |

`xe_platform_sources()` (`cmake/XeniaHelpers.cmake:5`) selects sources by
filename suffix (`_win`, `_posix`, `_linux`, `_mac`, `_android`, `_arm64`, ...).
A Horizon port can add a `_horizon` suffix and platform branch without
restructuring the build. That is the cheapest integration point in the repo.

## 2. Subsystem map

| Subsystem | Path | Role | Verdict | Horizon blockers | Speed relevance |
| --- | --- | --- | --- | --- | --- |
| a64 JIT backend | `src/xenia/cpu/backend/a64/` | PPC → AArch64 translation, sequences, code cache | **Adapt** | fixed code/indirection bases, libgcc unwind registration, JIT memory | Critical |
| CPU core / HIR | `src/xenia/cpu/` | Decoder, HIR, optimization passes | Port as-is | none found (pure compute) | Critical |
| Guest memory | `src/xenia/memory.cc`, `src/xenia/memory.h` | 4 GiB guest space, physical mirrors, page tables | **Adapt** | needs aliasing or software TLB; no `mmap`/`memfd` | Critical |
| Host memory | `src/xenia/base/memory_posix.cc` | `mmap`/`mprotect`/`memfd`/`shm_open` | **Replace** | no POSIX VM API on Horizon | Critical |
| Fault handling | `src/xenia/base/exception_handler_posix.cc` | SIGSEGV/SIGBUS/SIGILL/SIGTRAP, resume context | **Replace or eliminate** | no user-mode signal handlers in libnx | Critical |
| GPU abstraction | `src/xenia/gpu/` | Command processor, shared memory, caches, traces | **Adapt** | new deko3d backend | Critical |
| Metal backend | `src/xenia/gpu/metal/` | Structural template only | **Reference** | Metal + Apple-only shader converter | Design reference |
| Null backend | `src/xenia/gpu/null/` | CPU-only runs | **Adapt** | still creates a Vulkan provider on non-Mac | M0 gate |
| Shader translator | `src/xenia/gpu/spirv_shader_translator*.cc` | Xenos ucode → SPIR-V | Port as-is (CPU code) | needs SPIR-V → DKSH | High |
| Kernel / loader | `src/xenia/kernel/` | XEX load, exports, objects | Adapt | threads, timing, fs, memory | High |
| Threading | `src/xenia/base/threading_posix.cc` | pthreads, waits, fibers, timers | **Replace** | libnx threads, core mask, priorities | High |
| Filesystem | `src/xenia/base/filesystem_posix.cc`, `vfs/` | std::filesystem + POSIX | Adapt | newlib devoptab paths, no POSIX fds | Medium |
| Audio | `src/xenia/apu/` | XMA decode (FFmpeg), SDL/XAudio2 out | Adapt | libnx audren; XMA CPU cost | Medium |
| Input | `src/xenia/hid/` | SDL/keyboard/portal drivers | Adapt | libnx HID | Medium |
| UI | `src/xenia/ui/`, `app/` | wxWidgets window, ImGui | **Replace** | no desktop UI; needs NRO shell | M1 |
| Networking | `src/xenia/net/` | asio sockets | Defer | BSD sockets via `socket:` service | Low |

## 3. CPU backend (`src/xenia/cpu/backend/a64`)

### 3.1 Register model (*read*)

`a64_emitter.h:81-86`:

```
Reserved: sp, x19 (backend context), x20 (context), x21 (membase)
Scratch:  x0-x18 (caller-saved), v0-v3
Allocator GPRs: x22-x28 (7)
Allocator VEC: v4-v15, v16-v31 (28)
```

`x18` is used as scratch across host calls. AAPCS64 leaves x18 to the platform.
libnx does not reference `x18` (full-tree grep of libnx `34f912a`), and Horizon
TLS uses `tpidrro_el0` (`nx/include/switch/arm/tls.h`). Still worth one hardware
test that a host call does not clobber a value live in x18 on a real sysmodule
path — cheap to check, expensive to debug later.

### 3.2 Instructions newer than ARMv8.0 (*read*)

Only the LSE compare-and-swap family is emitted:

- `a64_backend.cc:985,995,998` — `casal` in the function-entry/reserve path.
- `a64_seq_memory.cc:844,885` — `casal` in the atomic memory sequences.

All are behind `IsFeatureEnabled(kA64EmitLSE)` with an `ldaxr`/`stlxr` retry
loop fallback (`a64_backend.cc:1003-1035`). Everything else in the backend is
ARMv8.0 (`ldar`, `stlr`, `ldxr`, `prfm`, `mrs`/`msr` FPCR). There is no LSE
`LDADD`/`SWP`, no CRC/SHA/AES/FP16/dot-product emission in this backend.

Feature detection (`src/xenia/base/platform_arm64.cc:40-56`) uses
`Xbyak_aarch64::util::Cpu::has(HWCAP_ATOMIC)` and a runtime FPCR.FZ probe. On
Horizon this must be replaced by a constant for LSE: Cortex-A57 has no LSE.
Keep the FPCR.FZ probe — input flushing is implementation-defined and older
cores such as A57 may not flush inputs even with FZ set.

### 3.3 Code cache (*read*)

`src/xenia/cpu/backend/code_cache_base.h`:

- One file-backed mapping of **1 GiB** (`kGeneratedCodeSize = 0x3FFFFFFF`,
  line 656) with up to two views: RX at fixed `0xA0000000`
  (`kGeneratedCodeExecuteBase`, line 657) and RW wherever the OS puts it
  (lines 225-260).
- A **512 MiB** indirection table (`kIndirectionTableSize = 0x1FFFFFFF`,
  line 646) at fixed `0x80000000`. Fast mode stores truncated 32-bit absolute
  host targets in slots (2-instruction lookup). Encoded mode stores rel32 or a
  tagged index into an external 64-bit table (lines 266-330).
- If the fixed-address fast path fails, `Initialize()` already falls back to
  OS-chosen addresses and `encoded_indirection_ = true`. **This fallback is the
  path a Horizon port should start from.**
- Platform hooks are narrow: `FillCode` (BRK fill), `FlushCodeRange` (I-cache
  invalidate), `RequestUnwindReservation`/`PlaceCode` (unwind info).
- POSIX unwind registration calls `__register_frame`/`__deregister_frame`
  (`a64_code_cache_posix.cc:22-26, 134-...)` — libgcc/libunwind, not available
  on Horizon. `LookupUnwindInfo()` returns `nullptr` on POSIX anyway, so a
  Horizon implementation can start with no unwind info and a no-op
  `PlaceCode`.

Port implication: implement `xe::memory::{CreateFileMappingHandle, MapFileView,
UnmapFileView, AllocFixed, DeallocFixed, Protect, FlushCodeRange}` on top of
`jitCreate` + `memalign`/heap. Two design questions:

1. **1 GiB code buffer.** libnx `jitCreate` allocates the source buffer from the
   heap via `__libnx_aligned_alloc` and reserves an RX window via virtmem
   (`nx/source/kernel/jit.c`). 1 GiB may be too large or fragment the heap; make
   the size a cvar and default smaller.
2. **W^X transitions.** See §3.5 and `docs/HORIZON_COMPAT.md` §4.

### 3.4 Guest TLB fallback (*read*)

`a64_emitter.cc:105` sets `guest_tlb_ = processor_->memory()->guest_tlbs_active()`.
`memory.h:794-802` defines `kGuestTlbEntryCount = 0x100000` (1M entries) and
`guest_tlbs_active()` only when the host page size is coarser than 4 KiB
(`UserHostPagesCoarse()`). Selector code is in `a64_seq_util.h:380-560`
(`EmitGuestTlbLookup`, read/write tables, cross-page slow path).

Horizon uses 4 KiB pages (*host-known*), so the existing trigger would not
activate it. The port should be able to enable it unconditionally as the
no-aliasing fallback. Cost per access is the number to measure (#15).

### 3.5 JIT memory model (*read*, libnx `34f912a`)

libnx exposes two implementations (`nx/include/switch/kernel/jit.h`,
`nx/source/kernel/jit.c`):

- `JitType_CodeMemory` — `svcCreateCodeMemory` + `svcControlCodeMemory` with
  separate RW and RX mappings. **From 5.0.0 this only works with a kernel
  patch** when the same process owns the object (comment in `jit.c`).
- `JitType_SetProcessMemoryPermission` — one buffer, whole-buffer
  `svcUnmapProcessCodeMemory` / `svcMapProcessCodeMemory` +
  `svcSetProcessMemoryPermission` to toggle W^X. No fixed address, no
  writable-while-executing.

Consequence: Edge writes code, patches it (dynamic-call cache, indirection
slots), then executes it. On Horizon that either needs the CodeMemory kernel
patch, a W^X toggle per write, or a shadow RW buffer flushed in batches. This is
the core of #4 and a real performance risk, not a detail.

## 4. Guest memory (`src/xenia/memory.cc`)

### 4.1 Layout (*read*)

- One file mapping of **0x120000000 bytes (4.5 GiB)** (line 232-236) holding the
  whole guest space plus 512 MiB physical backing.
- The mapping is placed at an OS-chosen power-of-two base found by trying
  `1<<32 .. 1<<63` (lines 245-266), not at a fixed address. Guest 32-bit
  addresses are `mapping_base + guest_address`; the JIT's `x21` membase encodes
  the bias.
- Views (`map_info`, lines 437-460) alias the same file at different offsets
  and page sizes:

| Guest range | Size | Host offset | Page size | Purpose |
| --- | --- | --- | --- | --- |
| 0x00000000-0x3FFFFFFF | 1 GiB | +0x0 | 4 KiB | virtual, 4 KiB pages |
| 0x40000000-0x7EFFFFFF | ~1 GiB | +0x40000000 | 64 KiB | virtual, 64 KiB pages |
| 0x7F000000-0x7FFFFFFF | 16 MiB | +0x100000000 | 4 KiB | GPU writeback / XPS |
| 0x80000000-0x8FFFFFFF | 256 MiB | +0x80000000 | 64 KiB | XEX, 64 KiB |
| 0x90000000-0x9FFFFFFF | 256 MiB | +0x90000000 | 4 KiB | XEX, 4 KiB (own backing) |
| 0xA0000000-0xBFFFFFFF | 512 MiB | +0x100000000 | 64 KiB | physical mirror |
| 0xC0000000-0xDFFFFFFF | 512 MiB | +0x100000000 | 16 MiB | physical mirror |
| 0xE0000000-0xFFFFFFFF | ~508 MiB | +0x100001000 | 4 KiB | physical mirror |
| 0x100000000-0x11FFFFFFF | 512 MiB | +0x100000000 | 4 KiB | raw physical |

The three physical mirrors are the same bytes. Everything that relies on
"write through one mirror, read through another" breaks if the views become
copies.

### 4.2 Host layer (*read*)

`src/xenia/base/memory_posix.cc`:

- `CreateFileMappingHandle` uses `memfd_create` (default) or `shm_open`
  (`use_shm_open` cvar, line 53), then `mmap`.
- `MapFileView` uses `MAP_SHARED | MAP_FIXED` (and `MAP_FIXED_NOREPLACE` when
  available) (lines 580-600).
- `ReserveFileViewPages` reserves with `PROT_NONE` + `MAP_FIXED` then maps file
  pages over it (lines 660-680).
- `Protect` is `mprotect` (line 348).

This is the narrow interface to reimplement; the guest memory logic above does
not otherwise need to change.

### 4.3 Faults (*read*)

`src/xenia/base/exception_handler_posix.cc` installs `sigaction` handlers for
SIGILL/SIGSEGV/SIGBUS/SIGTRAP (lines 28-31), decodes the faulting AArch64
load/store (including LSE CAS and NEON structure ops) and resumes the host
context via `ResumeHostContext` (lines 42-100). `MMIOHandler::Install`
(`src/xenia/cpu/mmio_handler.cc:26-50`) builds on it, and memory write-watching
uses the same path.

libnx has no `sigaction` and no resumable user exception handler. The
`ThreadExceptionDump` structures are post-mortem reports consumed by creport.
So fault-driven MMIO and write-watching are **not** available to an NRO without
a kernel-side mechanism we have not found. Plan for explicit checks,
backpatching, or hashing instead — see #15 and `docs/HORIZON_COMPAT.md` §3.

## 5. GPU

### 5.1 Backends (*read*)

- `vulkan` — the Linux/Windows default (`emulator.cc:148,159`). Requires a
  Vulkan driver; NVK does not run on Horizon, so this backend is not the product.
- `d3d12` — Windows only.
- `metal` — macOS only.
- `null` — CPU-only, but `NullGraphicsSystem::Setup`
  (`src/xenia/gpu/null/null_graphics_system.cc:30-37`) still creates
  `ui::vulkan::VulkanProvider` on non-Mac because the desktop UI uses it. A
  Horizon/headless null build must break that dependency.

### 5.2 Metal as a template (*read*)

Architecturally the closest backend: it has a command processor, shared memory,
texture cache, render-target cache, primitive processor, and its own shader
path. Two shader paths exist at this commit:

- `metal_use_dxil = true` (default): Xenos → SPIR-V → DXIL via Mesa's
  `spirv_to_dxil` (`src/xenia/gpu/spirv_to_dxil_compiler.cc`) → AIR via
  Apple's **closed-source** Metal Shader Converter
  (`third_party/CMakeLists.txt`, "Apache 2.0 but closed source").
- `metal_use_dxil = false`: Xenos → SPIR-V → MSL through SPIRV-Cross
  (`src/xenia/gpu/metal/metal_transfer_spirv_cross.cc`,
  `metal_shader_converter.cc`).

So the README statement that the Metal backend "already uses SPIRV-Cross for
SPIR-V → MSL" is true for the non-DXIL path; the default path is DXIL + Apple's
converter and is not reusable. For deko3d the reusable assets are the SPIR-V
translator and the SPIRV-Cross source, not the Metal pipeline.

### 5.3 Render targets (*read*)

`render_target_path` defaults to `performance` (`src/xenia/gpu/gpu_flags.cc:168`)
and maps to host render targets, with `fsi`/`rov` as accuracy options. That is
exactly the fast path the project wants; the deko3d backend should implement
the host-render-target path first and ignore interlock/ROV.

### 5.4 Traces (*read*)

`trace_writer.*`, `trace_player.*`, `trace_dump.*`, `trace_viewer.*` exist and
are backend-agnostic above the command processor. `trace_dump` is a console app
(`XE_DEFINE_CONSOLE_APP`) that can drive the emulator without a window — useful
as the skeleton for the headless M0 harness (see new issue).

## 6. Platform services

| Service | Edge implementation | Port note |
| --- | --- | --- |
| Threads | `threading_posix.cc` — pthreads, mutex/condvar, fibers via `boost_context` | libnx `threadCreate`; fibers need a stack switch; core mask/priority limits |
| Waits | `WaitHandle`/`Event`/`Semaphore`/`Mutant`/`Timer` with generation counters | map to libnx `Event`/light events + futex (`svcArbitrateLock`) or condition variables |
| Timing | `clock_posix.cc` — `clock_gettime` | `svcGetSystemTick` / `armTicksToNs`; guest 50 MHz tick set in `Emulator::Setup` |
| Filesystem | `std::filesystem` + POSIX calls; `vfs/` devices | newlib devoptab (`sdmc:/`), no `mmap`, no POSIX permissions |
| Audio | `apu/xma_*` (FFmpeg); `sdl`/`xaudio2`/`nop` outputs | XMA decode is CPU work (FFmpeg, LGPL); output via audren |
| Input | `hid/sdl`, `hid/keyboard`, `hid/portal`, `hid/nop` | libnx HID; XInput mapping table is reusable |
| UI | wxWidgets + ImGui, `src/xenia/app/` | replaced by NRO shell (M1) |
| Network | asio | defer; `socket:` service exists but is not needed for M0–M2 |

## 7. Build system

- `CMakeLists.txt:28` requires C++20. devkitA64's GCC is new enough, but
  libstdc++ feature coverage must be verified by building `xenia-base`.
- `xe_platform_sources()` (`cmake/XeniaHelpers.cmake:5-99`) is the clean
  insertion point: add `_horizon` to `XE_PLATFORM_SUFFIXES` and a
  `CMAKE_SYSTEM_NAME STREQUAL "Horizon"` branch.
- Dependencies that must not be linked into the NRO: wxWidgets (UI), SDL3
  (desktop audio/HID), libusb (Windows), D3D12/Vulkan/Metal backends,
  DirectXShaderCompiler, MoltenVK, Metal Shader Converter.
- Dependencies that are required and portable: xbyak_aarch64 (header-only),
  capstone (JIT disasm/debug), fmt, rapidjson/tomlplusplus/pugixml, xxhash,
  zstd/zarchive, FFmpeg subset (XMA), mbedtls (crypto), miniaudio (optional),
  SPIRV-Cross (GLSL for UAM).
- The repo's own `AGENTS.md` asks that drive-by PRs to xenia-edge not be sent.
  NXBOX should carry patches locally (or in a fork) and keep an upstream-diff
  file.

## 8. Recommended port order

1. **Build `xenia-base` for Horizon** with a CMake toolchain file and a
   `_horizon` platform branch. This is the first place the port can fail on
   language/library features, and it is cheap to try. Done for `xenia-base`,
   `xenia-cpu` and the a64 backend — see `docs/BUILD_HORIZON.md`.
2. **JIT memory spike** (#4): `jitCreate`, RW/RX aliases, W^X transition cost,
   1 GiB feasibility, fixed-base behaviour.
3. **Guest memory strategy** (#15): verify aliasing mechanisms; if none, enable
   `guest_tlb` and measure.
4. **Fault strategy** (#15): confirm no resumable faults; design MMIO and
   write-watch without faults.
5. **a64 backend on Horizon** (#5): run `xenia-cpu-ppc-tests`, force LSE off.
6. **Platform services** (#9, #10) and **null-GPU loader/kernel bring-up** (#11).
7. **deko3d** (#6, #7, #8, #16).

## 9. Open questions

- Is any per-process aliasing SVC usable by an NRO? (`svcMapMemory`,
  `svcMapTransferMemory`, `tmemCreateFromMemory` — see `docs/HORIZON_COMPAT.md`.)
- Can an NRO reserve ~4.5 GiB of address space without committing it?
- Does `jitCreate` accept a 1 GiB buffer in full-RAM mode, and which JIT type
  does hbloader hint on current Atmosphère?
- Is `x18` scratch on Horizon's EL0 ABI?
- Do the PPC tests build and pass on AArch64 in the first place? (They are
  claimed by the project; verify before treating failures as Horizon-specific.)
- Does `spirv_shader_translator` output survive SPIRV-Cross GLSL → UAM? (#7)

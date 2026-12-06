# Horizon build (M0, issue #19)

Status: **host-verified cross-compile only.** Nothing in this document ran on a
Switch. It records what devkitA64 accepts today and what still blocks an NRO.

## Environment

| Item | Version |
| --- | --- |
| Host | Windows 11, standard user (no admin), portable MSYS2 under `%LOCALAPPDATA%\devkitpro` |
| devkitA64 | r30-1 |
| GCC (C/C++) | 16.1.0 (`aarch64-none-elf-g++`) |
| libnx | 4.12.0-1 |
| switch-tools | 1.13.1-1 |
| switch-cmake | 1.5.2-1 |
| deko3d / UAM | installed with `switch-dev` |
| CMake | 4.5.1 (MSYS2) |
| Ninja | 1.13.2 |
| Python | 3.14.10 (MSYS2) |
| Edge | `3beb2d88a84a0b877f0a0d77e6f6c60350fdd4d2` |

devkitPro's Windows installer expects admin rights. The portable route used
here: extract the MSYS2 base archive, add the devkitPro keyring and `dkp-libs` /
`dkp-windows` repositories, then `pacman -S switch-dev`. Exact commands are in
the install log of the session; the important part is that nothing outside the
user profile is touched.

## Toolchain

`cmake/toolchains/horizon.cmake` validates `DEVKITPRO` and includes
`$DEVKITPRO/cmake/Switch.cmake` (devkitPro's `NintendoSwitch` CMake platform).
That platform supplies:

- `aarch64-none-elf-gcc/g++`, `-march=armv8-a+crc+crypto -mtune=cortex-a57
  -mtp=soft -ftls-model=local-exec`, `-fPIE`, libnx include/lib dirs,
  `-lnx -lm`, `switch.specs`;
- `nx_create_nro()`, `nx_create_exefs()`, `nx_add_shader_program()`.

No custom platform file is needed. Cortex-A57 is ARMv8.0; the platform's
`+crc+crypto` is safe, LSE is not, and the JIT keeps LSE runtime-gated (now
forced off on Horizon).

### Toolchain probe

A 20-line libnx program built with the same toolchain file produces
`nxhello.nro` (161,989 bytes). Commands:

```
export DEVKITPRO=/opt/devkitpro
cmake -S . -B build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=$DEVKITPRO/cmake/Switch.cmake
cmake --build build
```

This validates compiler, assembler, libnx, `elf2nro`, nacp and icon generation.

## Edge minimal build

```
git submodule update --init            # Edge at the pinned commit
tools/build-horizon.sh                 # Release by default
```

The script initializes the 13 third-party submodules the minimal build needs,
applies the patch series, configures with `XENIA_HORIZON_MINIMAL=ON` and
`XENIA_HORIZON_CPU=ON`, and builds:

- `xenia-base`
- `xenia-cpu`
- `xenia-cpu-backend-a64`

Result (current GCC 16.1.0):

| Archive | Debug | Release |
| --- | --- | --- |
| `libxenia-base.a` | 56,403,436 B | 81,590,668 B |
| `libxenia-cpu.a` | 157,277,316 B | 231,662,446 B |
| `libxenia-cpu-backend-a64.a` | 87,243,028 B | 156,301,744 B |

Both configurations build. These are static archives containing `-g` debug info
(Edge keeps `-g` in Release), so they are not a memory footprint and not a
shipped binary size.

## Patches

Seventeen patch files are kept in `patches/` (sixteen for Edge, one for
xbyak_aarch64). The script applies them idempotently and handles LF/CRLF
worktrees. It finds the newest already-applied patch from the end of the
series, so an earlier patch whose context was changed by a later one (0005 by
0006, 0005 by 0009) is not misread as unapplied.

### `patches/xenia-edge/0001-horizon-minimal-build.patch`

| Change | Why |
| --- | --- |
| `XENIA_HORIZON_MINIMAL` option; skip the monolithic `third_party` and `src/xenia` | wxWidgets/SDL/FFmpeg/Vulkan/Mesa cannot build for Horizon and are not needed by the core |
| `third_party/horizon-minimal/CMakeLists.txt` | INTERFACE targets for fmt (header-only), xxhash, boost_context, mbedtls, mspack, capstone, xbyak_aarch64, zlib-ng |
| Exclude `embedded_bundle.cc`, `profiling.cc`, `threading_fiber.cc`, `xex_module.cc` | see the failure table |
| `XE_PLATFORM_HORIZON` for `__SWITCH__` | Edge's `platform.h` rejected the target OS |
| `isb` via inline asm on Horizon | newlib does not expose the ACLE `__isb` intrinsic |
| `std::_Exit` instead of `std::quick_exit` | newlib has no `quick_exit` |
| Skip xbyak CPU feature probe on Horizon; keep the FPCR.FZ probe | xbyak's util header rejects unknown OSes; A57 has no LSE, so force it off |
| `offsetof(PPCContext, r[guest_reg])` → base offset + index | GCC rejects a non-constant array index in `offsetof`; Clang accepted it |
| `_horizon` platform suffix + NintendoSwitch branch in `xe_platform_sources` | clean insertion point for future `*_horizon.cc` files |

### `patches/xbyak-aarch64/0001-horizon-port.patch`

| Change | Why |
| --- | --- |
| Do not enable/use the mmap allocator on `__SWITCH__`; do not include `<sys/mman.h>` | newlib has no mmap; Edge supplies its own `XbyakA64Allocator` and `useProtect()` is false |
| `protect()` early-out on `__SWITCH__` | `PROT_*` constants are unavailable; JIT permissions are owned by libnx `jitCreate` |

### `patches/xenia-edge/0002-a64-code-cache-virtual-flush.patch`

| Change | Why |
| --- | --- |
| Make `A64CodeCache::FlushCodeRange` virtual | `CodeCacheBase` dispatches the hook through `A64CodeCache` (CRTP), so a Horizon override was never called and patches kept stale instructions at the RX alias. The code cache probe caught this; see `docs/PLATFORM.md` slice 5. |

### `patches/xenia-edge/0003-horizon-jit-trampolines.patch`

| Change | Why |
| --- | --- |
| `xe::memory::CreateJitBuffer`/`DestroyJitBuffer` declarations under `XE_PLATFORM_HORIZON` | Guest trampolines need separate writable and executable views, not one RWX block |
| `A64Backend` keeps a separate trampoline execute base and JIT handle | `CreateGuestTrampoline` writes through RW, flushes both ranges, and stores the RX address in the indirection table |
| Horizon skips the fixed-address trampoline scan | The scan only exists to get fast indirection below 4 GiB; Horizon always uses encoded indirection |

### `patches/xenia-edge/0004-gcc16-kernel-version.patch`

| Change | Why |
| --- | --- |
| Replace `KernelVersion`'s anonymous union with four `be<uint16_t>` fields | GCC 16 rejects non-trivial `be<>` members in an anonymous aggregate. The guest layout is unchanged (8 bytes). This unblocks compiling `xex_module.cc`; the source is still excluded from the archive until the kernel/Emulator symbols exist. |

### `patches/xenia-edge/0005-horizon-guest-page-table.patch`

| Change | Why |
| --- | --- |
| `Memory` exposes an optional non-contiguous 4 KiB page table and `TranslateHorizonPage` | Horizon cannot reserve the 4.5 GiB `membase` window; the platform page table resolves guest pages instead |
| `A64BackendContext` carries the table pointer; `A64Emitter` gains `guest_pt()` and `EmitPageTableLookup` | The JIT can emit `table[guest >> 12] + offset` for every guest access |
| `EmitGuestMemAccess`/`ComputeGuestHostAddress`/`EmitGuestMemAccessOffset` take the page-table path; saverest inlining and reserved loads use it too | All guest memory sequencing must agree on the mode. The path assumes each mapped range is host-contiguous across 4 KiB pages; cross-range accesses are not split yet. |

### `patches/xenia-edge/0006-horizon-page-table-memory.patch`

| Change | Why |
| --- | --- |
| `Memory::SetHorizonMemory` + `InitializeHorizon`; `CommitHostPages`/`ApplyHostProtect` call platform hooks; `TranslateRelative`/`TranslateVirtual` use the table | Makes Edge's heap allocator and loader work without the file mapping or host mprotect |
| `ThreadState` allocates the PPC context from the heap with one page of headroom | The fixed 0xE0000000-relative host reservation is impossible on Horizon; the A64 backend context still sits immediately before the PPCContext |
| Null-guard `SetMMIOExceptionRecordingCallback` | The Horizon memory mode has no MMIO handler yet |

### `patches/xenia-edge/0007-horizon-xex-loader-probe.patch`

| Change | Why |
| --- | --- |
| Skip `XexInfoCache::Init` when there is no `KernelState` | The loader probe parses an XEX before the kernel/Emulator exists; the cache is an optimization |

### `patches/xenia-edge/0008-horizon-stfs-timegm.patch`

| Change | Why |
| --- | --- |
| Declare `timegm` on Horizon in `vfs/devices/stfs_xbox.h` | STFS FAT timestamps are UTC and the inline decoder calls `timegm`; newlib has neither the declaration nor the function. `platform/src/libc_horizon.cc` supplies the implementation. |

### `patches/xenia-edge/0009-horizon-page-table-lookup-scratch.patch`

| Change | Why |
| --- | --- |
| `EmitPageTableLookup` uses x16 for the page index and x17 for the table pointer | The inline MMIO check keeps the guest address in w17; using w17 as the index made a store/load address `(address >> 12)` instead of `address`. Found by `nxbox-ppcsuite`'s store test. |

### `patches/xenia-edge/0010-horizon-null-mmio-lookup.patch`

| Change | Why |
| --- | --- |
| `Memory::LookupVirtualMappedRange` returns null when no MMIO handler is installed | The constant-propagation pass calls it for constant store addresses; Horizon has no resumable fault handler, so `mmio_handler_` is null and the old code crashed while compiling the first store. |

### `patches/xenia-edge/0011-horizon-kernel-lite.patch`

| Change | Why |
| --- | --- |
| Horizon-only `KernelState(Memory*, cpu::Processor*, vfs::VirtualFileSystem*)` under `XENIA_HORIZON_KERNEL_LITE` | The full constructor needs an `Emulator`, XAM, the guest scheduler, SMC and NUI. The loader slice has real memory, processor and VFS but no product Emulator. |
| Lite constructor/destructor and `InitializeKernelGuestGlobals` create only the guest globals, the module list and the idle/system process blocks | The kernel object trampolines, RTL loader lock and timestamp timer need xboxkrnl/XAM; a no-delete `unique_ptr` alias stops the lite build referencing subsystem destructors it never constructs. |
| `FinishLoadingUserModule` skips the Emulator patcher, image dump and DLL attach path in lite mode | Those are product/XAM behavior; `LoadContinue` and the module registration are the kernel loader part this slice verifies. |
| Loaded-module list uses explicit guest pointers; `LoadUserModule` handles an empty module list | `Memory::HostToGuestVirtual` has no page-table reverse mapping yet. The old relative-name path dereferenced `user_modules_.cbegin()` when the first module was loaded. |
| `XexModule::Precompile` returns early in lite mode; info cache requires `kernel_state_->emulator()` | `FindSaveRest`/`SearchAligned` translates the exclusive end of the image, which can be the first unmapped page in page-table memory. Precompilation is an optimization; the lite loader compiles on demand. |

### `patches/xenia-edge/0012-horizon-content-manager-lite.patch`

| Change | Why |
| --- | --- |
| `FindLibraryTitle` returns nothing in the `XENIA_HORIZON_KERNEL_LITE` build | `ContentManager` otherwise reaches `Emulator::LibraryTitles()` and `indie_package()` for game-library records. The loader-only kernel has no `Emulator`; installed packages resolve from the content root instead. |

### `patches/xenia-edge/0013-horizon-page-table-bias.patch`

| Change | Why |
| --- | --- |
| `A64Emitter::EmitPageTableLookup` subtracts the guest page base after masking the entry flags | The access sites add the full zero-extended guest address to `x16`, so `x16` must be a page bias. Leaving it as the host page base made guest loads read `host_base + guest_address`; a host-written page was invisible while a guest store/load round-trip still passed. Found by `nxbox-xamlaunchtest`. |

### `patches/xenia-edge/0014-horizon-kernel-module-lite.patch`

| Change | Why |
| --- | --- |
| `KernelModule` uses `kernel_state->memory()`/`processor()`/`processor()->export_resolver()` in the lite build | The reduced `xam.xex` launch-data module needs the real kernel module/trampoline path, but the full constructor dereferences the missing `Emulator`. Non-lite builds keep the original path. |

### `patches/xenia-edge/0015-horizon-guest-thread-lite.patch`

| Change | Why |
| --- | --- |
| `XThread` runs the lite thread on a host thread in the slice-18 stopgap; `Resume` starts it and `Exit` returns to the host wrapper after recording the KTHREAD exit | The first real guest thread must be Edge's `XThread`; slice 18 did not yet have the scheduler. Patch 0016 replaces this stopgap with the real `GuestScheduler`. |
| Lite stack allocation uses the 0x30000000-0x38000000 heap region; `FreeStack` releases it through the heap | `MmCreateKernelStack`/`MmDeleteKernelStack` live in the unbuilt xboxkrnl module |
| `InitializeGuestObject` uses the known KTHREAD guest address and links the process thread list without a spinlock | Page-table memory has no host-to-guest reverse lookup; the one-thread slice has no lock contention |
| `PPCContext` carries `horizon_page_table`; `TranslateVirtual` resolves through it | Kernel helpers used `virtual_membase + guest`, which dereferenced the guest address as a host pointer in page-table mode. The first failure was the title-process thread list write. |
| `KernelState::LaunchModule`/`SetExecutableModule`/`OnThreadExecute`/`OnThreadExit` skip XAM, boot animation, dispatch worker and DLL attach in lite mode | Those paths need the full kernel/XAM/APC surface; the real `XThread` launch does not |
| `KernelState::InitializeProcess` derives idle/title/system process guest addresses from `KernelGuestGlobals` | `HostToGuestVirtual` has no page-table reverse mapping and the legacy subtraction of the null membase returns a bogus low 32-bit host address |

### `patches/xenia-edge/0016-horizon-guest-scheduler-lite.patch`

| Change | Why |
| --- | --- |
| Lite `KernelState` constructs Edge's real `GuestScheduler`; the lite destructor shuts it down and deletes it before the object table is reset | Guest threads now run on scheduler fibers; the scheduler is a real subsystem, not a test double |
| Lite `XThread::Create` uses the scheduler fiber path for guest threads; `Resume` readies the fiber; `SetActiveCpu` migrates queued fibers | Replaces the slice-18 host-thread stopgap so multiple guest threads run cooperatively |
| Lite `XThread::Exit` records the KTHREAD exit, signals the fiber exit event, calls `NotifyThreadExited` and yields to the dispatcher | The scheduler owns fiber reclamation; returning to the fiber entry would abort. The exit event keeps thread-object waits working. |
| `XObject::Wait`'s kernel-APC call is compiled out of the lite path | APC delivery is not implemented yet; nothing queues a kernel APC, so the path is unreachable |
| `kernel_flags.cc` and `guest_scheduler.cc` join `nxbox-kernel-lite` | The scheduler needs its cvar and its real dispatch implementation |
| `platform/src/profiling_horizon.cc` adds no-op `CreateThreadLog`/`SwapThreadLog`/`RetireThreadLog` | Edge's scheduler installs a per-fiber profiler log; Horizon profiling remains disabled |

## Failure table (what broke and why)

| # | Failure | Kind | Resolution | Status |
| --- | --- | --- | --- | --- |
| 1 | `third_party/SPIRV-Tools` and `glslang` missing at configure | monolithic third-party tree | minimal third-party path | patched |
| 2 | `platform.h: #error Unsupported target OS` | OS detection | `XE_PLATFORM_HORIZON` for `__SWITCH__` | patched |
| 3 | `__isb` not declared | newlib/ACLE | inline `isb` on Horizon | patched |
| 4 | `std::quick_exit` not a member | newlib | `std::_Exit` on Horizon | patched |
| 5 | microprofile `MP_TICK` / `MP_BREAK` / `MP_STRCASECMP` undefined | vendored profiler has no Horizon branch | exclude `profiling.cc` (profiler is OFF anyway) | excluded |
| 6 | `threading_fiber.cc: sys/mman.h` | POSIX fiber implementation | exclude; fibers are a platform-service port (#9) | excluded |
| 7 | `embedded_bundle.cc: zlib-ng.h` | generated header needs zlib-ng's configure | exclude; asset embedding not needed for the core | excluded |
| 8 | xbyak_aarch64 `sys/mman.h`, `mprotect`, `PROT_*` | assembler's optional mmap allocator | Horizon guards (patch) | patched |
| 9 | xbyak `xbyak_aarch64_util.h: #error "Unsupported OS"` | CPU feature probe | skip probe on Horizon; LSE off | patched |
| 10 | `offsetof(PPCContext, r[guest_reg])` not constant | GCC vs Clang extension | arithmetic offset | patched |
| 11 | `kernel_state.h`: `be<uint16_t>` member in anonymous aggregate | GCC 16 rejects non-trivial members | four `be<uint16_t>` fields, same 8-byte guest layout (patch 0004) | fixed |
| 12 | `xex_module.cc` includes `emulator.h` → kernel/APU/GPU headers | layering | source now compiles for Horizon; still excluded from the archive until the kernel/Emulator symbols exist (M5) | open (M5) |
| 13 | `stfs_xbox.h: timegm was not declared` / no `timegm` in newlib | POSIX UTC conversion | declare on Horizon (patch 0008) + supply it in `platform/src/libc_horizon.cc` | fixed |
| 14 | guest store used `(address >> 12)` after page-table lookup | `w17` scratch collision with the inline MMIO check | use x16/x17 reservation (patch 0009) | fixed |
| 15 | compile-time crash in `LookupVirtualMappedRange` on the first constant store | null MMIO handler on Horizon | null guard (patch 0010) | fixed |
| 16 | `KernelState::LoadUserModule` dereferenced `user_modules_.cbegin()` on the first module | the relative-path branch assumed an executable was already loaded | empty-list guard in patch 0011; pass full guest paths | fixed |
| 17 | null write in `RegisterModule`/`XeInsertTailList` | `HostToGuestVirtual` returns 0 in page-table mode | initialize/append the list with explicit guest pointers (patch 0011) | fixed |
| 18 | fault in `XexModule::Precompile`/`SearchAligned` | the scan translates the exclusive end address, which can be unmapped in page-table memory | skip precompile in the loader-only build (patch 0011); page-aware scan is next | open |
| 19 | unresolved `lzxd_*`, `cvars::dump_xex`, `cvars::allow_plugins`, `UserSetting`, `XThread::GetCurrentThreadHandle` in the reduced kernel link | those objects live in emulator/plugin/mspack/thread modules not built yet | loader-only LZX/cvar/XThread stubs plus real `user_data.cc`/`user_settings.cc`; the kernel state/module path itself is real | expected for this slice |
| 20 | `ContentManager::FindLibraryTitle` dereferenced a null `Emulator` when resolving a package | the game-library lookup assumes the full product; the lite kernel has no UI/library | return nothing in the lite build (patch 0012); content-root packages still resolve | fixed |
| 21 | guest loads from a host-written page returned zero; store/load round-trips still passed | `EmitPageTableLookup` left the host page base in `x16`, but access sites add the full guest address | subtract `address & ~0xFFF` to form the page bias (patch 0013); all PPC/loader/content probes re-run green | fixed |
| 22 | title-process thread list write faulted at 0x3000018C during `LaunchModule` | `PPCContext::TranslateVirtual` still used the null contiguous membase, so kernel helpers treated a guest address as a host pointer | carry `horizon_page_table` in `PPCContext` (patch 0015); `InitializeProcess` derives global-block process addresses directly | fixed |

## What this proves / does not prove

Proven:

- Edge's portable base (logging, filesystem abstraction, cvars, strings,
  threading interfaces, memory bookkeeping) and the PPC CPU core + a64 backend
  are accepted by GCC 16 for `aarch64-none-elf` with libnx headers.
- Edge's STFS/SVOD content devices, `VirtualFileSystem`, host path device,
  `indie_game.cc`, and pugixml compile into `nxbox-vfs`;
  `nxbox-stfstest` mounts the target GOD payload and a host directory through
  the VFS and reads both under Ryubing.
- The multi-instruction PPC suite (`nxbox-ppcsuite`) runs eight functions
  covering ALU, shifts, multiplies, loops, branches, calls, stores/loads and
  rotates; it passes under Ryubing after patches 0009 and 0010.
- The real `KernelState`/`UserModule` loader path links and runs: `nxbox-kerneltest`
  loads a generated XEX from `sdmc:\nxbox\thread-test.xex` through the VFS,
  `KernelState::LoadUserModule` and `FinishLoadingUserModule`, then launches it
  through `KernelState::LaunchModule` on a real `XThread`. The guest entry writes
  marker 42, returns 42 in `r3`, and the thread reaches
  `KTHREAD_STATE_TERMINATED` under Ryubing (`failures: 0`). Slice 19B moved
  this thread onto Edge's real `GuestScheduler` fiber path.
- `nxbox-threadschedtest` runs a synthetic XEX on the real main `XThread`. The
  guest imports `ExCreateThread` (0x0D) and `KeWaitForSingleObject` (0xB0) from
  a reduced `xboxkrnl.exe` module, creates a second real `XThread`, waits on
  its KTHREAD, and both threads exit with `KTHREAD_STATE_TERMINATED` and exit
  status 42. The probe checks the worker marker, both KTHREAD bodies, both
  guest `r3` values and that `GuestScheduler` dispatched each fiber; it never
  calls `ResolveFunction` or `Function::Call`. `failures: 0` under Ryubing.
  APC delivery, DllMain notifications and APC-driven waits are still absent.
- `nxbox-launchertest` builds the real `ContentManager` and `system_manifest`
  code: it mounts the staged GOD package as `GAME:`, resolves `GameInfo.xml`
  and the managed `.exe` through the VFS, round-trips the 0x34 launch record,
  and resolves/loads a synthetic `xna_titlelauncher.xex` through a read-only
  sysext host mount. All checks pass under Ryubing.
- `nxbox-xamlaunchtest` imports `XamLoaderGetLaunchDataSize` and
  `XamLoaderGetLaunchData` from a reduced `xam.xex` module through the real
  `XexModule` import path, receives the 0x34-byte record, and returns
  `0xcafebabe`. It also found and fixed the page-table address-bias bug
  (patch 0013). The full XAM module, the real launcher and the managed runtime
  are still missing.
- deko3d and UAM link for Horizon; `nxbox-gputest` clears and draws a
  DKSH-shaded triangle on a swapchain under Ryubing.
- No ARMv8.1+ instructions are required by the C++ side; the JIT's LSE path is
  compiled out at runtime on Horizon.

Not proven:

- **The full backend/kernel link.** `nxbox-codecachetest` links and runs
  `libxenia-base` plus Edge's `A64CodeCache` on libnx JIT memory, and the thread
  probe exercises the platform layer. The rest of the a64 backend still needs
  guest-trampoline JIT memory and an exception-handler stub before a Processor
  can be created (see `docs/PLATFORM.md`).
- PPC test execution (#5). JIT code placement itself is now covered by
  `nxbox-codecachetest` under Ryubing (#4).
- Release timings and memory margin on hardware. Both configurations compile,
  but the only runtime numbers are emulator numbers.
- Archive size hygiene. `-g` is kept in Release; whether the final NRO can be
  stripped enough to fit next to a 512 MiB guest is unmeasured.

## Next steps

1. Add the remaining object-code dependencies when a consumer needs them:
   mspack LZX, capstone, zlib-ng (configure step). `fmt` is header-only,
   mbedtls AES/SHA1 is built by `nxbox-mbedtls`, and the xbyak_aarch64 object
   code is built by `platform/` already.
2. Grow `nxbox-kernel-lite` into the M5 kernel: more xboxkrnl exports
   (wait-by-handle, events, APC queues), DllMain notifications and the full XAM
   surface so the real `xna_titlelauncher.xex` can load from the user's sysext
   files. Quantify the scheduler's fiber-switch, polling and 1 ms quantum cost
   on A57. Fix `SearchAligned`/`Precompile` and `HostToGuestVirtual` for the
   page table before enabling precompilation and general guest object bodies.
3. Re-run this build in CI (Linux runner + devkitPro) once the patch set is
   stable, to catch GCC/devkitPro drift. The patch series is now sixteen Edge
   patches plus the nested xbyak patch.

## Reproduction notes

Verified from a fresh clone: `git clone` + `git submodule update --init
--depth 1` + `tools/build-horizon.sh` (Debug) produces the same three archives,
confirming the committed patch set is complete and the CRLF fallback works.

- The build script requires `DEVKITPRO` to point at a devkitPro install with
  `switch-cmake`.
- On Windows/MSYS2, run it from an MSYS2 shell with the devkitPro repository
  configured; `pacman -Q devkitA64 libnx switch-cmake` should report the
  versions above.
- The nested xbyak_aarch64 patch is applied inside
  `external/xenia-edge/third_party/xbyak_aarch64`; `git status` in the
  superproject will show the submodule as dirty while patches are applied.

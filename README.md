# NXBOX

> Experimental, speed-first Xbox 360 emulator research for the Nintendo Switch 1 family (Tegra X1, Horizon OS).

**Status: feasibility research. This is not a playable emulator.**

NXBOX investigates whether an Xbox 360 emulator can run at playable speed as a native homebrew application on the Switch. The guiding rule is **speed over accuracy**: when a faster approach and a more faithful approach conflict, NXBOX takes the faster one and keeps accuracy as an optional setting where that is cheap to do.

The project is evidence-driven, and the first question it must answer is performance. Porting work starts only after the Switch's CPU has been measured running real translated Xbox 360 code.

## Design philosophy: speed first

- **Frames beat fidelity.** Accuracy features that cost frame time must be optional (config or per-game), never mandatory.
- **Reuse before rewrite.** Xenia Edge already has an AArch64 CPU backend, a portable GPU abstraction, a kernel/loader, and test suites. Port and tune it; do not rebuild subsystems from scratch.
- **Hacks are welcome when they are honest.** Speed hacks, per-game patches, lowered internal resolution, frame skip, relaxed floating-point/FPSCR handling, and approximate texture invalidation are all in scope. Each one must be documented, switchable, and measured.
- **No synchronous stalls on hot paths.** Avoid page faults in hot loops, synchronous shader compilation on the emulation thread, and full-frame GPU readbacks where an approximation works.
- **Measure everything that touches a hot path.** A change that affects CPU, memory, GPU, or threading comes with before/after numbers on real hardware, or is explicitly labeled "not measured".

## Project direction

- **Target hardware:** Switch 1 family / Tegra X1. Original (Erista) units are the baseline; Mariko units (V2, Lite, OLED) are supported and are the expected best-performance target. CPU/GPU/memory overclocking via community tools is supported, and every benchmark records the clocks used.
- **Application:** native NRO launched in full-RAM mode (title override). Applet mode only provides a few hundred MB and is not a supported configuration. A custom-NPDM build may be added later to access core 3 (see below).
- **Emulation core:** [Xenia Edge](https://github.com/has207/xenia-edge), pinned to an exact commit in the `external/xenia-edge` submodule. [Upstream Xenia](https://github.com/xenia-project/xenia) and [Xenia Canary](https://github.com/xenia-canary/xenia-canary) are references, not the base.
- **CPU backend:** Xenia Edge's existing AArch64 JIT (`src/xenia/cpu/backend/a64`), ported to Horizon's JIT memory model (libnx `jit.h`). Writing a new PPC JIT is a non-goal.
- **Graphics backend:** native [deko3d](https://github.com/devkitPro/deko3d), not Vulkan/NVK. Candidate shader path: Xenos microcode → SPIR-V (Xenia's existing translator) → GLSL (SPIRV-Cross) → [UAM](https://github.com/devkitPro/uam) → DKSH, with asynchronous compilation and persistent caches.
- **Render targets / eDRAM:** Xenia's fast host-render-target approach. The pixel-accurate eDRAM path (fragment shader interlock / ROV style) is a non-goal for performance reasons.
- **Platform layer:** [libnx](https://github.com/switchbrew/libnx) and [devkitA64](https://github.com/devkitPro/devkitA64).

### CPU budget

The Xbox 360 runs 6 hardware threads (3 cores × 2 SMT at 3.2 GHz). A homebrew NRO launched through hbloader can only use cores 0–2: hbloader's NPDM limits the core mask to 0–2 and thread priorities to 28–59, and Atmosphère keeps that core mask for title override. Core 3 is shared with the OS and sysmodules at the lowest preemptive priority, so even with a custom NPDM it is a best-effort helper core for latency-tolerant work (async shader compilation, texture conversion, cache writes, logging), never for guest CPU threads or the GPU command processor.

## Critical feasibility risks

1. **Raw performance on Tegra X1.** Guest code must be translated and executed fast enough on 3 Cortex-A57 cores. This is the first go/no-go gate and is measured before any Horizon port (see M0).
2. **Guest memory layout and faults on Horizon.** Xenia maps one large shared-memory object into several views (the 512 MiB physical memory is mirrored at 0xA0000000, 0xC0000000, and 0xE0000000) and uses access-violation handlers for MMIO and write-watching. Horizon has no `mmap`/`memfd`. Whether aliasing is possible decides between fastmem and a software page table; fault cost decides how MMIO and texture invalidation are done. See [docs/GUEST_MEMORY.md](docs/GUEST_MEMORY.md).
3. **Shader path and compile stutter.** Xenos shaders must reach native Maxwell DKSH, and compiling on an A57 is slow. Async compilation (skip the draw until the shader is ready) and persistent caches are required, not optional.
4. **Thread and core budget.** 6 guest hardware threads must be scheduled on 3 usable cores without spin-wait collapse.
5. **Memory and bandwidth.** 512 MiB guest RAM plus code cache, textures, and shadow copies must fit in full-RAM mode, and the GPU shares ~25.6 GB/s of LPDDR4 with the CPU.
6. **Horizon portability.** Threads, synchronization, timers, filesystem, audio (including XMA decode), HID, display, and lifecycle must be adapted without desktop POSIX/Win32 assumptions.

## Roadmap

| Milestone | Exit evidence |
|---|---|
| M0 — Speed gate and source audit | Xenia Edge ARM64 benchmarked on Switch hardware under L4T Linux (null GPU), with clocks recorded; pinned Edge commit and port map; go/no-go report |
| M1 — Native shell | Reproducible full-RAM NRO with logging, config, input, clock/hardware detection, clean lifecycle |
| M2 — CPU and memory on Horizon | Edge's a64 backend running Xenia's PPC test suite on physical Switch; guest memory strategy chosen with measured cost |
| M3 — Graphics | deko3d baseline, Xenos→DKSH path with async compile and cache, deko3d backend replaying captured GPU traces with frame-time numbers |
| M4 — Platform services | Threading/affinity, timing, filesystem, audio, and HID validated on hardware; core-3 experiment documented |
| M5 — Core bring-up | Edge's loader and kernel boot on Horizon with the null GPU; CPU-only speed compared against the M0 gate |
| M6 — First frame | Guest-generated frame through the deko3d backend, end to end |
| M7 — Performance and compatibility | Real-game benchmark reports, per-game configs/hacks, regression tracking, honest results |

See [docs/ROADMAP.md](docs/ROADMAP.md) and [docs/RESEARCH.md](docs/RESEARCH.md) for detailed plans.

## Development status

The emulator is not bootable yet, but runnable Horizon NROs now cover the platform layer, translated PPC execution, XEX loading, STFS/GOD content access and a deko3d baseline. The **M0 speed gate** remains open: build Xenia Edge for ARM64 Linux, run it with the null GPU backend on a Switch booted into L4T Linux, and measure CPU-side speed on a target tier of titles at stock and overclocked clocks. L4T is a measurement rig only; the product remains a native Horizon NRO.

The M0 source audit is done: [docs/AUDIT_EDGE.md](docs/AUDIT_EDGE.md) (subsystems, JIT, memory, GPU, build), [docs/HORIZON_COMPAT.md](docs/HORIZON_COMPAT.md) (Horizon API matrix ordered by speed impact), and [docs/LICENSES.md](docs/LICENSES.md) (pinned dependency SHAs and licenses). Two findings shape the next steps: no libnx API appears to give an NRO general-purpose guest-memory aliasing, and no user-mode resumable fault handler exists, so the port must plan for a software TLB and fault-free MMIO unless a hardware probe in issue #15 proves otherwise.

The portable core now cross-compiles for Horizon: `xenia-base`, `xenia-cpu` and the a64 backend build with devkitA64/GCC 16 as static archives (`tools/build-horizon.sh`, [docs/BUILD_HORIZON.md](docs/BUILD_HORIZON.md)). The platform layer links `xenia-base` and the A64 code cache into runnable NROs; the real `xex_module.cc` loads and runs a generated XEX through the page-table backend. It stays out of the default archive until the kernel/Emulator symbols exist, and the kernel/XAM chain is still the main M5 blocker (#11).

A native M1 shell NRO also builds ([docs/SHELL.md](docs/SHELL.md)): it detects full-RAM vs applet mode, logs the Erista/Mariko model, firmware and CPU/GPU/memory clocks, polls HID, and writes to `sdmc:/nxbox/nxbox.log`. It is build-verified and emulator-smoke-tested under Ryubing with real firmware; it has not run on hardware yet.

The Horizon platform layer has started ([docs/PLATFORM.md](docs/PLATFORM.md)): `platform/` provides `xe::Clock`, heap `xe::memory`, debugging/file wrappers, a full `xe::threading` layer including fibers, Edge's `A64CodeCache` on libnx `jitCreate` (1 GiB code buffer, encoded indirection, write/execute aliases), `A64Backend` guest trampolines on a second JIT buffer, and a page-table guest memory backend that resolves every guest access without a contiguous 4.5 GiB window. A synthetic PPC function, a generated XEX and an eight-function PPC suite (ALU, branches, calls, load/store, rotate) execute correctly through the A64 backend under Ryubing; the suite found and fixed a page-table scratch collision and a null MMIO lookup in the compiler path. The XEX loader now uses real mbedtls AES-CBC/SHA-1 with known-answer checks (mspack LZX is still a stub). A deko3d device/swapchain probe now presents 60 frames of a UAM/DKSH-shaded triangle under Ryubing; Xenos commands and the guest shader translator are still ahead. Edge's STFS device now mounts the target GOD package at `\Device\Content\...` through `VirtualFileSystem`, reads `GameInfo.xml`, discovers the package from a GOD directory, parses `GameInfo.bin`, inspects the managed PE32 executable and builds the XNA launch data under Ryubing; host directories also mount through the same VFS. The first real kernel slice is also up: `nxbox-kerneltest` constructs Edge's real `KernelState`/`UserModule` on a reduced loader path, resolves `sdmc:\nxbox\thread-test.xex` through the VFS, loads it with `KernelState::LoadUserModule`, finishes it, and launches it through `KernelState::LaunchModule` on a real `XThread`. The guest entry runs on that thread, writes 42 to a guest data page, returns 42 in `r3`, and exits to `KTHREAD_STATE_TERMINATED` (`failures = 0` under Ryubing). That slice ran one real guest main thread on its own host thread; the next slice replaced that stopgap with the real `GuestScheduler`. `nxbox-launchertest` goes one step further: it constructs Edge's real `ContentManager`, finds and mounts the staged GOD package through the VFS, round-trips the 0x34 XNA launch record, resolves `xna_titlelauncher.xex` through a read-only sysext host mount plus `system.manifest`, and loads/executes a synthetic launcher XEX through the same kernel path (`r3 = 42`, `failures = 0` under Ryubing). `nxbox-xamlaunchtest` then loads a guest XEX that imports `XamLoaderGetLaunchDataSize`/`XamLoaderGetLaunchData` from a reduced `xam.xex` launch-data module, receives the 0x34 record, and returns `0xcafebabe` (`failures = 0`). That probe also exposed a real page-table bug: the A64 page-table access path added the full guest address to the host page base instead of a page bias, so host-written data was invisible to guest loads; the round-trip store/load test had masked it. Patch 0013 fixes the bias, and the PPC suite, XEX, kernel and launcher probes all still pass. Slice 19B then put Edge's real `GuestScheduler` behind that path: a synthetic `multithread-test.xex` calls a reduced `xboxkrnl.exe` `ExCreateThread`/`KeWaitForSingleObject` surface, creates a second real `XThread`, and both fibers run and exit with KTHREAD exit status 42 (`nxbox-threadschedtest`, `failures = 0` under Ryubing). The existing kernel, XAM launch-data, launcher, XEX and PPC-suite probes were re-run against the new scheduler path and still pass. The real `xna_titlelauncher.xex` is not staged (the `sysext` folder on the test SD card contains the synthetic `test.xex`, same SHA-256), so primary slice 19 could not start. The full guest scheduler policy/APCs/DllMain notifications, full XAM, the full xboxkrnl module, the managed-XNA executable path and a GPU backend are still missing. The package is still a managed XNA title, so booting it needs the user's real `xna_titlelauncher.xex` and sysext files plus the kernel/XAM chain and a GPU backend. File-backed guest views remain honest failures until the guest-memory strategy (#15) is measured.

### Initial target tier

Xbox Live Arcade, indie, and XNA titles first. Large retail 3D games are a stretch goal and must not drive early design decisions.

## Contribution workflow

1. Read `AGENTS.md`, the relevant roadmap section, and the issue.
2. Pick a bounded experiment with explicit acceptance criteria and an expected speed impact.
3. Inspect upstream source at a pinned commit; record exact files, APIs, commit SHA, and license before adapting code.
4. Prefer porting and tuning Xenia Edge code over new implementations.
5. Report measurements with hardware model (Erista/Mariko), CPU/GPU/memory clocks, firmware, and toolchain versions. Record negative results; failed experiments are useful evidence.
6. Distinguish implemented, host-tested, L4T-tested, and physical-Switch-Horizon-tested status.
7. Update architecture notes and issue checklists with verified outcomes only.

## Research starting points

- [Xenia Edge](https://github.com/has207/xenia-edge), [Xenia Canary](https://github.com/xenia-canary/xenia-canary), and [upstream Xenia](https://github.com/xenia-project/xenia)
- [Xenia GPU documentation](https://github.com/xenia-project/xenia/blob/master/docs/gpu.md)
- [deko3d](https://github.com/devkitPro/deko3d), [UAM](https://github.com/devkitPro/uam), and [SPIRV-Cross](https://github.com/KhronosGroup/SPIRV-Cross)
- [libnx](https://github.com/switchbrew/libnx), [devkitA64](https://github.com/devkitPro/devkitA64), and [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere)
- [Xenon](https://github.com/xenon-emu/xenon), [Dolphin](https://github.com/dolphin-emu/dolphin), and [Ptolemy](https://github.com/dadanobel/ptolemy)
- [XenoForge](https://gh.poscat.moe/ShiromiyaG/XenoForge) and [XenosWorks](https://github.com/xenosworks)

Treat every project's maturity, license, and technical relevance as something to verify before borrowing code. Dolphin is useful for PPC JIT, fastmem/backpatching, and shader-cache strategy, but its GPU is not Xenos. Ptolemy's ATI R300 path is not a drop-in Xenos solution.

## Scope and legal notes

NXBOX does not promise commercial-game compatibility, playable performance, online functionality, or a release timeline. Performance and compatibility claims require reproducible evidence.

Benchmarks may use games the tester legally owns and dumped themselves. Publish results (title, title ID, version, settings, clocks, numbers), never the game files. GPU traces captured from games contain game data and must stay private. Do not distribute copyrighted game files, firmware, console keys, proprietary SDK files, or user dumps. Respect applicable law and upstream licenses.

NXBOX is **BSD-3-Clause**; see [LICENSE](LICENSE). Code derived from Xenia Edge keeps its original BSD-3-Clause notices. Third-party dependencies keep their own licenses and notices; the pinned inventory is in [docs/LICENSES.md](docs/LICENSES.md).

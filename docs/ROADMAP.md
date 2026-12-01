# NXBOX roadmap

This roadmap is speed-first and evidence-driven. Performance is measured first, not last. A milestone is not complete because code compiles on a desktop; target-specific claims require tests on Switch hardware, with hardware model and clocks recorded.

## M0 — Speed gate and source audit
- Pin a Xenia Edge commit and map its subsystems: a64 CPU backend, guest memory views, exception handling, kernel/loader, GPU abstraction (with the Metal backend as the porting template), shader translator, trace tools, audio, input, filesystem.
- Inventory dependencies, platform APIs, compiler assumptions, and licenses; build a Horizon compatibility matrix prioritized by speed impact.
- **Speed gate:** build Xenia Edge for ARM64 Linux, boot a Switch into L4T Linux, and run the target tier with the null GPU backend. Record CPU-side speed (guest frame/vblank rate or equivalent) at stock and overclocked clocks, on Erista and on Mariko if available.
**Exit:** go/no-go report with numbers, the pinned Edge commit, port map, license inventory, and the chosen target tier. If even the target tier cannot approach full speed CPU-side at the highest supported overclock, re-scope (target tier, Mariko-only, or stop) before writing Horizon code.

## M1 — Native Horizon shell
- Set up devkitPro/devkitA64 and libnx.
- Build and launch a minimal NRO in full-RAM mode (title override); warn and exit cleanly in applet mode.
- Add logging, configuration, input polling, clean shutdown, crash diagnostics, and detection/logging of hardware type (Erista/Mariko) and current CPU/GPU/memory clocks.
**Exit:** reproducible NRO build and stable lifecycle on physical Switch, with hardware and clock info in every log.

## M2 — CPU and memory on Horizon
- One-day spike: libnx JIT buffers (`jit.h`), dual RW/RX mapping, cache maintenance, transition cost.
- Port Edge's code cache (separate write and execute bases) onto Horizon JIT memory.
- Decide the guest memory strategy: alias the 512 MiB physical mirrors with Horizon memory SVCs if possible, otherwise use Edge's software translation (`guest_tlb`) or fastpath + backpatch. Measure each option.
- Measure fault-handling cost on Horizon and choose MMIO and write-watch strategies that keep faults off hot paths.
- Run Xenia's PPC test suite (`xenia-cpu-ppc-tests`) on physical Switch; audit and gate any instructions newer than ARMv8.0 (Cortex-A57 has no LSE).
**Exit:** PPC tests passing on hardware, chosen memory strategy with measured cost, documented limitations.

## M3 — Graphics
- Standalone deko3d proof: triangle, texture, render target, present, frame timing.
- Xenos shader path: Xenos microcode → SPIR-V (Xenia) → GLSL (SPIRV-Cross) → UAM → DKSH. Measure compile time on device; implement async compilation with draw skipping and a persistent cache keyed by guest shader hash. Evaluate building UAM into the NRO versus generating caches offline on a PC.
- eDRAM/render targets: implement Xenia's host-render-target approach; add internal resolution scaling (including below 1x) and resolve-copy shortcuts.
- deko3d GPU backend: port Edge's command processor, shared memory, texture cache, render-target cache, and primitive processor, using the Metal backend as a template. Validate and benchmark by replaying GPU traces captured with Xenia on PC.
**Exit:** deko3d backend replaying a captured trace on Switch with frame-time numbers, plus the shader cache and async compile path working. This is a critical gate.

## M4 — Horizon platform services
- Threading: map 6 guest hardware threads onto cores 0–2; affinity, priorities, spin-wait avoidance, timing.
- Filesystem, HID, audio (including XMA decode), display, lifecycle.
- Core-3 experiment: custom-NPDM build versus hbloader NRO; measure how much core-3 time is actually available.
- Implement only adapters required by Xenia Edge.
**Exit:** isolated tests for each required service on target hardware, with measurements.

## M5 — Core bring-up on Horizon
- Boot Xenia Edge's loader and kernel on Horizon with the null GPU backend.
- Smoke-test with legally distributable test executables, then with user-owned titles from the target tier.
- Compare CPU-only speed against the M0 L4T numbers to quantify Horizon-specific overhead.
**Exit:** target-tier titles reach game code on Horizon; CPU-only speed report.

## M6 — First frame
- Integrate the a64 CPU backend, memory strategy, platform services, and deko3d backend.
- Produce guest-generated frames from a target-tier title.
**Exit:** repeatable end-to-end run on physical Switch with logs, frame-time numbers, and known issues.

## M7 — Performance, compatibility, and stability
- Real-game benchmark procedure using tester-owned dumps; publish results, never game files.
- Per-game configs, speed hacks, and patches; profiling and regression tracking per title.
- Measure CPU, GPU, memory, bandwidth, thermals, frame pacing, and crashes.
**Exit:** reproducible benchmark and compatibility reports with hardware, clocks, settings, and known limitations.

## Decision gates
- **M0:** stop or re-scope if the target tier cannot approach full speed CPU-side on Switch hardware at the highest supported overclock.
- **M2:** if guest memory aliasing is impossible and software translation is too slow, re-scope before continuing.
- **M3:** stop or redesign if no Xenos→DKSH path with acceptable compile behavior can be demonstrated.
Record negative results rather than hiding them.

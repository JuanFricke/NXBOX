# Agent instructions

NXBOX is **speed-first**. When a faster approach and a more accurate approach conflict, choose the faster one and, where cheap, keep the accurate behavior behind a config option. Do not add accuracy work that costs frame time unless it is optional or fixes a game that is otherwise broken.

Before changing code:

1. Read `README.md`, the relevant section of `docs/ROADMAP.md`, `docs/RESEARCH.md`, and the linked issue.
2. Define one bounded experiment with an observable acceptance criterion and an expected speed impact.
3. Prefer porting and tuning Xenia Edge code over writing new subsystems. Pin every upstream dependency to an exact commit and record its license before adapting code.
4. Do not assume desktop POSIX, Win32, Vulkan, or Linux APIs are available on Horizon OS.
5. The product is a native NRO for the Switch 1 family. L4T Linux on Switch may be used only as a measurement rig (M0); never substitute it, or Android, for the product.
6. Use libnx/devkitA64 for the Horizon platform layer and deko3d for graphics.
7. Keep guest Xbox 360 behavior separate from host/Horizon implementation details.
8. Record measurements, negative results, hardware model (Erista/Mariko), CPU/GPU/memory clocks, firmware/toolchain versions, and reproduction steps.
9. Distinguish implemented, host-tested, L4T-tested, and physical-Switch-Horizon-tested results.
10. Never claim game compatibility or playable performance without reproducible evidence.

## Performance rules

- Any change to a hot path (JIT output, memory access, GPU command processing, shader/texture/render-target caches, threading) must include before/after numbers on real hardware, or be explicitly marked "not measured".
- No page faults in hot paths. Prefer explicit checks, backpatching, or hashing over fault-driven MMIO and write-watch where faults are frequent.
- No synchronous shader compilation on the emulation or GPU command thread. Compile asynchronously, skip the draw until ready, and cache results persistently.
- Use Xenia's host-render-target approach for eDRAM. The pixel-accurate interlock/ROV-style path is a non-goal.
- Speed hacks and per-game patches are welcome. Each must be documented, switchable, and measured.
- Guest CPU threads and the GPU command processor run on cores 0–2. Core 3 (only reachable with a custom NPDM) is for latency-tolerant background work only.
- Do not lower performance on Erista to gain a feature; Mariko and overclocked profiles may enable extra features.

## Critical gates

- **M0 speed gate:** measure Xenia Edge's ARM64 JIT on Switch hardware (L4T, null GPU) on the target tier before porting to Horizon.
- Port Edge's code cache to Horizon JIT memory (libnx `jit.h`) and run Xenia's PPC test suite on physical hardware.
- Choose a guest memory strategy (aliasing/fastmem vs software translation) based on measured cost.
- Demonstrate a Xenos guest shader → DKSH path with async compilation and caching. SPIR-V generation alone is not sufficient for deko3d.
- Audit memory, threading, synchronization, timing, filesystem, audio, HID, display, and lifecycle APIs.

## Definition of done

A task is complete only when its acceptance criteria are met, tests, measurements, and exact commands are recorded, limitations are documented, and relevant roadmap/architecture notes are updated. Do not add speculative scaffolding or empty directories without a concrete use.

# NXBOX

> Experimental Xbox 360 emulator research for the original Nintendo Switch (Horizon OS).

**Status: feasibility research. This is not a playable emulator.**

NXBOX investigates whether an Xbox 360 emulator can run as a native homebrew application on the original Nintendo Switch. The project is proof-of-concept driven: every major subsystem must be validated on the target before a broad port is attempted.

## Project direction

- **Target:** original Nintendo Switch / Tegra X1, native Horizon OS.
- **Application:** native NRO — not Linux-on-Switch or Android.
- **Candidate emulation core:** [Xenia Edge](https://github.com/has207/xenia-edge), compared against [upstream Xenia](https://github.com/xenia-project/xenia).
- **Platform layer:** [libnx](https://github.com/switchbrew/libnx) and [devkitA64](https://github.com/devkitPro/devkitA64).
- **Graphics backend:** native [deko3d](https://github.com/devkitPro/deko3d), not Vulkan/NVK.
- **Guest hardware:** Xbox 360 Xenon PowerPC CPU and Xenos unified-shader GPU.

These are research choices, not claims of compatibility. Xenia Edge's ARM64 JIT, host API assumptions, memory manager, threading model, and shader pipeline all require an explicit Horizon audit.

## Critical feasibility risks

1. **PPC JIT on Horizon:** validate executable memory, permission transitions, instruction-cache maintenance, address-space assumptions, fault handling, and code-cache lifetime.
2. **Xenos shaders to DKSH:** demonstrate a real guest shader → intermediate representation → native Maxwell DKSH path. SPIR-V output alone does not solve this.
3. **Horizon portability:** audit memory, threads, synchronization, timers, filesystem, audio, HID, display, and lifecycle APIs; do not assume desktop POSIX or Win32 behavior.
4. **Xenos eDRAM:** model the Xbox 360's 10 MiB eDRAM and render-target semantics rather than aliasing it to Switch GPU memory.
5. **Tegra X1 limits:** measure CPU/GPU throughput, bandwidth, RAM pressure, thermals, and storage before making performance claims.

## Roadmap

| Milestone | Exit evidence |
|---|---|
| M0 — Feasibility audit | Pinned source revisions, dependency/API matrix, license inventory, go/no-go report |
| M1 — Native shell | Reproducible NRO, logging, config, input, clean lifecycle |
| M2 — CPU and memory | Guest memory and PPC-to-AArch64 JIT tested on physical Switch |
| M3 — Graphics | deko3d baseline and demonstrated Xenos-shader-to-DKSH path |
| M4 — Platform services | Horizon threading, timing, filesystem, audio, and HID validated |
| M5 — Guest loading | Minimal legal XEX test reaches a controlled entry point |
| M6 — Integration | End-to-end guest test and guest-generated frame |
| M7 — Compatibility | Reproducible test corpus, diagnostics, profiling, honest results |

See [docs/ROADMAP.md](docs/ROADMAP.md) and [docs/RESEARCH.md](docs/RESEARCH.md) for detailed plans.

## Development status

There is no working emulator build yet. The first implementation milestone is a minimal native NRO built with devkitPro/libnx, launched on hardware, with reliable logging and clean exit behavior.

## Contribution workflow

1. Read `AGENTS.md`, the relevant roadmap section, and the issue.
2. Pick a bounded experiment with explicit acceptance criteria.
3. Inspect upstream source at a pinned commit; record exact files, APIs, commit SHA, and license before adapting code.
4. Prefer small, independently runnable experiments over speculative large ports.
5. Record negative results and measurements; failed experiments are useful evidence.
6. Distinguish implemented, host-tested, emulator-tested, and physical-Switch-tested status.
7. Update architecture notes and issue checklists with verified outcomes only.

## Research starting points

- [Xenia Edge](https://github.com/has207/xenia-edge) and [upstream Xenia](https://github.com/xenia-project/xenia)
- [Xenia GPU documentation](https://github.com/xenia-project/xenia/blob/master/docs/gpu.md)
- [deko3d](https://github.com/devkitPro/deko3d) and [UAM](https://github.com/devkitPro/uam)
- [libnx](https://github.com/switchbrew/libnx) and [devkitA64](https://github.com/devkitPro/devkitA64)
- [Xenon](https://github.com/xenon-emu/xenon), [Dolphin](https://github.com/dolphin-emu/dolphin), and [Ptolemy](https://github.com/dadanobel/ptolemy)
- [XenoForge](https://gh.poscat.moe/ShiromiyaG/XenoForge) and [XenosWorks](https://github.com/xenosworks)

Treat every project's maturity, license, and technical relevance as something to verify before borrowing code. Dolphin is useful for PPC/JIT and GPU architecture research, but its GPU is not Xenos. Ptolemy's ATI R300 path is not a drop-in Xenos solution.

## Scope and legal notes

NXBOX does not promise commercial-game compatibility, playable performance, online functionality, or a release timeline. Do not distribute copyrighted game files, firmware, console keys, proprietary SDK files, or user dumps. Respect applicable law and upstream licenses.

No project license has been selected yet. Until one is added, do not assume this repository grants permission to reuse its code. Third-party code must retain required notices and comply with its license.

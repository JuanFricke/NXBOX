# Agent instructions

Before changing code:

1. Read `README.md`, the relevant section of `docs/ROADMAP.md`, `docs/RESEARCH.md`, and the linked issue.
2. Define one bounded experiment with an observable acceptance criterion.
3. Pin every upstream dependency to an exact commit and record its license before adapting code.
4. Do not assume desktop POSIX, Win32, Vulkan, or Linux APIs are available on Horizon OS.
5. Target a native NRO on the original Switch. Do not silently substitute Linux-on-Switch or Android.
6. Use libnx/devkitA64 for the Horizon platform layer and investigate native deko3d for graphics.
7. Keep guest Xbox 360 behavior separate from host/Horizon implementation details.
8. Record negative results, measurements, hardware, firmware/toolchain versions, and reproduction steps.
9. Distinguish implemented, host-tested, emulator-tested, and physical-Switch-tested results.
10. Never claim game compatibility or playable performance without reproducible evidence.

## Critical gates

- Demonstrate that the required PPC-to-AArch64 JIT memory model works on Horizon, including executable-memory permissions and instruction-cache maintenance.
- Demonstrate a viable Xenos guest-shader to native Maxwell DKSH path. SPIR-V generation alone is not sufficient for deko3d.
- Model Xenos eDRAM and render-target semantics explicitly.
- Audit memory, threading, synchronization, timing, filesystem, audio, HID, display, and application lifecycle APIs.

## Definition of done

A task is complete only when its acceptance criteria are met, tests and exact commands are recorded, limitations are documented, and relevant roadmap/architecture notes are updated. Do not add speculative scaffolding or empty directories without a concrete use.

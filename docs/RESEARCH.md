# Research map

## Status

First source audit of the pinned base is complete:
[docs/AUDIT_EDGE.md](AUDIT_EDGE.md) (subsystems, JIT, memory, GPU, build),
[docs/HORIZON_COMPAT.md](HORIZON_COMPAT.md) (API matrix by speed impact), and
[docs/LICENSES.md](LICENSES.md) (pinned SHA + license inventory). Everything
below is the original research starting point, corrected where the audit
contradicted it.

## Primary codebases
- [Xenia Edge](https://github.com/has207/xenia-edge): the base. Audit its AArch64 backend, memory model, GPU abstraction, kernel, and platform assumptions. Initial reference commit: `3beb2d88a84a0b877f0a0d77e6f6c60350fdd4d2` (re-pin during M0).
- [Xenia Canary](https://github.com/xenia-canary/xenia-canary) and [upstream Xenia](https://github.com/xenia-project/xenia): reference implementations and compatibility knowledge.
- [Xenia GPU documentation](https://github.com/xenia-project/xenia/blob/master/docs/gpu.md): command processing, shaders, render targets, and synchronization.
- [libnx](https://github.com/switchbrew/libnx): Horizon OS interfaces, including `jit.h` for JIT buffers.
- [devkitA64](https://github.com/devkitPro/devkitA64): Switch toolchain.
- [deko3d](https://github.com/devkitPro/deko3d): native Switch GPU API and DKSH shader format.
- [UAM](https://github.com/devkitPro/uam): GLSL → DKSH compiler based on mesa and nouveau's nv50_ir. Requires explicit bindings; supports 16 UBOs, 16 SSBOs, 32 samplers, and 8 images per stage; no transform feedback.
- [SPIRV-Cross](https://github.com/KhronosGroup/SPIRV-Cross): SPIR-V → GLSL, and the non-default path Edge's Metal backend uses for SPIR-V → MSL. Note: the Metal backend's **default** path is SPIR-V → DXIL (Mesa `spirv_to_dxil`) → AIR via Apple's closed-source Metal Shader Converter, so only the SPIRV-Cross submodule and the concept are reusable. Apache-2.0.
- [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere): loader behavior for hbloader and title override (NPDM, core mask, memory pool).

## Known starting points in Xenia Edge
Verify these at the pinned commit before relying on them.
- `src/xenia/cpu/backend/a64/`: AArch64 JIT backend. The code cache keeps separate write and execute bases, which matches Horizon's dual RW/RX JIT mapping. LSE atomics are feature-gated with an `ldaxr`/`stlxr` fallback; the only post-ARMv8.0 instructions emitted are LSE `CAS`/`CASAL`. Its assembler is `xbyak_aarch64` (Apache-2.0, not BSD).
- `src/xenia/cpu/backend/a64/a64_emitter.h`: per-function `guest_tlb` mode that translates guest addresses through tables instead of the membase (a fallback if Horizon cannot alias memory).
- `src/xenia/memory.cc`, `src/xenia/base/memory_posix.cc`: guest memory as one large shared-memory object mapped as several views; physical memory mirrored at 0xA0000000, 0xC0000000, 0xE0000000.
- `src/xenia/base/exception_handler_posix.cc`: access-violation handling used for MMIO and write-watching.
- `src/xenia/cpu/ppc/testing/`: PPC instruction tests run by `xenia-cpu-ppc-tests`.
- `src/xenia/gpu/spirv_shader_translator*.cc`: Xenos microcode → SPIR-V.
- `src/xenia/gpu/metal/`: a non-Vulkan, non-D3D12 GPU backend; the closest template for a deko3d backend.
- `src/xenia/gpu/null/`: null GPU backend for CPU-only benchmarking.
- `src/xenia/gpu/trace_writer.*`, `trace_player.*`, `trace_dump.*`: GPU trace capture and replay.
- `xenia-gpu-shader-compiler`: offline shader translation tool, useful for building shader caches on a PC.

## Comparative emulation research
- [Dolphin](https://github.com/dolphin-emu/dolphin): PPC JIT, fastmem with backpatching, async shader compilation, shader caches, profiling. Its GPU is not Xenos.
- [Xenon](https://github.com/xenon-emu/xenon): Xbox 360 research; verify maturity, architecture, and license before relying on it.
- [Ptolemy](https://github.com/dadanobel/ptolemy): PPC-to-ARM64 and ATI R300-to-Metal research inspiration. R300 is not Xenos; inspect GPL-2.0-or-later obligations.
- [XenoForge](https://gh.poscat.moe/ShiromiyaG/XenoForge): alternative Xenos research; verify current status and license.
- [XenosWorks](https://github.com/xenosworks): shader/tooling research; verify translation direction and output format.

## Questions to answer
### Performance (first)
- How fast does Edge's a64 JIT run the target tier on Switch hardware (L4T, null GPU) at stock and overclocked clocks, on Erista and Mariko?
- Where does CPU time go: translated guest code, memory translation, synchronization, kernel calls, GPU command processing?
- Which speed hacks give the largest wins for the target tier?

### CPU and memory
- Can Horizon alias the same physical pages at several virtual addresses inside one process (for the 0xA0000000/0xC0000000/0xE0000000 mirrors)? Which SVCs, with what limits?
- If not, what does `guest_tlb` or fastpath + backpatching cost per memory access?
- What does a fault cost on Horizon, and can MMIO and write-watching avoid faults on hot paths?
- Does the a64 backend emit any instruction newer than ARMv8.0? Which ones, and what are the fallbacks?
- How should 6 guest hardware threads map onto cores 0–2?

### GPU
- Does SPIRV-Cross GLSL output from Xenia's SPIR-V compile cleanly with UAM after binding remapping? Which constructs fail?
- How long does UAM take per shader on an A57, and can it run inside the NRO?
- Can shader caches be generated offline on a PC from captured traces?
- How much bandwidth do host render targets, resolves, and texture uploads use at native and reduced internal resolution?
- Which accuracy features (resolve readbacks, memexport, exact texture invalidation) can be approximated or skipped per game?

### Platform
- Which host services do Edge's kernel and runtime layers assume?
- How much core-3 time is available with a custom NPDM, with and without common sysmodules running?
- What is the cost of XMA audio decode, and where should it run?

## Research hygiene
For every reused idea or code:
1. Record repository URL, exact commit SHA, license, and relevant files.
2. Distinguish conceptual inspiration from copied/derived code.
3. Preserve copyright and license notices.
4. Record whether the experiment ran on host, L4T on Switch, or Horizon on physical Switch, with hardware model and clocks.
5. Include reproduction commands, toolchain versions, measurements, and negative results.

Do not distribute game images, firmware, console keys, proprietary SDK material, user dumps, or GPU traces captured from commercial games.

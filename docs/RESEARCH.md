# Research map

## Primary codebases
- [Xenia Edge](https://github.com/has207/xenia-edge): candidate core. Audit current CPU backend, graphics abstraction, platform assumptions, dependencies, and divergence from upstream.
- [Upstream Xenia](https://github.com/xenia-project/xenia): reference implementation and guest behavior.
- [Xenia GPU documentation](https://github.com/xenia-project/xenia/blob/master/docs/gpu.md): command processing, shaders, render targets, and synchronization.
- [libnx](https://github.com/switchbrew/libnx): Horizon OS interfaces.
- [devkitA64](https://github.com/devkitPro/devkitA64): Switch toolchain.
- [deko3d](https://github.com/devkitPro/deko3d): native Switch GPU API and DKSH shader format.
- [UAM](https://github.com/devkitPro/uam): shader build tooling. Do not assume it provides a runtime Xenos translator.

## Comparative emulation research
- [Dolphin](https://github.com/dolphin-emu/dolphin): useful for PPC JIT, guest memory, GPU command processing, caches, synchronization, and profiling. Its GPU is not Xenos.
- [Xenon](https://github.com/xenon-emu/xenon): Xbox 360 research; verify maturity, architecture, and license before relying on it.
- [Ptolemy](https://github.com/dadanobel/ptolemy): PPC-to-ARM64 and ATI R300-to-Metal research inspiration. R300 is not Xenos; inspect GPL-2.0-or-later obligations.
- [XenoForge](https://gh.poscat.moe/ShiromiyaG/XenoForge): alternative Xenos research; verify current status and license.
- [XenosWorks](https://github.com/xenosworks): shader/tooling research; verify translation direction and output format.

## Questions to answer
### CPU and memory
- Which PPC instructions and extensions are used by the selected guest subset?
- Does the candidate JIT depend on host virtual address layout, mmap/mprotect, signal handlers, or platform-specific cache APIs?
- What Horizon APIs and memory permissions can safely support generated AArch64 code?
- How are guest exceptions, atomics, and self-modifying code handled?

### GPU
- What intermediate representation does Xenia use for Xenos shaders?
- Can the IR express the required Xenos semantics without lossy conversion?
- What compiler can emit DKSH at build time or runtime, and what are its constraints?
- How are texture formats, samplers, render targets, resolves, barriers, and Xenos eDRAM represented?

### Platform
- Which host services are assumed by Xenia's kernel/runtime layers?
- Can they be mapped to libnx without changing guest-visible behavior?
- What are the constraints on threads, TLS, synchronization, timers, audio, HID, filesystem, and application lifecycle?

## Research hygiene
For every reused idea or code:
1. Record repository URL, exact commit SHA, license, and relevant files.
2. Distinguish conceptual inspiration from copied/derived code.
3. Preserve copyright and license notices.
4. Record whether the experiment ran on host, emulator, or physical Switch.
5. Include reproduction commands, toolchain versions, hardware, and negative results.

Do not distribute game images, firmware, console keys, proprietary SDK material, or user dumps.
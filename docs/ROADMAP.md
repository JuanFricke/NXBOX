# NXBOX roadmap

This roadmap is evidence-driven. A milestone is not complete because code compiles on a desktop; target-specific claims require tests on the original Switch.

## M0 — Feasibility and source audit
- Pin candidate Xenia Edge and upstream Xenia commits; map CPU, GPU, memory, kernel, audio, input, and filesystem subsystems.
- Inventory dependencies, platform APIs, compiler assumptions, and licenses.
- Build a Horizon compatibility matrix for every required service.
- Write explicit go/no-go reports for JIT and Xenos shader translation.
**Exit:** reproducible audit with exact revisions, dependencies, licenses, blockers, and bounded prototype plans.

## M1 — Native Horizon shell
- Set up devkitPro/devkitA64 and libnx.
- Build and launch a minimal NRO on hardware.
- Add logging, configuration, input polling, clean shutdown, and crash diagnostics.
**Exit:** reproducible NRO build and stable lifecycle on physical Switch.

## M2 — Guest CPU and memory
- Test Horizon virtual memory and executable-memory behavior.
- Verify permission transitions, cache maintenance, code allocation/reclamation, and fault behavior.
- Prototype a tiny PPC-to-AArch64 translator with deterministic arithmetic, branches, loads/stores, and exception tests.
**Exit:** documented JIT proof on hardware; otherwise a clear blocker and revised architecture.

## M3 — Graphics feasibility
- Build a standalone deko3d triangle/texture/render-target proof.
- Trace Xenia's Xenos shader representation and translation pipeline.
- Prove guest shader → IR → native Maxwell DKSH, including constants, resource bindings, control flow, and representative instructions.
- Research Xenos eDRAM, resolves, render-target formats, and synchronization.
**Exit:** working deko3d baseline plus a demonstrated shader path and documented eDRAM strategy. This is a critical gate.

## M4 — Horizon platform services
- Validate threading, synchronization, timers, filesystem, HID, audio, display, and lifecycle abstractions.
- Implement only adapters required by the selected core.
**Exit:** isolated tests for each required service on target hardware.

## M5 — Guest loading and kernel surface
- Define the smallest legal test executable format and guest ABI.
- Build a minimal XEX parsing/loading harness using self-created test binaries.
- Identify required kernel exports, imports, and system calls; stub only with explicit semantics.
**Exit:** deterministic guest entry-point test without copyrighted game assets.

## M6 — First integrated execution
- Integrate CPU, memory, loader, and platform services.
- Run a deterministic guest test that exercises arithmetic, memory, branching, and synchronization.
- Add one guest-generated frame only after M3 passes.
**Exit:** repeatable end-to-end test with logs and known expected output.

## M7 — Compatibility, performance, and stability
- Create a legally distributable homebrew test corpus.
- Measure CPU, GPU, memory, bandwidth, thermals, frame pacing, and crashes.
- Track regressions and compatibility by test case; publish limitations.
**Exit:** reproducible benchmark/test reports. Do not imply commercial-game compatibility without evidence.

## Decision gates
Stop or redesign if Horizon executable memory cannot support the required JIT model, if a viable Xenos-to-DKSH path cannot be demonstrated, or if memory/performance measurements make the target impractical. Record negative results rather than hiding them.
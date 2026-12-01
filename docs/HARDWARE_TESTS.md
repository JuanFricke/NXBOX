# Hardware test bundle

Everything host-side is ready; these NROs answer the questions that need a real
Switch. Copy them to `sdmc:/switch/` and launch each from hbmenu **as a
full-RAM application** (title override). Logs are written to `sdmc:/nxbox/`.

Build fresh copies with:

```
cmake -S . -B build/platform -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/horizon.cmake \
  -DCMAKE_BUILD_TYPE=Release -DNXBOX_LINK_EDGE=ON
cmake --build build/platform

cmake -S . -B build/shell -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/horizon.cmake \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build/shell
```

| NRO | Log | What it answers | Expected |
| --- | --- | --- | --- |
| `nxbox-shell.nro` | `nxbox/nxbox.log` | M1 lifecycle, model, firmware, clocks, HID | model + real clocks; `+` exits; append across launches |
| `nxbox-platform-probe.nro` | `nxbox/platform-probe.log` | page size, heap allocator, fixed-address failure, ticks | `4096`, heap alloc non-null, fixed `0x0`, tick delta ≈ 10 ms for a 10 ms sleep |
| `nxbox-threadtest.nro` | `nxbox/threadtest.log` | threading primitives | 35 `PASS`, `failures: 0` |
| `nxbox-jitprobe.nro` | `nxbox/jitprobe.log` | libnx JIT type and W^X transition cost | sizes execute/patch; record `type=` and transition ms per size |
| `nxbox-mappedtest.nro` | `nxbox/mappedtest.log` | file-backed MappedMemory over devoptab | read/slice work, verify byte `170` after write |
| `nxbox-linktest.nro` | `nxbox/linktest.log` | `libxenia-base.a` on Horizon | guest tick frequency `19200000`, ticks advance |

## Recording results

For every run, record:

- hardware model (Erista / Mariko V2 / Lite / OLED),
- firmware version and Atmosphère version,
- CPU / GPU / memory clocks (stock or overclocked, and the tool used),
- launch method (hbmenu title override or forwarder),
- the full log from `sdmc:/nxbox/`.

Paste results into the matching issue: shell → #3, JIT → #4, threading → #9,
platform probe → #15, mapped memory/link test → #11.

## Labelling

These are the first **physical-Switch Horizon** results. Until they exist, all
earlier results are host-tested or emulator-tested (Ryubing) only. Do not mix
the two in benchmark tables.

## What the JIT probe decides

The probe prints `type=`. `0` means `svcSetProcessMemoryPermission` (whole-buffer
W^X transitions); `1` means CodeMemory (simultaneous RW/RX, needs the kernel
patch on ≥5.0). The transition timings at each buffer size decide whether Edge's
1 GiB code cache needs batching, a smaller buffer, or the CodeMemory requirement.

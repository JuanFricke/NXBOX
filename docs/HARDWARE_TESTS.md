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
| `nxbox-threadtest.nro` | `nxbox/threadtest.log` | threading primitives including fibers | 47 `PASS`, `failures: 0` |
| `nxbox-jitprobe.nro` | `nxbox/jitprobe.log` | libnx JIT type and W^X transition cost | sizes execute/patch; record `type=` and transition ms per size |
| `nxbox-codecachetest.nro` | `nxbox/codecachetest.log` | Edge's A64 code cache on libnx JIT | all `PASS`, `failures: 0`; record `jit type=`, 1 GiB init breakdown, place/patch ms |
| `nxbox-backendtest.nro` | `nxbox/backendtest.log` | `A64Backend` construction + guest trampolines | all `PASS`, `failures: 0`; record trampoline target deltas |
| `nxbox-pagetabletest.nro` | `nxbox/pagetabletest.log` | non-contiguous guest memory access cost | record direct vs page-table ns/access and the overhead ratio |
| `nxbox-aliasprobe.nro` | `nxbox/aliasprobe.log` | guest memory aliasing SVCs (#15) | record every `svc*` Result; any `PASS` alias is a major finding |
| `nxbox-guestmemtest.nro` | `nxbox/guestmemtest.log` | page table + physical mirror prototype | all `PASS`, `failures: 0` |
| `nxbox-memorytest.nro` | `nxbox/memorytest.log` | `xe::Memory` on the page table | all `PASS`, `failures: 0` |
| `nxbox-ppctest.nro` | `nxbox/ppctest.log` | one translated PPC function | all `PASS`, `r3 = 0x2a` |
| `nxbox-ppcsuite.nro` | `nxbox/ppcsuite.log` | eight PPC functions (ALU, branch, call, load/store, rotate) | all 8 `PASS`, `failures: 0`; needs `sdmc:/nxbox/ppc-suite.xex` |
| `nxbox-xextest.nro` | `nxbox/xextest.log` | real `XexModule` loads a generated XEX; real mbedtls AES/SHA1 | all `PASS`, `r3 = 0x2a`, two crypto known answers; needs `sdmc:/nxbox/test.xex` |
| `nxbox-kerneltest.nro` | `nxbox/kerneltest.log` | real `KernelState`/`UserModule` load and launch a XEX through `KernelState::LaunchModule` on a real `XThread` | all `PASS`, marker `0x2a`, `r3 = 0x2a`, `failures: 0`; needs `sdmc:/nxbox/thread-test.xex` |
| `nxbox-threadschedtest.nro` | `nxbox/threadschedtest.log` | guest `ExCreateThread`/`KeWaitForSingleObject` on the real `GuestScheduler`; two XThreads run and exit | all `PASS`, both KTHREAD exit statuses 42, `failures: 0`; needs `sdmc:/nxbox/multithread-test.xex` |
| `nxbox-launchertest.nro` | `nxbox/launchertest.log` | real `ContentManager` mounts a GOD package; 0x34 launch record; sysext manifest lookup | all `PASS`, `r3 = 0x2a`, `failures: 0`; needs `test.xex` and the staged content layout below |
| `nxbox-xamlaunchtest.nro` | `nxbox/xamlaunchtest.log` | guest XEX imports the XAM launch-data exports and receives the 0x34 record | all `PASS`, `r3 = 0xcafebabe`, `failures: 0`; needs `sdmc:/nxbox/launch-data.xex` |
| `nxbox-stfstest.nro` | `nxbox/stfstest.log` | STFS + host paths through `VirtualFileSystem`; reads `GameInfo.xml`, builds launch data | all `PASS`, `failures: 0`; needs `sdmc:/nxbox/package` |
| `nxbox-contenttest.nro` | `nxbox/contenttest.log` | finds a GOD package and parses `GameInfo.bin` | all `PASS`, `failures: 0`; needs `sdmc:/nxbox/content/<TitleID>/00000002/<hash>` |
| `nxbox-gputest.nro` | `nxbox/gputest.log` | deko3d device/swapchain + UAM/DKSH triangle | all `PASS`, `failures: 0`; record the 60-frame time and GPU clocks |
| `nxbox-mappedtest.nro` | `nxbox/mappedtest.log` | file-backed MappedMemory over devoptab | read/slice work, verify byte `170` after write |
| `nxbox-linktest.nro` | `nxbox/linktest.log` | `libxenia-base.a` on Horizon | guest tick frequency `19200000`, ticks advance |

`nxbox-xextest` needs the same test title: run
`python3 tools/make-test-xex.py` and copy `build/test.xex` to
`sdmc:/nxbox/test.xex`. `nxbox-kerneltest` uses the guest-thread title instead:
run `python3 tools/make-thread-xex.py` and copy `build/thread-test.xex` to
`sdmc:/nxbox/thread-test.xex`. The kernel probe resolves the guest path
through a `HostPathDevice` mounted at `sdmc:`.

`nxbox-threadschedtest` needs the multi-thread title:
run `python3 tools/make-multithread-xex.py` and copy
`build/multithread-test.xex` to `sdmc:/nxbox/multithread-test.xex`. It creates a
second guest thread through the reduced `xboxkrnl.exe` module and verifies both
KTHREAD exits; no sysext or game file is involved.

`nxbox-ppcsuite` needs the suite title: run `python3 tools/make-ppc-suite.py`
and copy `build/ppc-suite.xex` to `sdmc:/nxbox/ppc-suite.xex`.

`nxbox-xamlaunchtest` needs its import title: run
`python3 tools/make-launch-data-xex.py` and copy `build/launch-data.xex` to
`sdmc:/nxbox/launch-data.xex`.

`nxbox-stfstest` needs a real installed-content package. Copy the GOD payload
file (the hash-named file under `<TitleID>/00000002/` in the user's own dump)
to `sdmc:/nxbox/package`. It contains game data and must never be committed.

`nxbox-contenttest` expects the same payload in the real GOD layout, at
`sdmc:/nxbox/content/<TitleID>/00000002/<hash>`. It discovers the file by its
XContent magic instead of a fixed name.

`nxbox-launchertest` uses the standard Xenia content-root layout for the XNA
title launcher's installed content:

```
sdmc:/nxbox/content/0000000000000000/584E07D2/00000002/
  4385C4E12BC17EA304939F3C11A4C2923C5F9F6658
```

Stage the user's own GOD payload there; the probe reads it and never copies or
commits it. The probe creates its own synthetic `sdmc:/nxbox/sysext-fixture`
(`system.manifest` and `00000001/xna_titlelauncher.xex` built from
`test.xex`) so the manifest/VFS/loader path can be tested without console
system files, and mounts that fixture at
`\Device\Harddisk0\SystemExtPartition`. It never writes to a real sysext
folder. Do not put real sysext files in the repository; copy them only to the
SD card when testing the real launcher later.

Slice 19's primary path requires the user's own real `xna_titlelauncher.xex`
under a `system.manifest`-described sysext mount. On the current test SD card
that folder contained a launcher with the same SHA-256 as the synthetic
`test.xex`, so the slice correctly fell back to 19B. Do not treat the
`sysext-fixture` or `sysext` folders as evidence that the real launcher loaded.

## Recording results

For every run, record:

- hardware model (Erista / Mariko V2 / Lite / OLED),
- firmware version and Atmosphère version,
- CPU / GPU / memory clocks (stock or overclocked, and the tool used),
- launch method (hbmenu title override or forwarder),
- the full log from `sdmc:/nxbox/`.

Paste results into the matching issue: shell → #3, JIT → #4, code cache → #4/#5,
backend trampolines → #4/#5, page-table/aliasing cost → #15, threading/fibers
→ #9, platform probe → #15, mapped memory/link test/STFS → #11, deko3d
baseline → #6.

## Labelling

These are the first **physical-Switch Horizon** results. Until they exist, all
earlier results are host-tested or emulator-tested (Ryubing) only. Do not mix
the two in benchmark tables.

## What the JIT probe decides

The probe prints `type=`. `0` means `svcSetProcessMemoryPermission` (whole-buffer
W^X transitions); `1` means CodeMemory (simultaneous RW/RX, needs the kernel
patch on ≥5.0). The transition timings at each buffer size measure the libnx
cost; the 1 GiB code cache pays it once at startup, never per patch.

The code cache has a direct answer path: `nxbox-codecachetest` creates the real
1 GiB cache, so its `init breakdown` line is the number that matters. If
`type=0`, the one-time cost is the map + permission call; if `type=1`, it is the
whole-buffer flush. In both cases the port writes through the RW alias and only
cleans/invalidates the written range afterwards, so the per-patch cost should
stay in the low milliseconds. If a patch instead takes hundreds of
milliseconds, the cache fell back to a W^X toggle somewhere — record it.

# NXBOX shell (M1, issue #3)

Status: **build-verified only.** The NRO compiles and links, but it has not run
on a Switch yet (no hardware available during this work). The hardware checklist
at the end is what #3 still needs.

## What it does

`shell/` is a dependency-free libnx application (no Edge code) that:

- refuses applet mode with a visible message and exits after `+` or 5 seconds;
- logs applet type and docked/handheld mode;
- logs product model (`setsysGetProductModel`: Erista / Mariko V2 / Lite / OLED)
  and the SPL hardware type;
- logs firmware version (`setsysGetFirmwareVersion`, display string);
- logs CPU, GPU and EMC clocks (`clkrstGetClockRate`);
- logs process memory total/used and the free heap;
- polls HID, logs button edges, exits cleanly on `+` (and on applet exit);
- mirrors every line to `sdmc:/nxbox/nxbox.log` and to the console.

Each probe is independent: a missing service (e.g. `clkrst` before 8.0.0) logs a
failure and startup continues.

## Build

```
git clone https://github.com/JuanFricke/NXBOX.git
cd NXBOX
# devkitPro shell with DEVKITPRO set (see docs/BUILD_HORIZON.md)
cmake -S . -B build/shell -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/horizon.cmake \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build/shell
```

Output: `build/shell/shell/nxbox-shell.nro` (243,909 bytes at 0.1.0, GCC 16.1.0).

Toolchain: devkitA64 r30-1 / GCC 16.1.0 / libnx 4.12.0 / switch-cmake 1.5.2.
The same toolchain file builds the Edge core in `docs/BUILD_HORIZON.md`.

## Run

1. Copy `nxbox-shell.nro` to `sdmc:/switch/nxbox-shell.nro`.
2. Launch it from hbmenu **as a full-RAM application** (title override, e.g.
   hold R while launching a title, or use a forwarder). Plain applet-mode launch
   hits the refusal path by design.
3. Read the console, or `sdmc:/nxbox/nxbox.log` after exiting.

## Expected first lines (full-RAM launch)

```
[NXBOX      ... ms] NXBOX shell 0.1.0
[NXBOX      ... ms] Built <date> <time>
[NXBOX      ... ms] Applet type: 0 (full-RAM application)
[NXBOX      ... ms] Operation mode: handheld
[NXBOX      ... ms] Product model: Mariko (Aula, OLED) (6)     # example
[NXBOX      ... ms] Firmware: 20.0.0 (20.0.0)
[NXBOX      ... ms] Hardware type: Mariko (spl value 1)
[NXBOX      ... ms] CPU clock: 1020000000 Hz (1020.000 MHz)
[NXBOX      ... ms] GPU clock: 384000000 Hz (384.000 MHz)
[NXBOX      ... ms] Memory clock: 1600000000 Hz (1600.000 MHz)
[NXBOX      ... ms] Process memory total: ... MiB
[NXBOX      ... ms] Heap free: ... KiB (arena ... KiB)
```

Clocks are whatever the console currently runs at. On Erista, stock handheld
values differ from Mariko, and overclocked setups should show the overclocked
values if the clock service reports them.

## Hardware checklist (for #3)

- [ ] NRO launches in full-RAM mode on Erista; first log line set matches the
      expected sequence above.
- [ ] Applet-mode launch shows the refusal message and exits cleanly (no crash).
- [ ] `sdmc:/nxbox/nxbox.log` is created and appends across two launches.
- [ ] `+` exits exactly once, with a clean shutdown line.
- [ ] Record: model, firmware, clocks, memory, boot method (hbmenu title
      override / forwarder), and whether Atmosphère is on stock or overclocked.
- [ ] Repeat on Mariko if available.

## Known limitations

- No configuration file yet (only logs); config lands with the M1 follow-up.
- No crash handler: a fault terminates the process (a fatal-error hook is
  planned, but Horizon has no resumable user fault handler — see
  `docs/HORIZON_COMPAT.md` §2).
- The shell does not load the emulator core; linking Edge's archives needs the
  `_horizon` platform layer (#9, #15, #19).
- The console font path and SD mount assume libnx defaults; no custom theme.

## Emulator smoke test (optional, not acceptance evidence)

With no console available, **Ryubing** (the maintained Ryujinx fork, MIT,
`ryujinx.app`) can load the NRO through *File > Open App*. It is the better
choice for this shell because it is accuracy-oriented and its source is
inspectable; **Eden** (yuzu lineage) is more actively developed but
game-focused, so try it only if Ryubing will not launch the NRO.

Reading Ryubing's service sources (2026-12) shows what the shell's probes
actually return there:

| Probe | Ryubing behavior |
| --- | --- |
| `setsysGetProductModel` | not implemented in `set:sys`; logs "unavailable" |
| `setsysGetFirmwareVersion` | implemented; real installed firmware string |
| `splGetConfig(HardwareType)` | always `Icosa` (Erista, 0) regardless of host |
| `clkrstGetClockRate` | call succeeds but returns the stub `0 Hz` |
| `svcGetInfo` memory | emulator values, not hardware |
| applet type | depends on how the NRO is loaded; the refusal path may trigger |
| `sdmc:/nxbox` | maps to the emulator's SD card folder |

So an emulator run validates boot, logging, SD writes, HID and clean exit — but
**not** model or clocks. It must never be recorded as Horizon or hardware
evidence. It needs `prod.keys` and firmware dumped from your own console; the
shell needs no game files. If the emulator reports a non-`Application` applet
type, the shell intentionally exits after 5 seconds; that is the refusal path
working, not a crash.

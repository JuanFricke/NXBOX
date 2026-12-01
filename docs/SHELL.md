# NXBOX shell (M1, issue #3)

Status: **build-verified and emulator-tested** (Ryubing, headless and
interactive). It has not run on a Switch yet (no hardware available during this
work). The hardware checklist at the end is what #3 still needs.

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

For emulator/headless runs, disable console rendering (the headless framebuffer
drain stalls after a few presents, and the SD log is the useful output):

```
cmake -S . -B build/shell-emu -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/horizon.cmake \
  -DCMAKE_BUILD_TYPE=Release -DNXBOX_CONSOLE=OFF
cmake --build build/shell-emu
```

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

## Emulator smoke test (verified, not acceptance evidence)

The shell has been run under **Ryubing 1.4.0** (the maintained Ryujinx fork,
MIT, `ryujinx.app`) with user-dumped keys and firmware 23.5.0. This is
**emulator-tested**, not Horizon-tested, and does not satisfy the hardware
criteria for #3.

Portable layout used (outside this repository):

```
publish/
  Ryujinx.exe
  portable/
    Config.json
    system/prod.keys, title.keys
    bis/system/Contents/registered/<nca-id>.nca/00   # firmware
    sdcard/nxbox-shell.nro
    sdcard/nxbox/nxbox.log
```

Run headless:

```
Ryujinx.exe --no-gui --root-data-dir <...>\portable <...>\sdcard\nxbox-shell.nro
```

Observed log (headless, `NXBOX_CONSOLE=OFF`):

```
7147 NXBOX shell 0.1.0
7180 Built Dec  1 2026 17:09:10
7193 Applet type: 0 (full-RAM application)
7193 Operation mode: docked
7197 Firmware: 23.5.0 (23.5.0)
7276 Hardware type: Erista (spl value 0)
7282 CPU clock: 0 Hz (0.000 MHz)
7283 GPU clock: 0 Hz (0.000 MHz)
7283 Memory clock: 0 Hz (0.000 MHz)
7284 Process memory total: 3285 MiB
7284 Process memory used: 3281 MiB
7284 Ready. Press + to exit.
```

What this proves and what it does not:

- Proven: the NRO loads as a full-RAM application, service init and error paths
  are sane, the SD log works, the shell survives all probes, and `fsync` per
  line makes the log visible before exit.
- Not meaningful: hardware type is hard-coded to Erista by Ryubing; clocks come
  back as the `clkrst` stub (`0 Hz`); memory is the emulator's 4 GiB profile.
- Two portability fixes came out of this run: `setsysGetProductModel` was
  removed (Ryubing aborts the process on that unimplemented `set:sys` command;
  `splGetConfig` is the mechanism #3 actually asks for), and every log line is
  `fflush`+`fsync`ed so an emulated/crashing FS cannot swallow the tail.

Keys and firmware stay on the tester's machine; nothing is committed. The shell
needs no game files.

### Interactive run

The same build was also launched in the Ryubing GUI. The log appended a second
session (`sdmc:/nxbox/nxbox.log` already contained the headless run), then:

```
6978 NXBOX shell 0.1.0
...
7002 Applet type: 0 (full-RAM application)
7005 Firmware: 23.5.0 (23.5.0)
...
7090 Ready. Press + to exit.
41707 buttons down 0x400, held 0x400     # HidNpadButton_Plus
41708 Shutting down cleanly.
```

That closes the lifecycle checks an emulator can cover: HID edge detection, clean
`+` exit, and append-across-launches. A 50-line plain `fopen`/`fflush` probe
(`logtest.txt`) was run alongside to separate FS issues from shell issues.

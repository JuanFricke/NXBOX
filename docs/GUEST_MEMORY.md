# Guest memory strategy on Horizon (#15)

Status: **page-table backend implemented and emulator-tested; hardware
measurements still pending.** The final choice needs the A57 measurements
listed at the end. This note records why the obvious options do not work and
what the implemented backend changes.

## Requirements

- 4 GiB guest virtual space, 32-bit addresses, wrapping at 2^32.
- 512 MiB physical memory visible through three mirrors:
  0xA0000000, 0xC0000000 and 0xE0000000, plus the raw 0x100000000 view.
- Virtual heaps at 0x00000000/0x40000000 (1 GiB + ~1 GiB), XEX heaps at
  0x80000000/0x90000000, GPU writeback at 0x7F000000.
- Page protections per guest page (4 KiB granularity), MMIO ranges, and write
  watching for texture invalidation.
- Fast guest loads/stores: memory access is the hottest path in the JIT.

## What Edge assumes today

Both of Edge's access modes assume one contiguous host mapping of the guest
address space:

1. **Fastmem.** `Memory::Initialize` creates a 4.5 GiB file mapping
   (`0x120000000` plus slack), finds a power-of-two host base, and maps views at
   `mapping_base + guest_address`. The JIT keeps that base in `x21` and emits
   `membase + guest_address` for direct accesses. `TranslateVirtual` does the
   same for C++ code.
2. **Guest TLB.** When host pages are coarser than 4 KiB, `guest_tlb` tables
   store a per-4 KiB-page `host_address - guest_address` delta so sub-page
   protections and aliases work. But the mapping is still contiguous: the
   cross-page slow path in `a64_seq_util.h` computes `membase + next_page` to
   finish an access that spans two pages, and `TranslateVirtual` still uses
   `virtual_membase_ + guest_address`.

So flipping `guest_tlbs_active` does **not** remove the 4.5 GiB contiguous
mapping requirement. It only changes how permissions and aliases are tracked
inside that mapping.

## Why Horizon cannot use it

- `Memory::Initialize` needs a 4.5 GiB sparse reservation. Horizon EL0 has no
  `PROT_NONE`-style reserve without commit, no `mmap`, and no overcommit; every
  page in a heap allocation is committed. The code cache already uses ~1.5 GiB
  (1 GiB code + 512 MiB indirection table), so 4.5 GiB is not available.
- `MapFileView`/`ReserveFileViewPages` return honest failures, and #15 has not
  shown any aliasing SVC usable by an NRO.
- The physical mirrors need the same bytes at three addresses. A page table can
  express that without host aliasing; a single `membase` cannot.

## Options

### A. Reserve the 4.5 GiB window and map pages on demand

Rejected. Horizon has no sparse reservation; committing 4.5 GiB exceeds the
~3.2 GiB full-RAM budget before guest RAM, textures, or the code cache.

### B. Use Edge's `guest_tlb` unchanged

Rejected. It still needs the contiguous `membase`, and its cross-page fallback
would read the wrong host page outside the mapped window.

### C. A Horizon page table with no contiguous guest mapping (recommended)

Replace `membase + guest` with a page-table lookup for every guest access:

- One table of 1M entries for the guest 4 KiB pages. An entry holds the host
  base of the page (or a tagged pointer to an MMIO/unbacked handler). The
  physical mirrors share entries pointing at the same 512 MiB pool.
- The JIT emits `entry = table[address >> 12]; host = entry + (address & 0xFFF)`
  instead of `host = membase + address`. This is one extra dependent load per
  access; the cost must be measured on A57.
- A cross-page access must be split into two accesses (or resolved through a
  slow-path helper that knows both pages). The current tail that uses `membase`
  cannot stay.
- `Memory::TranslateVirtual`, heap allocation, protection changes and MMIO
  registration update the table. No faults are involved; an unbacked entry
  returns a null/tagged value and the access goes to an explicit slow path.
- Write watching is a per-entry flag or a separate watched-page table checked
  by the JIT only for stores, or handled by a post-store hash where cheap.

The 4.5 GiB address space is only a range of guest addresses; no host window is
reserved. The 512 MiB physical pool and the virtual heap blocks are ordinary
heap allocations, and the table maps the pages the guest actually backs.

### D. Hybrid

If #15 proves that one 512 MiB block can be mapped at 0xA0000000/0xC0000000/
0xE0000000 with a usable SVC, the three physical mirrors can share one host
block. That does not remove the need for option C for the virtual heaps and for
addresses outside the mirrored window; it only saves table entries for physical
memory. Until measured, assume C for everything.

## What #15 must measure on hardware

1. Can `shmemCreate` + `svcMapSharedMemory`, or
   `tmemCreateFromMemory` + `svcMapTransferMemory`, map the same bytes at two
   addresses in the same process? Can the second address be chosen?
   `nxbox-aliasprobe` tries transfer memory, `svcMapMemory`, shared memory and a
   fixed 0xA0000000 mapping, and records every Result before touching a view.
2. Does a fixed-address mapping at 0xA0000000/0xC0000000/0xE0000000 work, and
   what are the permission/alias semantics?
3. What does a user-mode fault cost, and is any fault resumable? (Expected:
   no; the port must work without faults.)
4. Measure the option C lookup cost: `nxbox-pagetabletest` compares a direct
   `membase + guest` loop with a `table[guest >> 12] + offset` loop over the
   same addresses. Record the ns/access and ratio at stock and overclocked CPU
   clocks. This is the number that decides whether M2/M5 is viable.

## Implementation order

1. ~~Add a Horizon page table and the physical mirrors.~~ The prototype is in
   `platform/src/guest_memory_horizon.cc`; next, wire it into Edge's `Memory`
   and the A64 emitter's direct-access and cross-page paths.
2. Patch the A64 emitter to use the table, and `TranslateVirtual` to match.
   Force this mode on Horizon instead of `guest_tlbs_active`.
3. Probe: back pages at 0x80000000 and the three physical mirrors, write through
   one mirror and read through another, then measure the lookup loop.
4. Run the PPC test suite under Ryubing, then on hardware (#5).

Until step 1 exists, `Memory::Initialize` still fails on Horizon and the loader
(M5) cannot start.

## Implementation status

`platform/src/guest_memory_horizon.{h,cc}` is the first piece:

- 1M-entry table (8 MiB), 4 KiB pages, present/writable/MMIO flags.
- Separate physical and virtual pools; the physical 512 MiB block maps at
  0xA0000000, 0xC0000000 and 0xE0000000 (the E view starts at physical 0x1000,
  matching Edge's map_info).
- `MapRange`/`MapPhysicalRange`/`UnmapRange`/`ProtectRange`/`Translate`.
- Virtual pages are bump-allocated and not returned to the pool on unmap yet.

`nxbox-guestmemtest` passes under Ryubing: A/C mirror, C+0x1000/E mirror,
mapped/unmapped translation, read-only protection flags, and unmap. It is not
wired into `A64Emitter` or Edge's `Memory` yet; that is the next step.

The A64 side now has the mode (`patches/xenia-edge/0005-...`):
`A64Emitter::guest_pt()` emits `table[guest >> 12] + offset` for every guest
access, including the offset and reservation sequences, and disables the
membase-based saverest inlining. It is off until a `Memory` installs a table
with `set_horizon_page_table()`. The emitted path assumes each mapped range is
host-contiguous across 4 KiB pages; a cross-range access is not split yet.

Patch 0006 wires it through Edge's `Memory`: `SetHorizonMemory` installs the
table and map/protect hooks, `Memory::Initialize` creates the heaps without a
file mapping or `membase`, `CommitHostPages` backs pages from the platform
pool, and `TranslateVirtual`/`TranslateRelative` resolve through the table.
`ThreadState` uses a heap context on Horizon. `nxbox-memorytest` passes the
heap/translate/protect/reset checks.

`nxbox-ppctest` goes one step further: it places `li r3, 42; blr` at
0x80000000 in page-table memory, creates a `Processor` with the A64 backend,
resolves the function, and calls it. Under Ryubing `r3 = 0x2a` and all checks
pass. This is the first translated PPC execution on Horizon, emulator-tested
only.

The kernel loader slice exposed two more page-table gaps:

- `Memory::HostToGuestVirtual` still assumes the contiguous `virtual_membase_`
  window and returns 0 for page-table host pointers. `KernelState`'s loaded
  module list is initialized and appended with explicit guest addresses
  instead. A reverse lookup over the 1M-entry table is the next piece; it must
  not run in a hot path.
- `Memory::SearchAligned` translates `start` and `end` into host pointers and
  walks between them. When `end` is one past the last mapped page (for example
  0x82020000 for a one-page XEX at 0x82010000), the host pointer is null and
  the scan runs past the mapping. `XexModule::Precompile` is skipped in the
  loader-only build until the scan walks 4 KiB pages through the table.

Neither changes the execution path: the XEX still loads and runs through the
real `KernelState`/`UserModule` slice (`nxbox-kerneltest`, `r3 = 0x2a`, with
`Precompile` skipped), emulator-tested under Ryubing.

### Page-table address bias (fixed)

`nxbox-xamlaunchtest` exposed a correctness bug in the A64 emitter: the table
entry was used as the host page base, while every access site adds the full
zero-extended guest address (`x16 + address`). A guest address `0x82020000`
therefore read `host_base + 0x82020000`, not `host_base`. The PPC suite's
store/load test masked it because both sides used the same wrong address; a
page written by host code (the launch-data shim) was invisible to the guest.

The table-entry convention is a **page bias**: `x16 = host_page_base -
guest_page_base`, matching the TLB path's cross-page tail. Patch 0013 subtracts
`address & ~0xFFF` in `EmitPageTableLookup`:

```
lsr(w17, address, 12);
lsl(w17, w17, 12);
sub(x16, x16, x17);
```

Three integer instructions are added per page-table guest access (a second
shift, a left shift and a subtract; the page index shift is repeated for the
bias). After the fix, `nxbox-ppcsuite` (eight functions), `nxbox-xextest`,
`nxbox-kerneltest`, `nxbox-launchertest` and `nxbox-xamlaunchtest` all pass
under Ryubing. This is emulator-tested only and needs the hardware run
(#5/#15).

### Kernel helper translation (slice 18)

The real XThread path exposed a third page-table hole: kernel helpers call
`PPCContext::TranslateVirtual`, which still computed `virtual_membase + guest`
(the null contiguous window) and returned the guest address as a host pointer.
The first failure was the title-process thread list write at 0x3000018C.

Patch 0015 adds `PPCContext::horizon_page_table`, set by `ThreadState` from
`Memory::horizon_page_table()`. When non-null, `TranslateVirtual` resolves the
4 KiB entry, checks the present bit, and returns `host_page_base + offset`.
`KernelState::InitializeProcess` also computes the idle/title/system process
guest addresses from the `KernelGuestGlobals` block instead of trusting the
legacy `HostToGuestVirtual` subtraction. `XThread::InitializeGuestObject` uses
the known KTHREAD guest address for its wait-timer links.

`Memory::HostToGuestVirtual` and `PPCContext::HostToGuestVirtual` still have no
general page-table reverse lookup. The launched thread and its process list do
not need one; object bodies, APCs and DLL notifications still do, and the
module list continues to use explicit guest pointers.

### GuestScheduler and kernel objects (slice 19)

The real `GuestScheduler` now multiplexes multiple guest `XThread`s on its
fiber dispatch threads. The page table needed no new mode for this:

- Fiber stacks are host allocations in the platform fiber layer; each guest
  stack remains a normal guest heap allocation in the 0x30000000-0x38000000
  title-stack region.
- `XThread::CreateNative` allocates the KTHREAD body through `SystemHeapAlloc`,
  so the body is reachable from both the JIT and host code through the table.
- `XObject::Wait` polls the host wait primitive and parks the fiber through
  `GuestScheduler::BlockCurrentThread`. The reduced `KeWaitForSingleObject`
  resolves the KTHREAD pointer with `ObjectTable::LookupAllocatedBody`, not
  `HostToGuestVirtual`, so no reverse lookup is needed for the worker wait.
- The lite `XThread::Exit` path records the KTHREAD exit, signals the fiber exit
  event and yields to the scheduler instead of calling host `Thread::Exit`.

The cooperative wait/poll cost and the fiber switch cost are not measured on
A57 hardware yet. The reverse lookup is still required for the general
`XObject::GetNativeObject` path (unwrapped events, APCs), which this slice does
not use.



`nxbox-aliasprobe` ran under Ryubing 1.4.0:

```
tmemCreateFromMemory: 0x0
svcMapTransferMemory(first): 0x0
svcMapTransferMemory(second): 0xfa01
svcMapMemory: 0xdc01
svcMapTransferMemory(0xA0000000): 0xdc01
svcQueryMemory(0xA0000000): unmapped
failures: 2
```

That is consistent with "no second view", but Ryubing's SVC behavior is not
hardware evidence. The fixed address was unmapped before the attempt, so the
failure is a permission/ownership check, not a collision. The hardware run
decides whether these results carry over.


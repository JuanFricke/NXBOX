#!/usr/bin/env python3
"""Build the guest-thread scheduling test used by nxbox-threadschedtest.

The entry runs on the main XThread. It imports ExCreateThread and
KeWaitForSingleObject from xboxkrnl.exe, creates one worker on the other
scheduler fabric, waits for its KTHREAD to signal, and verifies the marker the
worker wrote. Both guest threads return 42, which becomes their KTHREAD exit
status.

Data page layout (0x82020000):
  0x00  KTHREAD pointer returned by ExCreateThread (ReturnKThreadPtr)
  0x04  worker thread id
  0x08  marker copied by the main thread after the wait
  0x0C  ExCreateThread status
  0x10  KeWaitForSingleObject status
  0x20  marker written by the worker

Usage:
  python3 tools/make-multithread-xex.py [output]
"""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "external/xenia-edge/tools/xex"))

import ppcasm  # noqa: E402
import xexbuild  # noqa: E402

CODE_BASE = 0x82010000
DATA_BASE = 0x82020000
IMPORTS_BASE = 0x82018000
MARKER = 42
RETURN_KTHREAD_PTR = 0x80


def main() -> int:
    output = (
        Path(sys.argv[1])
        if len(sys.argv) > 1
        else ROOT / "build" / "multithread-test.xex"
    )

    imports = xexbuild.Imports(IMPORTS_BASE)
    create_thread = imports.function(xexbuild.XBOXKRNL, 0x000D)
    wait_object = imports.function(xexbuild.XBOXKRNL, 0x00B0)

    asm = ppcasm.Assembler(CODE_BASE)
    # r31 is callee-saved. The import thunks are host calls that may clobber the
    # volatile argument registers, so the return address lives here.
    asm.mflr(31)

    # ExCreateThread(&kthread, stack_size, &thread_id, startup, worker,
    #                marker_ptr, ReturnKThreadPtr)
    asm.load32(3, DATA_BASE + 0x00)
    asm.li(4, 0)
    asm.load32(5, DATA_BASE + 0x04)
    asm.li(6, 0)
    asm.load_address(7, "worker")
    asm.load32(8, DATA_BASE + 0x20)
    asm.li(9, RETURN_KTHREAD_PTR)
    asm.call(create_thread)
    asm.load32(4, DATA_BASE + 0x0C)
    asm.stw(3, 0, 4)
    asm.cmpwi(3, 0)
    asm.bne("fail")

    # KeWaitForSingleObject(kthread, WaitAny=0, UserMode=1, alertable=0, NULL)
    asm.load32(4, DATA_BASE + 0x00)
    asm.lwz(3, 0, 4)
    asm.li(4, 0)
    asm.li(5, 1)
    asm.li(6, 0)
    asm.li(7, 0)
    asm.call(wait_object)
    asm.load32(4, DATA_BASE + 0x10)
    asm.stw(3, 0, 4)

    # Copy the worker's marker and require it to be 42.
    asm.load32(4, DATA_BASE + 0x20)
    asm.lwz(5, 0, 4)
    asm.load32(4, DATA_BASE + 0x08)
    asm.stw(5, 0, 4)
    asm.cmpwi(5, MARKER)
    asm.bne("fail")

    asm.li(3, MARKER)
    asm.mtlr(31)
    asm.blr()

    asm.label("fail")
    asm.li(3, 1)
    asm.mtlr(31)
    asm.blr()

    asm.label("worker")
    asm.li(5, MARKER)
    asm.stw(5, 0, 3)  # r3 is the start context: DATA_BASE + 0x20
    asm.li(3, MARKER)
    asm.blr()

    code = bytearray(0x10000)
    encoded = asm.code()
    if len(encoded) > 0x8000:
        raise ValueError("test code runs into the import records")
    code[: len(encoded)] = encoded
    records = imports.data()
    records_offset = IMPORTS_BASE - CODE_BASE
    if records_offset + len(records) > len(code):
        raise ValueError("import records do not fit in the code page")
    code[records_offset : records_offset + len(records)] = records

    xex = xexbuild.build(
        0x82000000,
        CODE_BASE,
        [
            (xexbuild.SECTION_CODE, bytes(code)),
            (xexbuild.SECTION_DATA, bytes(0x10000)),
        ],
        imports=imports,
    )
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(xex)
    print(f"wrote {output} ({len(xex)} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

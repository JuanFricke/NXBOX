#!/usr/bin/env python3
"""Build the multi-function PPC test title used by nxbox-ppcsuite.

The title has a code page at 0x82010000 and a data page at 0x82020000. The
data page starts with a big-endian table: a count followed by the absolute
address of each test function. Each function takes no arguments and returns
its result in r3.

Usage:
  python3 tools/make-ppc-suite.py [output]
"""

import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "external/xenia-edge/tools/xex"))

import ppcasm  # noqa: E402
import xexbuild  # noqa: E402

CODE_BASE = 0x82010000
DATA_BASE = 0x82020000


def build_code():
    asm = ppcasm.Assembler(CODE_BASE)
    tests = []

    def test(name):
        asm.label(name)
        tests.append(name)

    # r3 = 100 + 23
    test("test_add")
    asm.li(3, 100)
    asm.li(4, 23)
    asm.add(3, 3, 4)
    asm.blr()

    # r3 = 1 << 8
    test("test_shift")
    asm.li(3, 1)
    asm.slwi(3, 3, 8)
    asm.blr()

    # r3 = 6 * 7
    test("test_mul")
    asm.li(3, 6)
    asm.mulli(3, 3, 7)
    asm.blr()

    # r3 = 1 + 2 + ... + 10
    test("test_loop")
    asm.li(3, 0)
    asm.li(4, 1)
    asm.label("loop")
    asm.add(3, 3, 4)
    asm.addi(4, 4, 1)
    asm.cmpwi(4, 10)
    asm.ble("loop")
    asm.blr()

    # r3 = (5 < 7) ? 1 : 0
    test("test_compare")
    asm.li(3, 5)
    asm.cmpwi(3, 7)
    asm.blt("less")
    asm.li(3, 0)
    asm.blr()
    asm.label("less")
    asm.li(3, 1)
    asm.blr()

    # r3 = helper() + 1, saving LR across the call.
    test("test_call")
    asm.mflr(5)
    asm.bl("helper")
    asm.addi(3, 3, 1)
    asm.mtlr(5)
    asm.blr()
    asm.label("helper")
    asm.li(3, 7)
    asm.blr()

    # Store 0xDEADBEEF to the data page and load it back.
    test("test_memory")
    asm.lis(4, 0x8202)
    asm.ori(4, 4, 0x0100)
    asm.lis(5, 0xDEAD)
    asm.ori(5, 5, 0xBEEF)
    asm.stw(5, 0, 4)
    asm.lwz(3, 0, 4)
    asm.blr()

    # r3 = 0x12345678 & 0xFF
    test("test_rotate_mask")
    asm.lis(3, 0x1234)
    asm.ori(3, 3, 0x5678)
    asm.rlwinm(3, 3, 0, 24, 31)
    asm.blr()

    code = asm.code()
    table = struct.pack(">I", len(tests))
    for name in tests:
        table += struct.pack(">I", asm.label_address(name))
    return code, table


def main() -> int:
    output = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "build" / "ppc-suite.xex"
    code, table = build_code()
    data = table + bytes(xexbuild.PAGE_SIZE - len(table))
    xex = xexbuild.build(
        0x82000000,
        CODE_BASE,
        [(xexbuild.SECTION_CODE, code), (xexbuild.SECTION_DATA, data)],
    )
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(xex)
    print(f"wrote {output} ({len(xex)} bytes, {struct.unpack('>I', table[:4])[0]} tests)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

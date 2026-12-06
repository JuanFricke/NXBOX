#!/usr/bin/env python3
"""Build the guest-thread test title used by nxbox-kerneltest.

The title's entry runs on the XThread created by KernelState::LaunchModule. It
writes 42 to a data page at 0x82020000 and returns 42 in r3, so the host probe
can verify the guest thread really executed and exited. The title is
uncompressed/unencrypted and has no imports.

Usage:
  python3 tools/make-thread-xex.py [output]
"""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "external/xenia-edge/tools/xex"))

import ppcasm  # noqa: E402
import xexbuild  # noqa: E402

CODE_BASE = 0x82010000
DATA_BASE = 0x82020000
MARKER = 42


def main() -> int:
    output = (
        Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "build" / "thread-test.xex"
    )

    asm = ppcasm.Assembler(CODE_BASE)
    asm.lis(4, DATA_BASE >> 16)
    asm.ori(4, 4, DATA_BASE & 0xFFFF)
    asm.li(5, MARKER)
    asm.stw(5, 0, 4)
    asm.li(3, MARKER)
    asm.blr()

    code = bytearray(xexbuild.PAGE_SIZE)
    encoded = asm.code()
    code[: len(encoded)] = encoded

    xex = xexbuild.build(
        0x82000000,
        CODE_BASE,
        [
            (xexbuild.SECTION_CODE, bytes(code)),
            (xexbuild.SECTION_DATA, bytes(xexbuild.PAGE_SIZE)),
        ],
    )
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(xex)
    print(f"wrote {output} ({len(xex)} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

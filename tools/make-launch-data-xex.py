#!/usr/bin/env python3
"""Build the XAM launch-data import test used by nxbox-launchertest.

The title imports XamLoaderGetLaunchDataSize (0x1A7) and
XamLoaderGetLaunchData (0x1A8) from xam.xex, asks for the 0x34-byte launch
record into a data page, and returns the record's first word (the dashboard
magic) in r3. The reduced launch-data module fills the record at runtime.

Usage:
  python3 tools/make-launch-data-xex.py [output]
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
LAUNCH_DATA_SIZE = 0x34


def main() -> int:
    output = (
        Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "build" / "launch-data.xex"
    )

    imports = xexbuild.Imports(IMPORTS_BASE)
    size_thunk = imports.function(xexbuild.XAM, 0x1A7)
    data_thunk = imports.function(xexbuild.XAM, 0x1A8)

    asm = ppcasm.Assembler(CODE_BASE)
    # r31 is callee-saved, so the host export handlers can clobber the
    # volatile argument registers without losing the guest return address.
    asm.mflr(31)
    asm.load32(3, DATA_BASE + 0x40)
    asm.call(size_thunk)
    asm.load32(3, DATA_BASE)
    asm.li(4, LAUNCH_DATA_SIZE)
    asm.call(data_thunk)
    asm.load32(4, DATA_BASE)
    asm.lwz(3, 0, 4)
    asm.mtlr(31)
    asm.blr()

    code = bytearray(0x10000)
    encoded = asm.code()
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

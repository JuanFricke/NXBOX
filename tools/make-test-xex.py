#!/usr/bin/env python3
"""Build the minimal XEX used by nxbox-xextest.

The title has one code page at 0x82010000 (page 0 is the synthesized PE header)
containing `li r3, 42; blr`. It has no imports and is uncompressed/unencrypted,
so the Horizon loader probe can parse and execute it without the kernel.

Usage:
  python3 tools/make-test-xex.py [output]
"""

import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "external/xenia-edge/tools/xex"))

import xexbuild  # noqa: E402


def main() -> int:
    output = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "build" / "test.xex"
    code = struct.pack(">II", 0x3860002A, 0x4E800020)  # li r3, 42; blr
    xex = xexbuild.build(
        0x82000000, 0x82010000, [(xexbuild.SECTION_CODE, code)]
    )
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(xex)
    print(f"wrote {output} ({len(xex)} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

# Dependency and license inventory (M0, issue #1)

Repository under audit: `has207/xenia-edge` at
`3beb2d88a84a0b877f0a0d77e6f6c60350fdd4d2`.

Edge itself is **BSD-3-Clause** (`LICENSE`, "Copyright 2026 Ben Vanik. All
rights reserved. Released under the BSD license"). NXBOX has **no license yet**
(see `README.md`); until one is chosen, NXBOX grants no reuse rights. That is a
project-level decision, not something this audit can settle.

Licenses below were read from each submodule's license file at the pinned commit
where marked *verified*; *upstream* means the project's well-known license was
not re-fetched for that SHA. Both are recorded with the SHA so they can be
re-checked mechanically.

## Submodules pinned by Edge

| Path | Commit | License | Evidence |
| --- | --- | --- | --- |
| `third_party/DirectX-Headers` | `3337475` | MIT | verified |
| `third_party/DirectXShaderCompiler` | `69e54e2` | LLVM Release License (NCSA) | verified |
| `third_party/FFmpeg` | `dfc5a39` | LGPL-2.1-or-later (some files GPL) | verified |
| `third_party/FidelityFX-CAS` | `9fabcc9` | MIT | verified |
| `third_party/FidelityFX-FSR` | `a21ffb8` | MIT | verified |
| `third_party/MoltenVK` | `e9b7bd2` | Apache-2.0 | verified |
| `third_party/SDL3` | `d9d5536` | zlib | verified |
| `third_party/SPIRV-Cross` | `1a61695` | Apache-2.0 | verified |
| `third_party/SPIRV-Headers` | `01e0577` | MIT (Khronos) | verified |
| `third_party/SPIRV-Tools` | `7f2d9ee` | Apache-2.0 | verified |
| `third_party/Vulkan-Headers` | `8864cdc` | Apache-2.0 OR MIT | verified |
| `third_party/VulkanMemoryAllocator` | `1d8f600` | MIT | verified |
| `third_party/asio` | `55684d4` | BSL-1.0 | verified |
| `third_party/boost_context/context` | `d2142b6` | BSL-1.0 | upstream |
| `third_party/capstone` | `66b0843` | BSD-3-Clause | upstream |
| `third_party/catch` | `ee1450f` | BSL-1.0 | verified |
| `third_party/cereal` | `a56bad8` | BSD-3-Clause | verified |
| `third_party/cxxopts` | `f029892` | MIT | verified |
| `third_party/date` | `f94b8f3` | MIT (per-file) | verified |
| `third_party/discord-rpc` | `963aa9f` | MIT | verified |
| `third_party/disruptorplus` | `bf9c70c` | MIT | verified |
| `third_party/fmt` | `407c905` | MIT | verified |
| `third_party/glslang` | `a57276b` | BSD-3-Clause plus others | verified (header says multiple licenses) |
| `third_party/imgui` | `c1aaac6` | MIT | verified |
| `third_party/libusb` | `a61afe5` | LGPL-2.1 | verified |
| `third_party/mbedtls` | `068ff08` | Apache-2.0 OR GPL-2.0-or-later | verified |
| `third_party/mesa` | `eb5c739` | MIT (project license; per-file notices vary) | upstream |
| `third_party/metal-cpp` | `9a8bc57` | Apache-2.0 | verified |
| `third_party/miniaudio` | `9634bed` | Public domain (Unlicense) or MIT-0 | verified |
| `third_party/pugixml` | `b2b4664` | MIT | verified |
| `third_party/rapidjson` | `7c73dd7` | MIT | verified |
| `third_party/snappy` | `6af9287` | BSD-3-Clause | verified |
| `third_party/tomlplusplus` | `708fff7` | MIT | verified |
| `third_party/utfcpp` | `65701fe` | BSL-1.0 | verified |
| `third_party/wxWidgets` | `26a3fe7` | wxWindows Library Licence 3.1 (LGPL-2 + exception) | verified |
| `third_party/xbyak` | `9d8ff37` | BSD-3-Clause | upstream |
| `third_party/xbyak_aarch64` | `59c6a7e` | **Apache-2.0** | verified |
| `third_party/xxhash` | `e626a72` | BSD-2-Clause | verified |
| `third_party/zarchive` | `b467f7a` | MIT-0 | verified |
| `third_party/zlib-ng` | `860e4cf` | zlib | verified |
| `third_party/zstd` | `20707e3` | BSD-3-Clause (GPL-2.0 dual) | verified |

## Vendored code that is not a submodule

| Path | License | Note |
| --- | --- | --- |
| `third_party/llvm` (headers) | Apache-2.0 with LLVM exception | `BitVector.h`, `MathExtras.h`, `Compiler.h` |
| `third_party/half` | MIT | `half.hpp` |
| `third_party/stb` | MIT / public domain | image, sprintf |
| `third_party/fxaa` | NVIDIA FXAA license | `FXAA3_11.h` |
| `third_party/mspack` | LGPL-2.1 | LZX decoder |
| `third_party/microprofile` | Public domain / MIT | profiler |
| `third_party/dxbc` | MIT | DXBC checksum |
| `third_party/renderdoc` | MIT | API header only |
| `third_party/metal-shader-converter` | Apache-2.0, **closed-source binary** | Apple-issued; only headers in repo, dylib downloaded by `xenia-build.py msc` |
| `third_party/clang-format` | Apache-2.0 with LLVM exception | tooling |
| `third_party/binutils` | GPL-2.0 | patches only, not linked |

## What this means for NXBOX

### Safe to reuse in the NRO (with notices)

MIT/BSD/zlib/BSL/Apache-2.0 dependencies: keep the copyright and permission
notices in a `NOTICE`/`LICENSES/` directory in the shipped NRO's distribution.
Apache-2.0 (SPIRV-Cross, SPIRV-Tools, xbyak_aarch64, MoltenVK, mbedtls,
DirectX-Headers) additionally requires a `NOTICE` file if the upstream ships
one, and a statement of changes if files are modified.

### Copyleft items that constrain the design

- **FFmpeg — LGPL-2.1-or-later.** Xenia statically links a trimmed FFmpeg
  (`third_party/CMakeLists.txt`). LGPL-2.1 §6 requires that a user can relink
  the work against a modified FFmpeg. For a statically linked NRO that means
  shipping object files or source for NXBOX's own code, or using a shared
  library path (not practical on Horizon). This must be a deliberate decision,
  not a side effect:
  - Option A: ship NXBOX binaries with the object files/relinkable package
    (complies, adds distribution work).
  - Option B: replace FFmpeg's XMA path with a permissively licensed decoder.
    Xenia's `xma_context_*` variants and `ffmpeg-xenia` config are already
    modular; there is also a `xma_context_fake` for CPU-only runs.
  - Option C: make XMA a load-time optional module for users who build it
    themselves.
  - M0–M2 do not need audio, so this is not a blocker for the speed gate.
- **libusb — LGPL-2.1.** Windows-only in Edge; do not link on Horizon.
- **wxWidgets — LGPL-2 + exception.** Replaced by the NRO shell; do not link.
- **mspack — LGPL-2.1.** Only needed for XEX compression; same relink question
  as FFmpeg if kept.
- **Metal Shader Converter — Apache-2.0, closed source.** Apple-only binary;
  never part of a Horizon build.

### Licenses that surprise people

- `xbyak_aarch64` is **Apache-2.0**, not BSD like `xbyak`. It is the JIT's
  assembler; its notice must ship.
- `zstd` is BSD-3-Clause with a GPL-2.0 dual option; choose BSD-3.
- `mbedtls` is Apache-2.0 OR GPL-2.0-or-later; choose Apache-2.0.
- `SPIRV-Headers` is MIT-style, not Apache-2.0 like the rest of Khronos.
- `zarchive` is MIT-0 (no attribution required), unlike Xenia's own BSD-3.

### Repo hygiene actions

1. NXBOX needs a license decision before it accepts code. Until then, treat this
   repo as all-rights-reserved and do not copy NXBOX files elsewhere.
2. When the first Edge code is imported, add:
   - `LICENSE` for NXBOX (if the owner chooses one),
   - `third_party/README.md` recording upstream URL, pinned SHA, license, and
     local modifications,
   - a `NOTICE` that satisfies Apache-2.0 dependencies,
   - a CI check that re-verifies pinned SHAs (a small script can `git ls-tree`
     the fork and diff against `docs/LICENSES.md`).
3. Do not vendor game data, traces, firmware, or keys. The existing
   `README.md` scope/legal section already says this; keep it accurate.

## Upstream etiquette

Edge's `AGENTS.md` explicitly asks that drive-by PRs not be sent for issues
already on its tracker. NXBOX modifications should live in a fork or a local
patch series with a recorded upstream commit, not as unsolicited PRs.

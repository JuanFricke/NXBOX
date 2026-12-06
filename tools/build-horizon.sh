# Cross-compile the Horizon-portable subset of Xenia Edge.
#
# Usage (from MSYS2 on Windows or a devkitPro shell on Linux):
#   source "$DEVKITPRO/etc/profile.d/devkit-env.sh"
#   tools/build-horizon.sh
#
# Environment:
#   DEVKITPRO        devkitPro root (default /opt/devkitpro)
#   CMAKE_BUILD_TYPE Release (default) or Debug
#
# The script is idempotent: patches are skipped when already applied.

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
EDGE="$ROOT/external/xenia-edge"
PIN=3beb2d88a84a0b877f0a0d77e6f6c60350fdd4d2
BUILD="$ROOT/build/horizon"
: "${CMAKE_BUILD_TYPE:=Release}"

if [ ! -e "$EDGE/.git" ]; then
  echo "error: external/xenia-edge is not initialized; run: git submodule update --init" >&2
  exit 1
fi

head="$(git -C "$EDGE" rev-parse HEAD)"
if [ "$head" != "$PIN" ]; then
  echo "error: Edge is at $head, expected $PIN" >&2
  exit 1
fi

echo "== submodules needed for the minimal build =="
git -C "$EDGE" submodule update --init --depth 1 -- \
  third_party/fmt \
  third_party/date \
  third_party/utfcpp \
  third_party/cxxopts \
  third_party/tomlplusplus \
  third_party/disruptorplus \
  third_party/pugixml \
  third_party/xbyak_aarch64 \
  third_party/xxhash \
  third_party/zlib-ng \
  third_party/boost_context/context \
  third_party/capstone \
  third_party/mbedtls

patch_reverse_applied() {
  dir="$1"
  patch="$2"
  if git -C "$dir" apply --reverse --check "$patch" >/dev/null 2>&1; then
    return 0
  fi
  # Windows checkouts can be CRLF while the patch is LF.
  tmp="$(mktemp)"
  sed 's/$/\r/' "$patch" >"$tmp"
  if git -C "$dir" apply --reverse --check "$tmp" >/dev/null 2>&1; then
    rm -f "$tmp"
    return 0
  fi
  rm -f "$tmp"
  return 1
}

patch_apply_forward() {
  dir="$1"
  patch="$2"
  if git -C "$dir" apply --check "$patch" >/dev/null 2>&1; then
    git -C "$dir" apply "$patch"
    echo "applied: $(basename "$patch")"
    return
  fi

  # Windows checkouts use CRLF while the patch is LF. Retry with a CRLF copy
  # so the same patch works on both LF (Linux) and CRLF (MSYS2) worktrees.
  tmp="$(mktemp)"
  sed 's/$/\r/' "$patch" >"$tmp"
  if git -C "$dir" apply --check "$tmp" >/dev/null 2>&1; then
    git -C "$dir" apply "$tmp"
    echo "applied (CRLF): $(basename "$patch")"
    rm -f "$tmp"
    return
  fi
  rm -f "$tmp"
  echo "error: cannot apply $patch to $dir" >&2
  exit 1
}

# A patch series is sequential: later patches can change the context an
# earlier patch's reverse check looks for (0006 edits the block 0005 adds).
# Find the newest applied patch from the end, then apply only what follows it.
# Checking only the applied prefix also keeps a fully patched tree skippable
# without reversing anything.
apply_series() {
  dir="$1"
  shift
  patches=("$@")
  count=${#patches[@]}
  last_applied=-1
  for ((i = count - 1; i >= 0; i--)); do
    if patch_reverse_applied "$dir" "${patches[i]}"; then
      last_applied=$i
      echo "already applied: $(basename "${patches[i]}")"
      break
    fi
  done
  for ((i = last_applied + 1; i < count; i++)); do
    patch_apply_forward "$dir" "${patches[i]}"
  done
}

apply_series "$EDGE" \
  "$ROOT/patches/xenia-edge/0001-horizon-minimal-build.patch" \
  "$ROOT/patches/xenia-edge/0002-a64-code-cache-virtual-flush.patch" \
  "$ROOT/patches/xenia-edge/0003-horizon-jit-trampolines.patch" \
  "$ROOT/patches/xenia-edge/0004-gcc16-kernel-version.patch" \
  "$ROOT/patches/xenia-edge/0005-horizon-guest-page-table.patch" \
  "$ROOT/patches/xenia-edge/0006-horizon-page-table-memory.patch" \
  "$ROOT/patches/xenia-edge/0007-horizon-xex-loader-probe.patch" \
  "$ROOT/patches/xenia-edge/0008-horizon-stfs-timegm.patch" \
  "$ROOT/patches/xenia-edge/0009-horizon-page-table-lookup-scratch.patch" \
  "$ROOT/patches/xenia-edge/0010-horizon-null-mmio-lookup.patch" \
  "$ROOT/patches/xenia-edge/0011-horizon-kernel-lite.patch" \
  "$ROOT/patches/xenia-edge/0012-horizon-content-manager-lite.patch" \
  "$ROOT/patches/xenia-edge/0013-horizon-page-table-bias.patch" \
  "$ROOT/patches/xenia-edge/0014-horizon-kernel-module-lite.patch" \
  "$ROOT/patches/xenia-edge/0015-horizon-guest-thread-lite.patch" \
  "$ROOT/patches/xenia-edge/0016-horizon-guest-scheduler-lite.patch"
apply_series "$EDGE/third_party/xbyak_aarch64" \
  "$ROOT/patches/xbyak-aarch64/0001-horizon-port.patch"

: "${DEVKITPRO:=/opt/devkitpro}"
export DEVKITPRO

if [ ! -f "$DEVKITPRO/cmake/Switch.cmake" ]; then
  echo "error: $DEVKITPRO/cmake/Switch.cmake not found (install switch-cmake)" >&2
  exit 1
fi

echo "== configure =="
cmake -S "$EDGE" -B "$BUILD" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ROOT/cmake/toolchains/horizon.cmake" \
  -DCMAKE_BUILD_TYPE="$CMAKE_BUILD_TYPE" \
  -DXENIA_HORIZON_MINIMAL=ON \
  -DXENIA_HORIZON_CPU=ON \
  -DXENIA_ENABLE_LTO=OFF

echo "== build =="
cmake --build "$BUILD" --target \
  xenia-base xenia-cpu xenia-cpu-backend-a64

echo "== artifacts =="
ls -l "$BUILD"/obj/Horizon/*.a

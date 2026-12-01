cmake_minimum_required(VERSION 3.20)
project(nxbox C CXX)

# Horizon-only project. Configure with:
#   cmake -S . -B build/shell -G Ninja \
#     -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/horizon.cmake
#
# The emulator core is built separately from external/xenia-edge by
# tools/build-horizon.sh until the _horizon platform layer exists.

add_subdirectory(shell)

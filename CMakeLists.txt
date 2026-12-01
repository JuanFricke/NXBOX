cmake_minimum_required(VERSION 3.20)
project(nxbox C CXX)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "NintendoSwitch")
  message(FATAL_ERROR
    "This project builds Horizon NROs. Configure with:\n"
    "  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/horizon.cmake")
endif()

# Horizon-only project. Configure with:
#   cmake -S . -B build/shell -G Ninja \
#     -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/horizon.cmake
#
# The emulator core is built separately from external/xenia-edge by
# tools/build-horizon.sh. Link probes against those archives are opt-in so a
# plain shell build does not require the Edge build tree.
option(NXBOX_LINK_EDGE "Build probes that link the Edge archives" OFF)

add_subdirectory(shell)
add_subdirectory(platform)

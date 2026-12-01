# Link test: xenia-base + nxbox-platform -> NRO.
#
# The Edge archive is produced by tools/build-horizon.sh (not by this CMake
# project). Point NXBOX_EDGE_BUILD_DIR at that build tree.

set(NXBOX_EDGE_BUILD_DIR "${CMAKE_SOURCE_DIR}/build/horizon" CACHE PATH
    "Edge build directory produced by tools/build-horizon.sh")

set(_xenia_base "${NXBOX_EDGE_BUILD_DIR}/obj/Horizon/libxenia-base.a")
if(NOT EXISTS "${_xenia_base}")
  message(FATAL_ERROR
    "Missing ${_xenia_base}. Run tools/build-horizon.sh first, or set "
    "NXBOX_EDGE_BUILD_DIR.")
endif()

add_library(xenia-base STATIC IMPORTED)
set_target_properties(xenia-base PROPERTIES IMPORTED_LOCATION "${_xenia_base}")

add_executable(nxbox-linktest main.cpp)
target_compile_features(nxbox-linktest PRIVATE cxx_std_20)
target_link_libraries(nxbox-linktest PRIVATE xenia-base nxbox-platform)

nx_create_nro(nxbox-linktest)

# Diagnostic: pull every object from the CPU archives so the linker reports
# the full host-layer gap list. Never part of the default build.
set(_xenia_cpu "${NXBOX_EDGE_BUILD_DIR}/obj/Horizon/libxenia-cpu.a")
set(_xenia_a64 "${NXBOX_EDGE_BUILD_DIR}/obj/Horizon/libxenia-cpu-backend-a64.a")
if(EXISTS "${_xenia_cpu}" AND EXISTS "${_xenia_a64}")
  add_library(xenia-cpu STATIC IMPORTED)
  set_target_properties(xenia-cpu PROPERTIES IMPORTED_LOCATION "${_xenia_cpu}")
  add_library(xenia-cpu-backend-a64 STATIC IMPORTED)
  set_target_properties(xenia-cpu-backend-a64 PROPERTIES
    IMPORTED_LOCATION "${_xenia_a64}")

  add_executable(nxbox-cpu-scan EXCLUDE_FROM_ALL
    scan_main.cpp
    xex_stub.cc
  )
  target_link_libraries(nxbox-cpu-scan PRIVATE
    "-Wl,--whole-archive"
    xenia-cpu
    xenia-cpu-backend-a64
    "-Wl,--no-whole-archive"
    nxbox-core
    xenia-base
    nxbox-platform
    nxbox-xbyak)
endif()

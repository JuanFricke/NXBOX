# Guest scheduler probe: a generated XEX creates a second guest thread through
# ExCreateThread, waits for its KTHREAD, and both threads exit.

set(NXBOX_EDGE_BUILD_DIR "${CMAKE_SOURCE_DIR}/build/horizon" CACHE PATH
    "Edge build directory produced by tools/build-horizon.sh")

set(_xenia_base "${NXBOX_EDGE_BUILD_DIR}/obj/Horizon/libxenia-base.a")
set(_xenia_cpu "${NXBOX_EDGE_BUILD_DIR}/obj/Horizon/libxenia-cpu.a")
set(_xenia_a64 "${NXBOX_EDGE_BUILD_DIR}/obj/Horizon/libxenia-cpu-backend-a64.a")
if(NOT EXISTS "${_xenia_base}" OR NOT EXISTS "${_xenia_cpu}" OR
   NOT EXISTS "${_xenia_a64}")
  message(FATAL_ERROR
    "Missing Edge archives under ${NXBOX_EDGE_BUILD_DIR}. Run "
    "tools/build-horizon.sh first, or set NXBOX_EDGE_BUILD_DIR.")
endif()

add_library(xenia-base-threadschedtest STATIC IMPORTED)
set_target_properties(xenia-base-threadschedtest PROPERTIES
  IMPORTED_LOCATION "${_xenia_base}")
add_library(xenia-cpu-threadschedtest STATIC IMPORTED)
set_target_properties(xenia-cpu-threadschedtest PROPERTIES
  IMPORTED_LOCATION "${_xenia_cpu}")
add_library(xenia-a64-threadschedtest STATIC IMPORTED)
set_target_properties(xenia-a64-threadschedtest PROPERTIES
  IMPORTED_LOCATION "${_xenia_a64}")

add_executable(nxbox-threadschedtest
  main.cpp
  ../kerneltest/kernel_runtime_stub.cc
  ../kerneltest/lzx_stub.cc
)
target_compile_features(nxbox-threadschedtest PRIVATE cxx_std_20)
target_link_options(nxbox-threadschedtest PRIVATE -Wl,--gc-sections)
target_link_libraries(nxbox-threadschedtest PRIVATE
  "-Wl,--start-group"
  nxbox-kernel-lite
  nxbox-core
  nxbox-vfs
  nxbox-platform
  xenia-a64-threadschedtest
  xenia-cpu-threadschedtest
  xenia-base-threadschedtest
  nxbox-xbyak
  nxbox-mbedtls
  "-Wl,--end-group"
)

nx_create_nro(nxbox-threadschedtest)

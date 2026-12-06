# XAM launch-data probe: a guest XEX imports the two XamLoader launch-data
# exports and receives the 0x34-byte record through the normal import path.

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

add_library(xenia-base-xamlaunchtest STATIC IMPORTED)
set_target_properties(xenia-base-xamlaunchtest PROPERTIES
  IMPORTED_LOCATION "${_xenia_base}")
add_library(xenia-cpu-xamlaunchtest STATIC IMPORTED)
set_target_properties(xenia-cpu-xamlaunchtest PROPERTIES
  IMPORTED_LOCATION "${_xenia_cpu}")
add_library(xenia-a64-xamlaunchtest STATIC IMPORTED)
set_target_properties(xenia-a64-xamlaunchtest PROPERTIES
  IMPORTED_LOCATION "${_xenia_a64}")

add_executable(nxbox-xamlaunchtest
  main.cpp
  ../kerneltest/kernel_runtime_stub.cc
  ../kerneltest/lzx_stub.cc
)
target_compile_features(nxbox-xamlaunchtest PRIVATE cxx_std_20)
target_link_options(nxbox-xamlaunchtest PRIVATE -Wl,--gc-sections)
target_link_libraries(nxbox-xamlaunchtest PRIVATE
  "-Wl,--start-group"
  nxbox-kernel-lite
  nxbox-core
  nxbox-vfs
  nxbox-platform
  xenia-a64-xamlaunchtest
  xenia-cpu-xamlaunchtest
  xenia-base-xamlaunchtest
  nxbox-xbyak
  nxbox-mbedtls
  "-Wl,--end-group"
)

nx_create_nro(nxbox-xamlaunchtest)

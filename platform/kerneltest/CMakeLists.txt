# Kernel-path probe: real KernelState/UserModule load a generated XEX and run
# its entry point on the A64 backend.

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

add_library(xenia-base-kerneltest STATIC IMPORTED)
set_target_properties(xenia-base-kerneltest PROPERTIES
  IMPORTED_LOCATION "${_xenia_base}")
add_library(xenia-cpu-kerneltest STATIC IMPORTED)
set_target_properties(xenia-cpu-kerneltest PROPERTIES
  IMPORTED_LOCATION "${_xenia_cpu}")
add_library(xenia-a64-kerneltest STATIC IMPORTED)
set_target_properties(xenia-a64-kerneltest PROPERTIES
  IMPORTED_LOCATION "${_xenia_a64}")

add_executable(nxbox-kerneltest
  main.cpp
  kernel_runtime_stub.cc
  lzx_stub.cc
)
target_compile_features(nxbox-kerneltest PRIVATE cxx_std_20)
target_link_options(nxbox-kerneltest PRIVATE -Wl,--gc-sections)
target_link_libraries(nxbox-kerneltest PRIVATE
  "-Wl,--start-group"
  nxbox-kernel-lite
  nxbox-core
  nxbox-vfs
  nxbox-platform
  xenia-a64-kerneltest
  xenia-cpu-kerneltest
  xenia-base-kerneltest
  nxbox-xbyak
  nxbox-mbedtls
  "-Wl,--end-group"
)

nx_create_nro(nxbox-kerneltest)

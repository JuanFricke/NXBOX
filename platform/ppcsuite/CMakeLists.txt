# Multi-instruction PPC suite: load a generated XEX and call each function.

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

add_library(xenia-base-ppcsuite STATIC IMPORTED)
set_target_properties(xenia-base-ppcsuite PROPERTIES
  IMPORTED_LOCATION "${_xenia_base}")
add_library(xenia-cpu-ppcsuite STATIC IMPORTED)
set_target_properties(xenia-cpu-ppcsuite PROPERTIES
  IMPORTED_LOCATION "${_xenia_cpu}")
add_library(xenia-a64-ppcsuite STATIC IMPORTED)
set_target_properties(xenia-a64-ppcsuite PROPERTIES
  IMPORTED_LOCATION "${_xenia_a64}")

add_executable(nxbox-ppcsuite
  main.cpp
  ${CMAKE_SOURCE_DIR}/platform/xextest/stubs.cc
  ${CMAKE_SOURCE_DIR}/external/xenia-edge/src/xenia/cpu/xex_module.cc
)
target_compile_features(nxbox-ppcsuite PRIVATE cxx_std_20)
target_include_directories(nxbox-ppcsuite PRIVATE
  ${CMAKE_SOURCE_DIR}/external/xenia-edge/third_party/mbedtls/include
  ${CMAKE_SOURCE_DIR}/external/xenia-edge/third_party/mbedtls-xenia
)
target_link_libraries(nxbox-ppcsuite PRIVATE
  "-Wl,--start-group"
  nxbox-platform
  nxbox-core
  xenia-a64-ppcsuite
  xenia-cpu-ppcsuite
  xenia-base-ppcsuite
  nxbox-xbyak
  nxbox-mbedtls
  "-Wl,--end-group"
)

nx_create_nro(nxbox-ppcsuite)

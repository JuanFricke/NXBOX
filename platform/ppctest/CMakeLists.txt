# PPC execution probe: one translated guest function through the page table.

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

add_library(xenia-base-ppctest STATIC IMPORTED)
set_target_properties(xenia-base-ppctest PROPERTIES
  IMPORTED_LOCATION "${_xenia_base}")
add_library(xenia-cpu-ppctest STATIC IMPORTED)
set_target_properties(xenia-cpu-ppctest PROPERTIES
  IMPORTED_LOCATION "${_xenia_cpu}")
add_library(xenia-a64-ppctest STATIC IMPORTED)
set_target_properties(xenia-a64-ppctest PROPERTIES
  IMPORTED_LOCATION "${_xenia_a64}")

add_executable(nxbox-ppctest
  main.cpp
  ${CMAKE_SOURCE_DIR}/platform/linktest/xex_stub.cc
)
target_compile_features(nxbox-ppctest PRIVATE cxx_std_20)
target_link_libraries(nxbox-ppctest PRIVATE
  "-Wl,--start-group"
  nxbox-platform
  nxbox-core
  xenia-a64-ppctest
  xenia-cpu-ppctest
  xenia-base-ppctest
  nxbox-xbyak
  "-Wl,--end-group"
)

nx_create_nro(nxbox-ppctest)

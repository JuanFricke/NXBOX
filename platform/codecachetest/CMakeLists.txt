# Code cache probe: A64CodeCache on libnx jitCreate.
#
# Links the Horizon platform layer, the Edge a64 archive (FillCode /
# FlushCodeRange) and xenia-base. The archive comes from
# tools/build-horizon.sh; point NXBOX_EDGE_BUILD_DIR at that build tree.

set(NXBOX_EDGE_BUILD_DIR "${CMAKE_SOURCE_DIR}/build/horizon" CACHE PATH
    "Edge build directory produced by tools/build-horizon.sh")

set(_xenia_base "${NXBOX_EDGE_BUILD_DIR}/obj/Horizon/libxenia-base.a")
set(_xenia_a64 "${NXBOX_EDGE_BUILD_DIR}/obj/Horizon/libxenia-cpu-backend-a64.a")
if(NOT EXISTS "${_xenia_base}" OR NOT EXISTS "${_xenia_a64}")
  message(FATAL_ERROR
    "Missing Edge archives under ${NXBOX_EDGE_BUILD_DIR}. Run "
    "tools/build-horizon.sh first, or set NXBOX_EDGE_BUILD_DIR.")
endif()

# Unique imported target names: linktest/CMakeLists.txt owns xenia-base.
add_library(xenia-base-codecache STATIC IMPORTED)
set_target_properties(xenia-base-codecache PROPERTIES
  IMPORTED_LOCATION "${_xenia_base}")
add_library(xenia-a64-codecache STATIC IMPORTED)
set_target_properties(xenia-a64-codecache PROPERTIES
  IMPORTED_LOCATION "${_xenia_a64}")

add_executable(nxbox-codecachetest main.cpp)
target_compile_features(nxbox-codecachetest PRIVATE cxx_std_20)
# The archives reference each other in both directions (platform -> FillCode,
# xenia-base -> Clock/threading), so resolve them as one group.
target_link_libraries(nxbox-codecachetest PRIVATE
  "-Wl,--start-group"
  nxbox-platform
  xenia-a64-codecache
  xenia-base-codecache
  "-Wl,--end-group"
)

nx_create_nro(nxbox-codecachetest)

# GOD directory/package discovery and GameInfo.bin metadata probe.

set(NXBOX_EDGE_BUILD_DIR "${CMAKE_SOURCE_DIR}/build/horizon" CACHE PATH
    "Edge build directory produced by tools/build-horizon.sh")

set(_xenia_base "${NXBOX_EDGE_BUILD_DIR}/obj/Horizon/libxenia-base.a")
if(NOT EXISTS "${_xenia_base}")
  message(FATAL_ERROR
    "Missing ${_xenia_base}. Run tools/build-horizon.sh first, or set "
    "NXBOX_EDGE_BUILD_DIR.")
endif()

add_library(xenia-base-contenttest STATIC IMPORTED)
set_target_properties(xenia-base-contenttest PROPERTIES
  IMPORTED_LOCATION "${_xenia_base}")

add_executable(nxbox-contenttest main.cpp)
target_compile_features(nxbox-contenttest PRIVATE cxx_std_20)
target_link_libraries(nxbox-contenttest PRIVATE
  "-Wl,--start-group"
  nxbox-vfs
  nxbox-platform
  xenia-base-contenttest
  "-Wl,--end-group"
)

nx_create_nro(nxbox-contenttest)

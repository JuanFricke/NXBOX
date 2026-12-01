add_library(nxbox-platform STATIC
  src/clock_horizon.cc
  src/memory_horizon.cc
)

target_compile_features(nxbox-platform PRIVATE cxx_std_20)
target_include_directories(nxbox-platform PUBLIC
  ${CMAKE_SOURCE_DIR}/external/xenia-edge
  ${CMAKE_SOURCE_DIR}/external/xenia-edge/src
)

add_subdirectory(probe)

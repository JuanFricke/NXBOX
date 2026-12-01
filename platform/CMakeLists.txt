add_library(nxbox-platform STATIC
  src/clock_horizon.cc
  src/debugging_horizon.cc
  src/filesystem_horizon.cc
  src/libc_horizon.cc
  src/mapped_memory_horizon.cc
  src/memory_horizon.cc
  src/threading_horizon.cc
)

target_compile_features(nxbox-platform PRIVATE cxx_std_20)
target_include_directories(nxbox-platform PUBLIC
  ${CMAKE_SOURCE_DIR}/external/xenia-edge
  ${CMAKE_SOURCE_DIR}/external/xenia-edge/src
)

# Edge's guest-memory implementation lives in the loose xenia-core sources,
# which the minimal build does not include by default.
add_library(nxbox-core STATIC
  ${CMAKE_SOURCE_DIR}/external/xenia-edge/src/xenia/memory.cc
)
target_compile_features(nxbox-core PRIVATE cxx_std_20)
target_link_libraries(nxbox-core PUBLIC nxbox-platform)

# xbyak_aarch64 is a compiled library in Edge's build; the minimal third-party
# path stubbed it as INTERFACE. util_impl.cpp is omitted on Horizon (no OS
# branch); the JIT never uses xbyak's CPU probe here.
set(_xbyak "${CMAKE_SOURCE_DIR}/external/xenia-edge/third_party/xbyak_aarch64")
add_library(nxbox-xbyak STATIC
  ${_xbyak}/src/xbyak_aarch64_impl.cpp
)
target_include_directories(nxbox-xbyak PUBLIC
  ${_xbyak}
  ${_xbyak}/src
  ${_xbyak}/xbyak_aarch64
)
target_compile_options(nxbox-xbyak PRIVATE -w)

add_subdirectory(probe)
add_subdirectory(mappedtest)
add_subdirectory(threadtest)
add_subdirectory(jitprobe)
if(NXBOX_LINK_EDGE)
  add_subdirectory(linktest)
endif()

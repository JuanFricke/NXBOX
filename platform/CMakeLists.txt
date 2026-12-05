enable_language(ASM)

add_library(nxbox-platform STATIC
  src/a64_code_cache_horizon.cc
  src/capstone_horizon.cc
  src/clock_horizon.cc
  src/debugging_horizon.cc
  src/exception_handler_horizon.cc
  src/fiber_horizon.cc
  src/fiber_switch_arm64.S
  src/filesystem_horizon.cc
  src/guest_memory_horizon.cc
  src/libc_horizon.cc
  src/mapped_memory_horizon.cc
  src/memory_horizon.cc
  src/profiling_horizon.cc
  src/stack_walker_horizon.cc
  src/threading_horizon.cc
)

target_compile_features(nxbox-platform PRIVATE cxx_std_20)
# Edge's minimal third-party fmt target is header-only. Sources that include
# Edge headers directly (platform, probes) must opt in too, or they reference
# out-of-line fmt symbols and pull unrelated Edge objects into the link.
target_compile_definitions(nxbox-platform PUBLIC FMT_HEADER_ONLY)
target_include_directories(nxbox-platform PUBLIC
  ${CMAKE_SOURCE_DIR}/external/xenia-edge
  ${CMAKE_SOURCE_DIR}/external/xenia-edge/src
  ${CMAKE_CURRENT_SOURCE_DIR}/src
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
add_subdirectory(pagetabletest)
add_subdirectory(aliasprobe)
add_subdirectory(guestmemtest)
add_subdirectory(memorytest)
add_subdirectory(ppctest)
add_subdirectory(xextest)
if(NXBOX_LINK_EDGE)
  add_subdirectory(linktest)
  add_subdirectory(codecachetest)
  add_subdirectory(backendtest)
endif()

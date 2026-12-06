enable_language(ASM)

add_library(nxbox-platform STATIC
  src/a64_code_cache_horizon.cc
  src/capstone_horizon.cc
  src/clock_horizon.cc
  src/content_package_horizon.cc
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

# The VFS subset needed to mount an installed-content package (STFS/SVOD).
# These are Edge's real device, entry and file implementations, not a parser
# copy; the full VFS target is not in the Horizon minimal build. Compile them
# here so the loader and the STFS probe share one path.
set(_edge "${CMAKE_SOURCE_DIR}/external/xenia-edge")
add_library(nxbox-vfs STATIC
  ${_edge}/src/xenia/vfs/device.cc
  ${_edge}/src/xenia/vfs/entry.cc
  ${_edge}/src/xenia/vfs/virtual_file_system.cc
  ${_edge}/src/xenia/vfs/devices/host_path_device.cc
  ${_edge}/src/xenia/vfs/devices/host_path_entry.cc
  ${_edge}/src/xenia/vfs/devices/host_path_file.cc
  ${_edge}/src/xenia/vfs/devices/xcontent_container_device.cc
  ${_edge}/src/xenia/vfs/devices/xcontent_container_entry.cc
  ${_edge}/src/xenia/vfs/devices/xcontent_container_file.cc
  ${_edge}/src/xenia/vfs/devices/xcontent_devices/stfs_container_device.cc
  ${_edge}/src/xenia/vfs/devices/xcontent_devices/stfs_container_entry.cc
  ${_edge}/src/xenia/vfs/devices/xcontent_devices/stfs_container_file.cc
  ${_edge}/src/xenia/vfs/devices/xcontent_devices/svod_container_device.cc
  ${_edge}/src/xenia/vfs/devices/xcontent_devices/svod_container_entry.cc
  ${_edge}/src/xenia/vfs/devices/xcontent_devices/svod_container_file.cc
  ${_edge}/src/xenia/kernel/xam/indie_game.cc
  ${_edge}/third_party/pugixml/src/pugixml.cpp
)
target_compile_features(nxbox-vfs PRIVATE cxx_std_20)
target_link_libraries(nxbox-vfs PUBLIC nxbox-platform)

# Reduced kernel path: the real KernelState/UserModule/XModule/XObject code,
# the module table and XEX loader, plus ContentManager/system.manifest for the
# content-to-launcher slice. XENIA_HORIZON_KERNEL_LITE selects a loader-only
# KernelState constructor (Memory/Processor/VFS, no Emulator, XAM or guest
# scheduler) and keeps ContentManager off the UI game library. Function
# sections let the linker drop the full-kernel paths these slices do not use.
add_library(nxbox-kernel-lite STATIC
  src/launch_data_module_horizon.cc
  src/xboxkrnl_threading_horizon.cc
  ${_edge}/src/xenia/kernel/kernel_state.cc
  ${_edge}/src/xenia/kernel/kernel_flags.cc
  ${_edge}/src/xenia/kernel/guest_scheduler.cc
  ${_edge}/src/xenia/kernel/kernel_module.cc
  ${_edge}/src/xenia/kernel/user_module.cc
  ${_edge}/src/xenia/kernel/xmodule.cc
  ${_edge}/src/xenia/kernel/xobject.cc
  ${_edge}/src/xenia/kernel/xthread.cc
  ${_edge}/src/xenia/kernel/util/native_list.cc
  ${_edge}/src/xenia/kernel/util/object_table.cc
  ${_edge}/src/xenia/kernel/xam/content_manager.cc
  ${_edge}/src/xenia/kernel/xam/system_manifest.cc
  ${_edge}/src/xenia/kernel/xam/user_data.cc
  ${_edge}/src/xenia/kernel/xam/user_settings.cc
  ${_edge}/src/xenia/cpu/xex_module.cc
)
target_compile_features(nxbox-kernel-lite PRIVATE cxx_std_20)
target_compile_definitions(nxbox-kernel-lite PUBLIC XENIA_HORIZON_KERNEL_LITE=1)
target_compile_options(nxbox-kernel-lite PRIVATE
  -ffunction-sections
  -fdata-sections
)
target_link_libraries(nxbox-kernel-lite PUBLIC
  nxbox-platform
  nxbox-vfs
  nxbox-mbedtls
)

# The XEX loader needs real AES-CBC and SHA-1. Only the modules in
# xenia_mbedtls_config.h are built; no TLS, entropy or networking.
set(_mbedtls "${_edge}/third_party/mbedtls")
add_library(nxbox-mbedtls STATIC
  ${_mbedtls}/library/aes.c
  ${_mbedtls}/library/sha1.c
  ${_mbedtls}/library/platform_util.c
)
target_include_directories(nxbox-mbedtls PUBLIC
  ${_mbedtls}/include
  ${_edge}/third_party/mbedtls-xenia
)
target_compile_definitions(nxbox-mbedtls PRIVATE
  MBEDTLS_CONFIG_FILE="xenia_mbedtls_config.h"
)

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
add_subdirectory(ppcsuite)
add_subdirectory(xextest)
add_subdirectory(kerneltest)
add_subdirectory(threadschedtest)
add_subdirectory(launchertest)
add_subdirectory(xamlaunchtest)
add_subdirectory(stfstest)
add_subdirectory(contenttest)
add_subdirectory(gputest)
if(NXBOX_LINK_EDGE)
  add_subdirectory(linktest)
  add_subdirectory(codecachetest)
  add_subdirectory(backendtest)
endif()

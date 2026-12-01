# NXBOX Horizon toolchain (devkitA64 + libnx).
#
# devkitPro ships a CMake platform for the Switch; this file only validates the
# environment and forwards to it. Usage from a shell with DEVKITPRO set:
#
#   cmake -S <source> -B build/horizon -G Ninja \
#     -DCMAKE_TOOLCHAIN_FILE=<repo>/cmake/toolchains/horizon.cmake
#
# The platform sets:
#   - compiler:    aarch64-none-elf-g{cc,c++} from devkitA64
#   - arch flags:  -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft
#   - TLS model:   local-exec (single NRO image)
#   - PIE, libnx include/lib paths, -lnx -lm, switch.specs
#   - helpers:     nx_create_nro(), nx_create_exefs(), nx_add_shader_program()
#
# Cortex-A57 is ARMv8.0. The platform's +crc+crypto is safe on A57; LSE is not,
# and must stay runtime-gated in the JIT.

if(NOT DEFINED ENV{DEVKITPRO})
  message(FATAL_ERROR
    "DEVKITPRO is not set. Install devkitPro (switch-dev) and run:\n"
    "  source \"$DEVKITPRO/etc/profile.d/devkit-env.sh\"   # MSYS2/POSIX\n"
    "or set DEVKITPRO to the devkitPro root before configuring.")
endif()

set(DEVKITPRO "$ENV{DEVKITPRO}" CACHE PATH "devkitPro installation root")

if(NOT EXISTS "${DEVKITPRO}/cmake/Switch.cmake")
  message(FATAL_ERROR
    "Missing ${DEVKITPRO}/cmake/Switch.cmake. Install the 'switch-cmake' package.")
endif()

include("${DEVKITPRO}/cmake/Switch.cmake")

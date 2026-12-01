// LINK-PROBE ONLY. Not a loader, not product code.
//
// xex_module.cc is excluded from the Horizon CPU build because it includes
// emulator.h and hits the GCC 16 anonymous-union issue in kernel_state.h
// (see docs/BUILD_HORIZON.md). The CPU archives still reference these three
// symbols, so this file lets the link probe resolve them and prove that
// everything else in xenia-cpu is satisfied by the platform layer.
//
// Replace with the real loader in M5 (#11); do not ship this stub.

#include "xenia/cpu/xex_module.h"

namespace xe {
namespace cpu {

XexModule::~XexModule() = default;

bool XexModule::GetOptHeader(xex2_header_keys key, void** out_ptr) const {
  (void)key;
  (void)out_ptr;
  return false;
}

InfoCacheFlags* XexModule::GetInstructionAddressFlags(uint32_t guest_addr) {
  (void)guest_addr;
  return nullptr;
}

}  // namespace cpu
}  // namespace xe

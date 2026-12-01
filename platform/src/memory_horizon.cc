#include "xenia/base/memory.h"

#include <switch.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <malloc.h>

// newlib declares posix_memalign() but does not provide it in this toolchain.
// Edge's AlignedAlloc() template depends on it, so supply a small shim.
extern "C" int posix_memalign(void** memptr, size_t alignment, size_t size) {
  if (!memptr) {
    return EINVAL;
  }
  if (alignment < sizeof(void*) || (alignment & (alignment - 1)) != 0) {
    return EINVAL;
  }
  void* result = memalign(alignment, size);
  if (!result) {
    return ENOMEM;
  }
  *memptr = result;
  return 0;
}

// Horizon slice 1.
//
// What works: anonymous heap allocations (aligned, committed, zeroed) and
// RW no-op protection. What does not: fixed-address reservations, page
// permissions other than RW, decommit, and shared-memory views. Those need the
// guest-memory decisions from issue #15, so they fail explicitly instead of
// pretending to succeed.

namespace xe {
namespace memory {
namespace {

void WarnOnce(const char* message) {
  static const char* last = nullptr;
  if (last != message) {
    last = message;
    svcOutputDebugString(message, std::strlen(message));
  }
}

}  // namespace

size_t page_size() { return 0x1000; }

size_t allocation_granularity() { return 0x1000; }

bool IsWritableExecutableMemorySupported() { return false; }

bool IsWritableExecutableMemoryPreferred() { return false; }

void* AllocFixed(void* base_address, size_t length,
                 AllocationType allocation_type, PageAccess access) {
  if (!length) {
    return nullptr;
  }
  if (base_address) {
    // Horizon cannot reserve a chosen virtual range from EL0. Returning the
    // requested address would silently break Xenia's view layout.
    WarnOnce("NXBOX: AllocFixed at a fixed address is unsupported\n");
    return nullptr;
  }
  if ((static_cast<int>(allocation_type) &
       static_cast<int>(AllocationType::kCommit)) == 0) {
    // Reserve-only cannot be represented without committing the pages.
    WarnOnce("NXBOX: AllocFixed reserve-only is unsupported\n");
    return nullptr;
  }
  if (access != PageAccess::kReadWrite) {
    WarnOnce("NXBOX: AllocFixed only supports RW heap pages\n");
    return nullptr;
  }

  void* result = nullptr;
  const size_t aligned_length = (length + page_size() - 1) & ~(page_size() - 1);
  if (posix_memalign(&result, page_size(), aligned_length) != 0) {
    return nullptr;
  }
  std::memset(result, 0, aligned_length);
  return result;
}

bool DeallocFixed(void* base_address, size_t length,
                  DeallocationType deallocation_type) {
  (void)length;
  if (!base_address) {
    return false;
  }
  if (deallocation_type != DeallocationType::kRelease) {
    WarnOnce("NXBOX: DeallocFixed decommit is unsupported\n");
    return false;
  }
  std::free(base_address);
  return true;
}

bool Protect(void* base_address, size_t length, PageAccess access,
             PageAccess* out_old_access) {
  if (out_old_access) {
    *out_old_access = PageAccess::kReadWrite;
  }
  if (!base_address || !length) {
    return false;
  }
  // Heap pages are RW and Horizon has no mprotect. Accept only the no-op case.
  return access == PageAccess::kReadWrite;
}

bool QueryProtect(void* base_address, size_t& length, PageAccess& access_out) {
  if (!base_address || !length) {
    return false;
  }
  access_out = PageAccess::kReadWrite;
  return true;
}

}  // namespace memory
}  // namespace xe

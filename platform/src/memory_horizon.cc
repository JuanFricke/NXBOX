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

// File-backed views (the guest-memory aliasing path).
//
// These are intentionally honest failures, not silent heap copies: Xenia's
// guest layout relies on the same bytes being visible through several views.
// The strategy is issue #15. MappedMemory, which only needs file *contents*,
// has its own implementation in mapped_memory_horizon.cc.
FileMappingHandle CreateFileMappingHandle(const std::filesystem::path& path,
                                          size_t length, PageAccess access,
                                          bool commit) {
  (void)path;
  (void)length;
  (void)access;
  (void)commit;
  WarnOnce("NXBOX: CreateFileMappingHandle is unsupported\n");
  return kFileMappingHandleInvalid;
}

void CloseFileMappingHandle(FileMappingHandle handle,
                            const std::filesystem::path& path) {
  (void)handle;
  (void)path;
}

void* MapFileView(FileMappingHandle handle, void* base_address, size_t length,
                  PageAccess access, size_t file_offset) {
  (void)handle;
  (void)base_address;
  (void)length;
  (void)access;
  (void)file_offset;
  WarnOnce("NXBOX: MapFileView is unsupported\n");
  return nullptr;
}

bool UnmapFileView(FileMappingHandle handle, void* base_address,
                   size_t length) {
  (void)handle;
  (void)base_address;
  (void)length;
  return false;
}

bool ReserveFileViewPages(void* base_address, size_t length) {
  (void)base_address;
  (void)length;
  WarnOnce("NXBOX: ReserveFileViewPages is unsupported\n");
  return false;
}

void* MapFileViewPages(FileMappingHandle handle, void* base_address,
                       size_t length, PageAccess access, size_t file_offset) {
  (void)handle;
  (void)base_address;
  (void)length;
  (void)access;
  (void)file_offset;
  return nullptr;
}

bool ReleaseFileViewPages(FileMappingHandle handle, void* base_address,
                          size_t length) {
  (void)handle;
  (void)base_address;
  (void)length;
  return false;
}

namespace {

struct HorizonJitBuffer {
  Jit jit{};
};

}  // namespace

JitBufferHandle CreateJitBuffer(size_t length, void** write_base_out,
                                void** execute_base_out) {
  if (!length || !write_base_out || !execute_base_out) {
    return kJitBufferHandleInvalid;
  }
  auto* buffer =
      static_cast<HorizonJitBuffer*>(std::malloc(sizeof(HorizonJitBuffer)));
  if (!buffer) {
    return kJitBufferHandleInvalid;
  }
  std::memset(buffer, 0, sizeof(*buffer));
  Result rc = jitCreate(&buffer->jit, length);
  if (R_FAILED(rc)) {
    std::free(buffer);
    return kJitBufferHandleInvalid;
  }
  // Make the RX view live once. The caller writes through the RW alias and
  // does per-range cache maintenance; see a64_backend.cc.
  rc = jitTransitionToExecutable(&buffer->jit);
  if (R_FAILED(rc)) {
    jitClose(&buffer->jit);
    std::free(buffer);
    return kJitBufferHandleInvalid;
  }
  *write_base_out = jitGetRwAddr(&buffer->jit);
  *execute_base_out = jitGetRxAddr(&buffer->jit);
  return buffer;
}

void DestroyJitBuffer(JitBufferHandle handle) {
  auto* buffer = static_cast<HorizonJitBuffer*>(handle);
  if (!buffer) {
    return;
  }
  jitClose(&buffer->jit);
  std::free(buffer);
}

}  // namespace memory
}  // namespace xe

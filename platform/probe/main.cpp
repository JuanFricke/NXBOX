#include <switch.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "xenia/base/memory.h"

namespace {

FILE* g_file = nullptr;

void Line(const char* fmt, ...) {
  char buffer[512];
  va_list args;
  va_start(args, fmt);
  vsnprintf(buffer, sizeof(buffer), fmt, args);
  va_end(args);

  if (g_file) {
    fprintf(g_file, "%s\n", buffer);
    fflush(g_file);
    fsync(fileno(g_file));
  }
  svcOutputDebugString(buffer, std::strlen(buffer));
  svcOutputDebugString("\n", 1);
}

}  // namespace

int main(int, char**) {
  fsdevMountSdmc();
  mkdir("sdmc:/nxbox", 0777);
  g_file = fopen("sdmc:/nxbox/platform-probe.log", "w");

  Line("NXBOX platform probe");
  Line("page_size=%zu allocation_granularity=%zu", xe::memory::page_size(),
       xe::memory::allocation_granularity());

  void* heap = xe::memory::AllocFixed(nullptr, 64 * 1024,
                                      xe::memory::AllocationType::kReserveCommit,
                                      xe::memory::PageAccess::kReadWrite);
  Line("heap alloc -> %p", heap);
  if (heap) {
    std::memset(heap, 0xA5, 64 * 1024);
    const auto* bytes = static_cast<const unsigned char*>(heap);
    Line("heap first=%02X last=%02X", bytes[0], bytes[64 * 1024 - 1]);
    Line("dealloc -> %d",
         xe::memory::DeallocFixed(heap, 64 * 1024,
                                  xe::memory::DeallocationType::kRelease));
  }

  void* fixed = xe::memory::AllocFixed(
      reinterpret_cast<void*>(0x10000000), 4096,
      xe::memory::AllocationType::kReserveCommit,
      xe::memory::PageAccess::kReadWrite);
  Line("fixed 0x10000000 -> %p (expected null)", fixed);

  Line("protect RW -> %d",
       xe::memory::Protect(heap, 4096, xe::memory::PageAccess::kReadWrite));
  Line("protect RX -> %d (expected 0)",
       xe::memory::Protect(heap, 4096,
                           xe::memory::PageAccess::kExecuteReadOnly));

  const uint64_t first = svcGetSystemTick();
  svcSleepThread(10'000'000);
  const uint64_t second = svcGetSystemTick();
  const uint64_t delta = second - first;
  Line("ticks delta=%llu (~%llu ms at 19.2 MHz)",
       static_cast<unsigned long long>(delta),
       static_cast<unsigned long long>(delta / 19200));

  if (g_file) {
    fclose(g_file);
  }
  return 0;
}

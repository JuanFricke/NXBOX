#include <switch.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <malloc.h>

// Measures the cost of the non-contiguous guest memory model proposed in
// docs/GUEST_MEMORY.md: instead of host = membase + guest, every access does
//   page = table[guest >> 12];
//   host = page + (guest & 0xFFF);
//
// The two loops generate the same guest addresses; only the lookup differs.
// This is a proxy for the JIT sequence, not a measurement of Edge itself.
// Emulator numbers are not hardware numbers, but the probe is ready for the
// Erista run (#15).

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

constexpr uint32_t kGuestBase = 0x80000000u;
constexpr size_t kBackingSize = 64 * 1024 * 1024;
constexpr uint32_t kAccesses = 16 * 1024 * 1024;
constexpr uint32_t kStride = 0x1004;  // 4 KiB + 4 bytes: page and offset vary.

uint64_t g_sink = 0;

__attribute__((noinline)) uint64_t DirectLoop(const uint8_t* membase) {
  uint64_t sum = 0;
  uint32_t offset = 0;
  for (uint32_t i = 0; i < kAccesses; ++i) {
    const uint32_t guest = kGuestBase + offset;
    sum += *reinterpret_cast<const uint32_t*>(membase + guest);
    offset = (offset + kStride) & (kBackingSize - 1);
  }
  return sum;
}

__attribute__((noinline)) uint64_t PageTableLoop(const uintptr_t* table) {
  uint64_t sum = 0;
  uint32_t offset = 0;
  for (uint32_t i = 0; i < kAccesses; ++i) {
    const uint32_t guest = kGuestBase + offset;
    const uintptr_t page = table[guest >> 12];
    sum += *reinterpret_cast<const uint32_t*>(page + (guest & 0xFFF));
    offset = (offset + kStride) & (kBackingSize - 1);
  }
  return sum;
}

__attribute__((noinline)) uint64_t PageTableStoreLoop(uintptr_t* table) {
  uint32_t offset = 0;
  for (uint32_t i = 0; i < kAccesses; ++i) {
    const uint32_t guest = kGuestBase + offset;
    uintptr_t page = table[guest >> 12];
    *reinterpret_cast<uint32_t*>(page + (guest & 0xFFF)) = i;
    offset = (offset + kStride) & (kBackingSize - 1);
  }
  return 0;
}

void Report(const char* name, uint64_t ticks) {
  const double ns = static_cast<double>(ticks) * (1e9 / 19200000.0);
  Line("%s: %llu ticks, %.2f ns/access", name,
       static_cast<unsigned long long>(ticks),
       ns / static_cast<double>(kAccesses));
}

}  // namespace

int main(int, char**) {
  fsdevMountSdmc();
  mkdir("sdmc:/nxbox", 0777);
  g_file = fopen("sdmc:/nxbox/pagetabletest.log", "w");

  Line("NXBOX guest page-table access probe");
  Line("accesses=%u backing=%zu KiB stride=0x%x", kAccesses,
       kBackingSize / 1024, kStride);

  auto* backing = static_cast<uint8_t*>(memalign(0x1000, kBackingSize));
  auto* table = static_cast<uintptr_t*>(
      memalign(0x1000, size_t(0x100000) * sizeof(uintptr_t)));
  if (!backing || !table) {
    Line("allocation failed");
    return 1;
  }
  std::memset(backing, 0x5A, kBackingSize);
  std::memset(table, 0, size_t(0x100000) * sizeof(uintptr_t));

  const uint32_t first_page = kGuestBase >> 12;
  const uint32_t page_count = kBackingSize / 0x1000;
  for (uint32_t i = 0; i < page_count; ++i) {
    table[first_page + i] =
        reinterpret_cast<uintptr_t>(backing) + size_t(i) * 0x1000;
  }

  // Warm up both loops so the first-run page faults do not dominate.
  g_sink += DirectLoop(backing - kGuestBase);
  g_sink += PageTableLoop(table);

  const uint64_t direct_start = svcGetSystemTick();
  g_sink += DirectLoop(backing - kGuestBase);
  const uint64_t direct_ticks = svcGetSystemTick() - direct_start;
  Report("direct membase + guest", direct_ticks);

  const uint64_t table_start = svcGetSystemTick();
  g_sink += PageTableLoop(table);
  const uint64_t table_ticks = svcGetSystemTick() - table_start;
  Report("page table lookup + load", table_ticks);

  const uint64_t store_start = svcGetSystemTick();
  PageTableStoreLoop(table);
  const uint64_t store_ticks = svcGetSystemTick() - store_start;
  Report("page table lookup + store", store_ticks);

  const double table_ns = static_cast<double>(table_ticks) * (1e9 / 19200000.0);
  const double direct_ns =
      static_cast<double>(direct_ticks) * (1e9 / 19200000.0);
  Line("overhead: %.2f ns/access (%.2fx)",
       (table_ns - direct_ns) / static_cast<double>(kAccesses),
       table_ns / direct_ns);
  Line("sink=0x%llx", static_cast<unsigned long long>(g_sink));

  std::free(table);
  std::free(backing);
  if (g_file) {
    fclose(g_file);
  }
  return 0;
}

#include <switch.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>

#include "guest_memory_horizon.h"
#include "xenia/memory.h"

namespace {

using nxbox::GuestMemory;

FILE* g_file = nullptr;
int g_failures = 0;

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

void Check(bool ok, const char* what) {
  Line("%s %s", ok ? "PASS" : "FAIL", what);
  if (!ok) {
    ++g_failures;
  }
}

bool MapCallback(void* context, uint32_t guest_address, size_t size,
                 bool writable) {
  return static_cast<GuestMemory*>(context)->MapRange(guest_address, size,
                                                      writable);
}

bool UnmapCallback(void* context, uint32_t guest_address, size_t size) {
  (void)context;
  (void)guest_address;
  (void)size;
  return true;
}

bool ProtectCallback(void* context, uint32_t guest_address, size_t size,
                     bool writable) {
  return static_cast<GuestMemory*>(context)->ProtectRange(
      guest_address, size, writable);
}

}  // namespace

int main(int, char**) {
  fsdevMountSdmc();
  mkdir("sdmc:/nxbox", 0777);
  g_file = fopen("sdmc:/nxbox/memorytest.log", "w");

  Line("NXBOX Memory page-table mode");

  GuestMemory guest;
  Check(guest.Initialize(64 * 1024 * 1024, 64 * 1024 * 1024),
        "guest memory initialized");

  xe::Memory memory;
  xe::Memory::HorizonMemoryHooks hooks{};
  hooks.context = &guest;
  hooks.map = &MapCallback;
  hooks.unmap = &UnmapCallback;
  hooks.protect = &ProtectCallback;
  memory.SetHorizonMemory(hooks, guest.table());
  Check(memory.Initialize(), "Memory::Initialize (page-table mode)");
  Check(memory.guest_pt_active(), "page table is active");

  auto* xex_heap = memory.LookupHeap(0x80000000u);
  Check(xex_heap != nullptr, "0x80000000 heap lookup");
  if (xex_heap) {
    Check(xex_heap->AllocFixed(
              0x80000000u, 0x10000, 0x10000,
              xe::kMemoryAllocationReserve | xe::kMemoryAllocationCommit,
              xe::kMemoryProtectRead | xe::kMemoryProtectWrite),
          "allocate 64 KiB at 0x80000000");
    auto* p = memory.TranslateVirtual(0x80000000u);
    Check(p != nullptr, "0x80000000 translates");
    if (p) {
      *reinterpret_cast<uint32_t*>(p) = 0x13579BDFu;
      Check(*reinterpret_cast<uint32_t*>(
                memory.TranslateVirtual(0x80000000u)) == 0x13579BDFu,
            "guest store/load through the table");
      Check(guest.Translate(0x80000000u) == p,
            "Memory and GuestMemory agree on the host pointer");
    }
    Check(memory.TranslateVirtual(0x80010000u) == nullptr,
          "unallocated 64 KiB page is not mapped");

    Check(xex_heap->Protect(0x80000000u, 0x10000, xe::kMemoryProtectRead,
                            nullptr),
          "protect 0x80000000 read-only");
    Check((guest.Flags(0x80000000u) & GuestMemory::kFlagWritable) == 0,
          "read-only flag reached the page table");
    Check(xex_heap->Protect(0x80000000u, 0x10000,
                            xe::kMemoryProtectRead | xe::kMemoryProtectWrite,
                            nullptr),
          "protect 0x80000000 writable again");

    uint32_t second = 0;
    Check(xex_heap->Alloc(0x2000, 0x1000,
                          xe::kMemoryAllocationReserve |
                              xe::kMemoryAllocationCommit,
                          xe::kMemoryProtectRead | xe::kMemoryProtectWrite,
                          false, &second),
          "heap Alloc a second page");
    Line("second allocation: 0x%08x", second);
    Check(memory.TranslateVirtual(second) != nullptr,
          "second allocation translates");
  }

  auto* xex4k_heap = memory.LookupHeap(0x90000000u);
  Check(xex4k_heap != nullptr, "0x90000000 heap lookup");
  if (xex4k_heap) {
    Check(xex4k_heap->AllocFixed(
              0x90000000u, 0x1000, 0x1000,
              xe::kMemoryAllocationReserve | xe::kMemoryAllocationCommit,
              xe::kMemoryProtectRead | xe::kMemoryProtectWrite),
          "allocate 4 KiB at 0x90000000");
    Check(memory.TranslateVirtual(0x90000000u) != nullptr,
          "0x90000000 translates");
  }

  auto* virtual_heap = memory.LookupHeap(0x10000000u);
  Check(virtual_heap != nullptr, "0x10000000 heap lookup");
  if (virtual_heap) {
    Check(virtual_heap->AllocFixed(
              0x10000000u, 0x10000, 0x10000,
              xe::kMemoryAllocationReserve | xe::kMemoryAllocationCommit,
              xe::kMemoryProtectRead | xe::kMemoryProtectWrite),
          "allocate 64 KiB at 0x10000000");
    Check(memory.TranslateVirtual(0x10000000u) != nullptr,
          "0x10000000 translates");
  }

  memory.Reset();
  auto* reset_heap = memory.LookupHeap(0x80000000u);
  Check(reset_heap &&
            reset_heap->AllocFixed(
                0x80000000u, 0x10000, 0x10000,
                xe::kMemoryAllocationReserve | xe::kMemoryAllocationCommit,
                xe::kMemoryProtectRead | xe::kMemoryProtectWrite),
        "allocate after Reset");
  Check(memory.TranslateVirtual(0x80000000u) != nullptr,
        "still translates after Reset");

  Line("virtual pool used: %zu KiB", guest.virtual_used() / 1024);
  Line("failures: %d", g_failures);
  if (g_file) {
    fclose(g_file);
  }
  return g_failures == 0 ? 0 : 1;
}

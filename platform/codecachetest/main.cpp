#include <switch.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>

#include "a64_code_cache_horizon.h"
#include "xenia/cpu/backend/a64/a64_code_cache.h"

namespace {

using xe::cpu::backend::EmitFunctionInfo;
using xe::cpu::backend::a64::A64CodeCache;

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

uint64_t NowMs() { return svcGetSystemTick() / 19200; }

// mov w0, #imm; ret
void WriteReturn(uint32_t* code, uint32_t value) {
  code[0] = 0x52800000u | ((value & 0xFFFF) << 5);
  code[1] = 0xD65F03C0u;
}

uint32_t HostMarker() { return 0x1234; }

}  // namespace

int main(int, char**) {
  fsdevMountSdmc();
  mkdir("sdmc:/nxbox", 0777);
  g_file = fopen("sdmc:/nxbox/codecachetest.log", "w");

  Line("NXBOX A64 code cache probe");

  auto cache = A64CodeCache::Create();
  const uint64_t init_start = NowMs();
  const bool initialized = cache && cache->Initialize();
  const uint64_t init_ms = NowMs() - init_start;
  Line("Initialize -> %d in %llu ms", initialized ? 1 : 0,
       static_cast<unsigned long long>(init_ms));
  if (!initialized) {
    Line("last libnx result: 0x%x",
         static_cast<unsigned>(xe::cpu::backend::a64::HorizonCodeCacheLastResult()));
    if (g_file) {
      fclose(g_file);
    }
    return 1;
  }

  Line("jit type=%d size=%zu MiB",
       xe::cpu::backend::a64::HorizonCodeCacheJitType(),
       xe::cpu::backend::a64::HorizonCodeCacheSize() / (1024 * 1024));
  Line("init breakdown: jitCreate=%llu ms transition=%llu ms table=%llu ms",
       static_cast<unsigned long long>(
           xe::cpu::backend::a64::HorizonCodeCacheCreateTicks() / 19200),
       static_cast<unsigned long long>(
           xe::cpu::backend::a64::HorizonCodeCacheTransitionTicks() / 19200),
       static_cast<unsigned long long>(
           xe::cpu::backend::a64::HorizonCodeCacheTableTicks() / 19200));
  Line("execute_base=%p total=0x%zx encoded=%d",
       reinterpret_cast<void*>(cache->execute_base_address()),
       cache->total_size(), cache->encoded_indirection() ? 1 : 0);
  Line("indirection table=%p bias=0x%llx",
       reinterpret_cast<void*>(cache->indirection_table_base_address()),
       static_cast<unsigned long long>(cache->indirection_table_base_bias()));

  Check(cache->encoded_indirection(), "code cache uses encoded indirection");
  Check(cache->indirection_table_base_address() != 0,
        "indirection table is present");

  // Place a host function (no guest function record) and run it. This is the
  // same code path a translated function takes: allocate offsets, copy through
  // the RW alias, fill the tail, flush, return both views.
  EmitFunctionInfo info{};
  info.code_size.total = 8;
  uint32_t code[2];
  WriteReturn(code, 42);

  void* exec = nullptr;
  void* write = nullptr;
  const uint64_t place_start = NowMs();
  cache->PlaceHostCode(0, code, info, exec, write);
  const uint64_t place_ms = NowMs() - place_start;
  Line("PlaceHostCode -> exec=%p write=%p in %llu ms", exec, write,
       static_cast<unsigned long long>(place_ms));
  Check(exec != nullptr && write != nullptr, "host code placed");
  Check(exec != write, "write and execute views are distinct");
  Check(cache->execute_base_address() == reinterpret_cast<uintptr_t>(exec),
        "execute base is the first placement");

  auto fn = reinterpret_cast<uint32_t (*)()>(exec);
  Check(fn() == 42, "placed code executes");

  // Patch through the write alias and execute again.
  uint32_t patched[2];
  WriteReturn(patched, 7);
  const uint64_t patch_start = NowMs();
  Check(cache->PatchCode(exec, patched, sizeof(patched)), "PatchCode accepted");
  const uint64_t patch_ms = NowMs() - patch_start;
  Line("PatchCode -> %llu ms", static_cast<unsigned long long>(patch_ms));
  Check(fn() == 7, "patched code executes");
  Check(!cache->PatchCode(nullptr, patched, sizeof(patched)),
        "PatchCode rejects null address");

  // Indirection: the default target is the code cache's first function, which
  // makes encoded internal slots read as zero.
  cache->set_indirection_default_64(reinterpret_cast<uint64_t>(exec));
  const uint32_t guest_base = 0x80000000u;
  const uint32_t guest_trampoline = 0x9FFF0000u;
  const size_t slot_offset = guest_trampoline - guest_base;
  auto* slots = reinterpret_cast<uint32_t*>(
      cache->indirection_table_base_address() + slot_offset);

  cache->CommitExecutableRange(guest_trampoline, 0x9FFFFFFFu);
  Check(slots[0] == 0, "committed range holds the encoded default");

  cache->AddIndirection64(guest_trampoline + 0x10,
                          reinterpret_cast<uint64_t>(exec) + 16);
  Check(slots[4] == 16, "internal indirection encodes a cache-relative offset");

  const uint64_t external_target =
      reinterpret_cast<uint64_t>(&HostMarker);
  cache->AddIndirection64(guest_trampoline + 0x20, external_target);
  const uint32_t external_slot = slots[8];
  Check((external_slot & 0x80000000u) != 0,
        "external indirection is tagged");
  const auto* external_table = reinterpret_cast<const uint64_t*>(
      cache->external_indirection_table_base_address());
  Check(external_table && external_table[external_slot & 0x7FFFFFFFu] ==
                              external_target,
        "external table resolves the host target");

  cache->ResetIndirectionRange(guest_trampoline, 0x9FFFFFFFu);
  Check(slots[4] == 0 && slots[8] == 0,
        "ResetIndirectionRange restores the default");

  // Function lookup by host PC, using a sentinel guest function record.
  auto* sentinel = reinterpret_cast<xe::cpu::GuestFunction*>(0x1234);
  void* exec2 = nullptr;
  void* write2 = nullptr;
  cache->PlaceGuestCode(0x40000000, code, info, sentinel, exec2, write2);
  Check(cache->LookupFunction(reinterpret_cast<uint64_t>(exec2)) == sentinel,
        "LookupFunction finds the function start");
  Check(cache->LookupFunction(reinterpret_cast<uint64_t>(exec2) + 1) == sentinel,
        "LookupFunction finds a PC inside the function");

  const uint64_t close_start = NowMs();
  cache.reset();
  Line("teardown -> %llu ms",
       static_cast<unsigned long long>(NowMs() - close_start));

  Line("failures: %d", g_failures);
  if (g_file) {
    fclose(g_file);
  }
  return g_failures == 0 ? 0 : 1;
}

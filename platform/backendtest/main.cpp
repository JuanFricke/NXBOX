#include <switch.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>

#include "xenia/cpu/backend/a64/a64_backend.h"
#include "xenia/cpu/backend/a64/a64_code_cache.h"

namespace {

using xe::cpu::backend::GuestTrampolineProc;
using xe::cpu::backend::a64::A64Backend;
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

void TrampolineProc(void*, void*, void*) {}

// Reads the target the code cache's indirection slot resolves to.
bool DecodeSlot(A64CodeCache* cache, uint32_t guest_address, uint64_t* out) {
  const uint32_t slot = *reinterpret_cast<const uint32_t*>(
      cache->indirection_table_base_address() +
      (guest_address - 0x80000000u));
  if (slot & 0x80000000u) {
    const auto* external = reinterpret_cast<const uint64_t*>(
        cache->external_indirection_table_base_address());
    if (!external) {
      return false;
    }
    *out = external[slot & 0x7FFFFFFFu];
  } else {
    *out = cache->execute_base_address() + slot;
  }
  return true;
}

uint64_t DecodeMovImm64(const uint32_t* code) {
  const uint64_t imm0 = (code[0] >> 5) & 0xFFFF;
  const uint64_t imm1 = (code[1] >> 5) & 0xFFFF;
  const uint64_t imm2 = (code[2] >> 5) & 0xFFFF;
  const uint64_t imm3 = (code[3] >> 5) & 0xFFFF;
  return imm0 | (imm1 << 16) | (imm2 << 32) | (imm3 << 48);
}

}  // namespace

int main(int, char**) {
  fsdevMountSdmc();
  mkdir("sdmc:/nxbox", 0777);
  g_file = fopen("sdmc:/nxbox/backendtest.log", "w");

  Line("NXBOX A64 backend trampoline probe");

  auto backend = std::make_unique<A64Backend>();
  Check(backend != nullptr, "backend constructed");
  Check(backend->code_cache() != nullptr, "code cache exists");

  A64CodeCache* cache = backend->code_cache();
  Check(cache->Initialize(), "code cache initialized");
  Line("execute_base=%p encoded=%d",
       reinterpret_cast<void*>(cache->execute_base_address()),
       cache->encoded_indirection() ? 1 : 0);

  auto proc = reinterpret_cast<GuestTrampolineProc>(&TrampolineProc);
  const uint32_t guest1 = backend->CreateGuestTrampoline(
      proc, reinterpret_cast<void*>(0x1111), reinterpret_cast<void*>(0x2222),
      false);
  Check(guest1 == 0x80000000u, "first trampoline is at the guest base");

  uint64_t target1 = 0;
  Check(DecodeSlot(cache, guest1, &target1) && target1 != 0,
        "first trampoline slot resolves");
  auto* code1 = reinterpret_cast<const uint32_t*>(target1);
  Line("trampoline 1: guest=0x%08x target=%p", guest1,
       reinterpret_cast<void*>(target1));
  Check(code1[16] == 0xD61F0120u, "trampoline ends in br x9");
  Check(DecodeMovImm64(code1) == reinterpret_cast<uint64_t>(&TrampolineProc),
        "trampoline encodes the proc address");
  Check(DecodeMovImm64(code1 + 4) == 0x1111, "trampoline encodes userdata1");
  Check(DecodeMovImm64(code1 + 8) == 0x2222, "trampoline encodes userdata2");

  const uint32_t guest2 = backend->CreateGuestTrampoline(proc, nullptr, nullptr,
                                                         false);
  uint64_t target2 = 0;
  Check(guest2 == guest1 + 8, "second trampoline advances by the min length");
  Check(DecodeSlot(cache, guest2, &target2) && target2 != 0,
        "second trampoline slot resolves");
  Line("trampoline 2: guest=0x%08x target=%p (delta %lld)", guest2,
       reinterpret_cast<void*>(target2),
       static_cast<long long>(target2 - target1));
  Check(target2 == target1 + 68,
        "trampolines use distinct executable slots (68 bytes apart)");

  backend->FreeGuestTrampoline(guest1);
  backend->FreeGuestTrampoline(guest2);

  backend.reset();
  Line("backend destroyed");

  Line("failures: %d", g_failures);
  if (g_file) {
    fclose(g_file);
  }
  return g_failures == 0 ? 0 : 1;
}

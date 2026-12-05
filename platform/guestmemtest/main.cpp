#include <switch.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "guest_memory_horizon.h"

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

}  // namespace

int main(int, char**) {
  fsdevMountSdmc();
  mkdir("sdmc:/nxbox", 0777);
  g_file = fopen("sdmc:/nxbox/guestmemtest.log", "w");

  Line("NXBOX guest memory prototype");

  GuestMemory memory;
  Check(memory.Initialize(64 * 1024 * 1024, 64 * 1024 * 1024),
        "initialize 64 MiB physical + 64 MiB virtual");
  Line("physical=%zu KiB virtual=%zu KiB table=%zu KiB",
       memory.physical_size() / 1024, memory.virtual_size() / 1024,
       (GuestMemory::kGuestPageCount * sizeof(uint64_t)) / 1024);

  Check(memory.MapPhysicalRange(0, 64 * 1024 * 1024),
        "map physical mirrors");
  auto* a = static_cast<uint32_t*>(memory.Translate(0xA0000000u));
  auto* c = static_cast<uint32_t*>(memory.Translate(0xC0000000u));
  auto* e = static_cast<uint32_t*>(memory.Translate(0xE0000000u));
  Check(a && c && e, "mirror pages resolve");
  if (a && c && e) {
    *a = 0x11223344u;
    Check(*c == 0x11223344u, "A -> C mirror");
    *c = 0x55667788u;
    Check(*a == 0x55667788u, "C -> A mirror");
    *reinterpret_cast<uint32_t*>(memory.Translate(0xC0001000u)) = 0x99AABBCCu;
    Check(*e == 0x99AABBCCu, "C+0x1000 -> E mirror");
    Check(memory.Translate(0xE0000000u) == memory.Translate(0xC0001000u),
          "E and C+0x1000 are the same host page");
    Check(!memory.Translate(0xE4000000u), "unmapped physical page is null");
  }

  Check(memory.MapRange(0x80000000u, 1024 * 1024, true), "map XEX range");
  auto* code = static_cast<uint32_t*>(memory.Translate(0x80000000u));
  Check(code != nullptr, "XEX page resolves");
  if (code) {
    *code = 0xDEADBEEFu;
    Check(*static_cast<uint32_t*>(memory.Translate(0x80000000u)) == 0xDEADBEEFu,
          "XEX store/load");
  }
  Check(!memory.Translate(0x80100000u), "page past the mapping is null");
  Check(memory.ProtectRange(0x80000000u, 1024 * 1024, false),
        "protect XEX range read-only");
  Check((memory.Flags(0x80000000u) & GuestMemory::kFlagWritable) == 0,
        "read-only flag is cleared");
  Check(memory.Translate(0x80000000u) != nullptr,
        "read-only page still resolves");
  Check(memory.ProtectRange(0x80000000u, 1024 * 1024, true),
        "protect XEX range writable");
  Check((memory.Flags(0x80000000u) & GuestMemory::kFlagWritable) != 0,
        "writable flag is set");
  Check(memory.UnmapRange(0x80000000u, 1024 * 1024), "unmap XEX range");
  Check(!memory.Translate(0x80000000u), "unmapped XEX page is null");
  Check(!memory.IsMapped(0x80000000u), "IsMapped false after unmap");

  Line("virtual pool used: %zu KiB", memory.virtual_used() / 1024);
  Line("failures: %d", g_failures);
  if (g_file) {
    fclose(g_file);
  }
  return g_failures == 0 ? 0 : 1;
}

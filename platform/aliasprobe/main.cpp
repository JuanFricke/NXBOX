#include <switch.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <malloc.h>

// Guest memory aliasing probe (#15).
//
// Edge needs the same 512 MiB physical bytes at 0xA0000000, 0xC0000000 and
// 0xE0000000. This tries the SVCs a homebrew NRO might use to create a second
// view of one buffer and records exactly which step fails. It never writes
// through a view that was not mapped successfully.
//
// Run as a full-RAM application. Harmony/Ryubing may stub the mapping SVCs;
// the hardware result is the one that decides the memory strategy.

namespace {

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

struct Reservation {
  void* address = nullptr;
  VirtmemReservation* reservation = nullptr;
};

Reservation ReserveAslr(size_t size) {
  Reservation result;
  virtmemLock();
  result.address = virtmemFindAslr(size, 0x1000);
  if (result.address) {
    result.reservation = virtmemAddReservation(result.address, size);
    if (!result.reservation) {
      result.address = nullptr;
    }
  }
  virtmemUnlock();
  return result;
}

void ReleaseAslr(Reservation& reservation) {
  if (!reservation.reservation) {
    return;
  }
  virtmemLock();
  virtmemRemoveReservation(reservation.reservation);
  virtmemUnlock();
  reservation = {};
}

bool AliasCheck(void* write_view, void* read_view, const char* label) {
  const uint32_t sentinel = 0x4E58424Fu;  // "NXBO"
  *reinterpret_cast<uint32_t*>(write_view) = sentinel;
  __builtin___clear_cache(reinterpret_cast<char*>(write_view),
                          reinterpret_cast<char*>(write_view) + 4);
  const uint32_t read_back = *reinterpret_cast<const uint32_t*>(read_view);
  Line("%s: wrote 0x%08x, read 0x%08x at %p", label, sentinel, read_back,
       read_view);
  return read_back == sentinel;
}

bool TryTransferMemory() {
  Line("== transfer memory ==");
  const size_t size = 0x10000;
  auto* source = static_cast<uint8_t*>(memalign(0x1000, size));
  if (!source) {
    Line("source allocation failed");
    return false;
  }
  std::memset(source, 0x11, size);

  TransferMemory tmem{};
  Result rc = tmemCreateFromMemory(&tmem, source, size, Perm_Rw);
  Line("tmemCreateFromMemory: 0x%x", rc);
  if (R_FAILED(rc)) {
    std::free(source);
    return false;
  }

  Reservation first = ReserveAslr(size);
  Reservation second = ReserveAslr(size);
  Line("aslr views: first=%p second=%p", first.address, second.address);
  if (!first.address || !second.address) {
    ReleaseAslr(first);
    ReleaseAslr(second);
    tmemCloseHandle(&tmem);
    std::free(source);
    return false;
  }

  rc = svcMapTransferMemory(tmem.handle, first.address, size, Perm_Rw);
  Line("svcMapTransferMemory(first): 0x%x", rc);
  bool mapped_first = R_SUCCEEDED(rc);

  rc = svcMapTransferMemory(tmem.handle, second.address, size, Perm_Rw);
  Line("svcMapTransferMemory(second): 0x%x", rc);
  bool mapped_second = R_SUCCEEDED(rc);

  bool aliased = false;
  if (mapped_first && mapped_second) {
    aliased = AliasCheck(first.address, second.address, "transfer alias");
  }

  if (mapped_second) {
    svcUnmapTransferMemory(tmem.handle, second.address, size);
  }
  if (mapped_first) {
    svcUnmapTransferMemory(tmem.handle, first.address, size);
  }
  ReleaseAslr(first);
  ReleaseAslr(second);
  tmemCloseHandle(&tmem);
  // tmemCreateFromMemory does not own the source; leave it allocated so a
  // permission side effect cannot turn cleanup into a fault.
  return aliased;
}

bool TryMapMemory() {
  Line("== svcMapMemory ==");
  const size_t size = 0x10000;
  auto* source = static_cast<uint8_t*>(memalign(0x1000, size));
  if (!source) {
    Line("source allocation failed");
    return false;
  }
  std::memset(source, 0x22, size);

  Reservation view = ReserveAslr(size);
  Line("aslr view: %p", view.address);
  if (!view.address) {
    std::free(source);
    return false;
  }

  Result rc = svcMapMemory(view.address, source, size);
  Line("svcMapMemory: 0x%x", rc);
  bool aliased = false;
  if (R_SUCCEEDED(rc)) {
    aliased = AliasCheck(view.address, source, "svcMapMemory alias");
    svcUnmapMemory(view.address, source, size);
  }
  ReleaseAslr(view);
  std::free(source);
  return aliased;
}

bool TrySharedMemory() {
  Line("== shared memory ==");
  // shmemCreate is a privileged operation. An NRO cannot use it, and Ryubing
  // aborts the process on the SVC, so do not attempt it here; hardware should
  // still record the permission result if a probe is run with elevated rights.
  Line("shmemCreate: skipped (privileged SVC, not available to an NRO)");
  return false;
}

void TryFixedAddress() {
  Line("== fixed address 0xA0000000 ==");
  MemoryInfo info{};
  u32 page = 0;
  Result rc = svcQueryMemory(&info, &page, 0xA0000000);
  Line("svcQueryMemory: 0x%x type=%d perm=%d", rc, info.type, info.perm);
  if (R_FAILED(rc) || info.type != MemType_Unmapped) {
    Line("fixed address not free; skipping map attempt");
    return;
  }
  const size_t size = 0x10000;
  auto* source = static_cast<uint8_t*>(memalign(0x1000, size));
  if (!source) {
    return;
  }
  TransferMemory tmem{};
  rc = tmemCreateFromMemory(&tmem, source, size, Perm_Rw);
  Line("tmemCreateFromMemory: 0x%x", rc);
  if (R_SUCCEEDED(rc)) {
    rc = svcMapTransferMemory(tmem.handle, reinterpret_cast<void*>(0xA0000000),
                              size, Perm_Rw);
    Line("svcMapTransferMemory(0xA0000000): 0x%x", rc);
    if (R_SUCCEEDED(rc)) {
      AliasCheck(reinterpret_cast<void*>(0xA0000000), source,
                 "fixed transfer alias");
      svcUnmapTransferMemory(tmem.handle,
                             reinterpret_cast<void*>(0xA0000000), size);
    }
    tmemCloseHandle(&tmem);
  }
  // Leave |source| allocated; see TryTransferMemory.
}

}  // namespace

int main(int, char**) {
  fsdevMountSdmc();
  mkdir("sdmc:/nxbox", 0777);
  g_file = fopen("sdmc:/nxbox/aliasprobe.log", "w");

  Line("NXBOX guest memory aliasing probe");

  const bool tmem = TryTransferMemory();
  const bool map = TryMapMemory();
  TrySharedMemory();
  TryFixedAddress();

  Check(tmem, "transfer memory provides two views");
  Check(map, "svcMapMemory aliases a buffer");

  Line("failures: %d (a FAIL here is a finding, not necessarily a bug)",
       g_failures);
  if (g_file) {
    fclose(g_file);
  }
  return 0;
}

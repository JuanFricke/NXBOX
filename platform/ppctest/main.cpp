#include <switch.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

#include "guest_memory_horizon.h"
#include "xenia/base/byte_order.h"
#include "xenia/cpu/backend/a64/a64_backend.h"
#include "xenia/cpu/processor.h"
#include "xenia/cpu/raw_module.h"
#include "xenia/cpu/thread_state.h"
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

bool ProtectCallback(void* context, uint32_t guest_address, size_t size,
                     bool writable) {
  return static_cast<GuestMemory*>(context)->ProtectRange(
      guest_address, size, writable);
}

}  // namespace

int main(int, char**) {
  fsdevMountSdmc();
  mkdir("sdmc:/nxbox", 0777);
  g_file = fopen("sdmc:/nxbox/ppctest.log", "w");

  Line("NXBOX translated PPC execution test");

  GuestMemory guest;
  Check(guest.Initialize(64 * 1024 * 1024, 64 * 1024 * 1024),
        "guest memory initialized");

  xe::Memory memory;
  xe::Memory::HorizonMemoryHooks hooks{};
  hooks.context = &guest;
  hooks.map = &MapCallback;
  hooks.unmap = nullptr;
  hooks.protect = &ProtectCallback;
  memory.SetHorizonMemory(hooks, guest.table());
  Check(memory.Initialize(), "Memory::Initialize (page table)");

  auto* heap = memory.LookupHeap(0x80000000u);
  Check(heap != nullptr, "0x80000000 heap");
  if (!heap) {
    return 1;
  }
  Check(heap->AllocFixed(0x80000000u, 0x10000, 0x10000,
                         xe::kMemoryAllocationReserve |
                             xe::kMemoryAllocationCommit,
                         xe::kMemoryProtectRead | xe::kMemoryProtectWrite),
        "allocate code page");
  Check(heap->AllocFixed(0x801F0000u, 0x10000, 0x10000,
                         xe::kMemoryAllocationReserve |
                             xe::kMemoryAllocationCommit,
                         xe::kMemoryProtectRead | xe::kMemoryProtectWrite),
        "allocate stack/PCR pages");

  // li r3, 42; blr
  auto* code = static_cast<uint8_t*>(memory.TranslateVirtual(0x80000000u));
  if (!code) {
    Line("code page did not translate");
    return 1;
  }
  const uint32_t kLiR3 = 0x3860002Au;
  const uint32_t kBlr = 0x4E800020u;
  *reinterpret_cast<uint32_t*>(code) = xe::byte_swap(kLiR3);
  *reinterpret_cast<uint32_t*>(code + 4) = xe::byte_swap(kBlr);

  auto processor = std::make_unique<xe::cpu::Processor>(&memory, nullptr);
  auto backend =
      std::make_unique<xe::cpu::backend::a64::A64Backend>();
  Check(processor->Setup(std::move(backend)), "Processor::Setup");

  auto module = std::make_unique<xe::cpu::RawModule>(processor.get());
  module->SetAddressRange(0x80000000u, 0x10000);
  module->set_executable(true);
  Check(processor->AddModule(std::move(module)), "AddModule");

  processor->backend()->CommitExecutableRange(0x80000000u, 0x80010000u);

  auto thread_state = std::make_unique<xe::cpu::ThreadState>(
      processor.get(), 0x100, 0x80200000u, 0x801FF000u);
  Check(thread_state != nullptr, "ThreadState created");

  auto* fn = processor->ResolveFunction(0x80000000u);
  Check(fn != nullptr, "ResolveFunction(0x80000000)");
  if (fn) {
    auto* context = thread_state->context();
    context->lr = 0xBCBCBCBCu;
    fn->Call(thread_state.get(), 0xBCBCBCBCu);
    Line("r3 = 0x%llx", static_cast<unsigned long long>(context->r[3]));
    Check(context->r[3] == 42, "guest returned 42 in r3");
  }

  thread_state.reset();
  processor.reset();

  Line("failures: %d", g_failures);
  if (g_file) {
    fclose(g_file);
    g_file = nullptr;
  }
  // The translated run is complete. libnx's exit path crashes after a JIT
  // close under Ryubing (null access in mutexLock/jitClose), so leave without
  // running static destructors; this is a shutdown-path issue, not execution.
  std::_Exit(g_failures == 0 ? 0 : 1);
  return 0;
}

#include <switch.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

#include "guest_memory_horizon.h"
#include "xenia/cpu/backend/a64/a64_backend.h"
#include "xenia/cpu/processor.h"
#include "xenia/cpu/thread_state.h"
#include "xenia/cpu/xex_module.h"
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

bool ReadFile(const char* path, std::vector<uint8_t>* out) {
  FILE* file = fopen(path, "rb");
  if (!file) {
    return false;
  }
  fseek(file, 0, SEEK_END);
  const long size = ftell(file);
  fseek(file, 0, SEEK_SET);
  if (size <= 0) {
    fclose(file);
    return false;
  }
  out->resize(static_cast<size_t>(size));
  const size_t read = fread(out->data(), 1, out->size(), file);
  fclose(file);
  return read == out->size();
}

}  // namespace

int main(int, char**) {
  fsdevMountSdmc();
  mkdir("sdmc:/nxbox", 0777);
  g_file = fopen("sdmc:/nxbox/xextest.log", "w");

  Line("NXBOX XEX loader test");

  std::vector<uint8_t> xex_data;
  Check(ReadFile("sdmc:/nxbox/test.xex", &xex_data), "read test.xex");
  if (xex_data.empty()) {
    Line("missing sdmc:/nxbox/test.xex");
    std::_Exit(1);
  }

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

  auto processor = std::make_unique<xe::cpu::Processor>(&memory, nullptr);
  auto backend = std::make_unique<xe::cpu::backend::a64::A64Backend>();
  Check(processor->Setup(std::move(backend)), "Processor::Setup");

  auto* heap = memory.LookupHeap(0x82000000u);
  Check(heap != nullptr, "0x82000000 heap");
  if (!heap) {
    std::_Exit(1);
  }
  Check(heap->AllocFixed(0x82200000u, 0x10000, 0x10000,
                         xe::kMemoryAllocationReserve |
                             xe::kMemoryAllocationCommit,
                         xe::kMemoryProtectRead | xe::kMemoryProtectWrite),
        "allocate stack/PCR pages");

  auto xex = std::make_unique<xe::cpu::XexModule>(processor.get(), nullptr);
  Check(xex->Load("test", "sdmc:/nxbox/test.xex", xex_data.data(),
                  xex_data.size()),
        "XexModule::Load");
  if (!xex->LoadContinue()) {
    Line("XexModule::LoadContinue failed");
  }
  Check(xex->loaded(), "XEX marked loaded");
  const uint32_t base_address = xex->base_address();
  const uint32_t image_size = xex->image_size();
  Line("base=0x%08x image_size=0x%x", base_address, image_size);

  Check(processor->AddModule(std::move(xex)), "AddModule");

  processor->backend()->CommitExecutableRange(0x82010000u, 0x82020000u);

  auto thread_state = std::make_unique<xe::cpu::ThreadState>(
      processor.get(), 0x100, 0x82200000u, 0x821FF000u);
  auto* fn = processor->ResolveFunction(0x82010000u);
  Check(fn != nullptr, "ResolveFunction(0x82010000)");
  if (fn) {
    auto* context = thread_state->context();
    context->lr = 0xBCBCBCBCu;
    fn->Call(thread_state.get(), 0xBCBCBCBCu);
    Line("r3 = 0x%llx", static_cast<unsigned long long>(context->r[3]));
    Check(context->r[3] == 42, "XEX entry returned 42 in r3");
  }

  Line("failures: %d", g_failures);
  if (g_file) {
    fclose(g_file);
    g_file = nullptr;
  }
  std::_Exit(g_failures == 0 ? 0 : 1);
  return 0;
}

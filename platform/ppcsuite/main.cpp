#include <switch.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <memory>
#include <vector>

#include "guest_memory_horizon.h"
#include "xenia/base/memory.h"
#include "xenia/cpu/backend/a64/a64_backend.h"
#include "xenia/cpu/processor.h"
#include "xenia/cpu/thread_state.h"
#include "xenia/cpu/xex_module.h"
#include "xenia/memory.h"

namespace {

using nxbox::GuestMemory;

constexpr uint32_t kCodeBase = 0x82010000u;
constexpr uint32_t kDataBase = 0x82020000u;
constexpr uint32_t kStackBase = 0x82300000u;
constexpr uint32_t kPcrAddress = 0x822FF000u;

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
  return static_cast<GuestMemory*>(context)->ProtectRange(guest_address, size,
                                                          writable);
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

struct TestCase {
  const char* name;
  uint32_t expected;
};

constexpr TestCase kTests[] = {
    {"add", 123},
    {"shift", 256},
    {"mul", 42},
    {"loop_sum_1_to_10", 55},
    {"compare_5_lt_7", 1},
    {"call_helper_plus_1", 8},
    {"store_load", 0xDEADBEEFu},
    {"rotate_mask", 0x78u},
};

}  // namespace

int main(int, char**) {
  fsdevMountSdmc();
  mkdir("sdmc:/nxbox", 0777);
  g_file = fopen("sdmc:/nxbox/ppcsuite.log", "w");

  Line("NXBOX PPC multi-instruction suite");

  std::vector<uint8_t> xex_data;
  Check(ReadFile("sdmc:/nxbox/ppc-suite.xex", &xex_data), "read ppc-suite.xex");
  if (xex_data.empty()) {
    Line("missing sdmc:/nxbox/ppc-suite.xex");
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
  Check(heap->AllocFixed(kStackBase, 0x10000, 0x10000,
                         xe::kMemoryAllocationReserve |
                             xe::kMemoryAllocationCommit,
                         xe::kMemoryProtectRead | xe::kMemoryProtectWrite),
        "allocate stack/PCR pages");

  auto xex = std::make_unique<xe::cpu::XexModule>(processor.get(), nullptr);
  Check(xex->Load("ppc-suite", "sdmc:/nxbox/ppc-suite.xex", xex_data.data(),
                  xex_data.size()),
        "XexModule::Load");
  if (!xex->LoadContinue()) {
    Line("XexModule::LoadContinue failed");
  }
  Check(xex->loaded(), "XEX marked loaded");
  Line("base=0x%08x image_size=0x%x", xex->base_address(),
       xex->image_size());

  Check(processor->AddModule(std::move(xex)), "AddModule");
  processor->backend()->CommitExecutableRange(kCodeBase, kDataBase);

  auto* table = memory.TranslateVirtual(kDataBase);
  const uint32_t count = xe::load_and_swap<uint32_t>(table);
  Check(table != nullptr && count == std::size(kTests),
        "test table has the expected count");
  if (!table || count != std::size(kTests)) {
    Line("failures: %d", g_failures);
    std::_Exit(1);
  }

  auto* data_page = memory.TranslateVirtual(0x82020100u);
  Line("guest 0x82020100 -> host %p", data_page);
  Check(data_page != nullptr, "data page is mapped");

  auto thread_state = std::make_unique<xe::cpu::ThreadState>(
      processor.get(), 0x100, kStackBase, kPcrAddress);
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t address =
        xe::load_and_swap<uint32_t>(table + 4 + i * 4);
    Line("calling %s at 0x%08x", kTests[i].name, address);
    auto* fn = processor->ResolveFunction(address);
    if (!fn) {
      Check(false, kTests[i].name);
      continue;
    }
    auto* context = thread_state->context();
    context->lr = 0xBCBCBCBCu;
    fn->Call(thread_state.get(), 0xBCBCBCBCu);
    const uint32_t result = static_cast<uint32_t>(context->r[3]);
    Line("%-20s 0x%08x -> 0x%08x (expected 0x%08x)", kTests[i].name, address,
         result, kTests[i].expected);
    Check(result == kTests[i].expected, kTests[i].name);
  }

  Line("failures: %d", g_failures);
  if (g_file) {
    fclose(g_file);
    g_file = nullptr;
  }
  std::_Exit(g_failures == 0 ? 0 : 1);
  return 0;
}

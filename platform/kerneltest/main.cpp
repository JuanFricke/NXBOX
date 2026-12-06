// Kernel-path probe: load a real XEX through KernelState::LoadUserModule and
// UserModule, then execute its entry point on the A64 backend. The KernelState
// is Edge's real implementation (Horizon loader-only constructor); there is no
// fake kernel/module in this path.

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
#include "xenia/cpu/backend/a64/a64_backend.h"
#include "xenia/cpu/processor.h"
#include "xenia/cpu/thread_state.h"
#include "xenia/cpu/xex_module.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/user_module.h"
#include "xenia/memory.h"
#include "xenia/vfs/devices/host_path_device.h"
#include "xenia/vfs/virtual_file_system.h"

namespace {

using nxbox::GuestMemory;
using xe::X_RESULT;
using xe::X_STATUS;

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

}  // namespace

int main(int, char**) {
  fsdevMountSdmc();
  mkdir("sdmc:/nxbox", 0777);
  g_file = fopen("sdmc:/nxbox/kerneltest.log", "w");

  Line("NXBOX kernel loader test");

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
        "allocate stack pages");

  // The kernel resolves modules through the same VirtualFileSystem the content
  // slice uses. Mount the probe's SD directory as sdmc: so the path passed to
  // LoadUserModule is literally sdmc:/nxbox/test.xex on the host.
  xe::vfs::VirtualFileSystem file_system;
  auto host_device = std::make_unique<xe::vfs::HostPathDevice>(
      "sdmc:", "sdmc:/", true, false, "HostPath");
  Check(host_device->Initialize(), "initialize host path device");
  Check(file_system.RegisterDevice(std::move(host_device)),
        "register host path device");
  Check(file_system.ResolvePath("sdmc:\\nxbox\\test.xex") != nullptr,
        "resolve sdmc:\\nxbox\\test.xex through VFS");

  auto kernel = std::make_unique<xe::kernel::KernelState>(
      &memory, processor.get(), &file_system);
  Check(kernel != nullptr, "real KernelState constructed");
  Check(xe::kernel::KernelState::shared() == kernel.get(),
        "KernelState is the shared kernel");

  X_STATUS load_status = X_STATUS_UNSUCCESSFUL;
  auto module = kernel->LoadUserModule("sdmc:\\nxbox\\test.xex", false,
                                       &load_status);
  Check(module != nullptr, "KernelState::LoadUserModule");
  if (!module) {
    Line("load status=0x%08x", load_status);
    Line("failures: %d", g_failures);
    if (g_file) {
      fclose(g_file);
      g_file = nullptr;
    }
    std::_Exit(1);
  }
  Check(module->xex_module() != nullptr, "UserModule owns a real XexModule");
  Check(module->xex_module()->loaded(), "XEX marked loaded");
  Line("base=0x%08x image_size=0x%x entry=0x%08x",
       module->xex_module()->base_address(), module->xex_module()->image_size(),
       module->entry_point());

  const X_RESULT finish_result =
      kernel->FinishLoadingUserModule(module, false);
  Check(finish_result == X_STATUS_SUCCESS,
        "KernelState::FinishLoadingUserModule");
  if (finish_result != X_STATUS_SUCCESS) {
    Line("finish status=0x%08x", finish_result);
  }

  Check(module->entry_point() == 0x82010000u, "entry point is 0x82010000");
  Check(kernel->GetUserModuleForAddress(0x82010000u) != nullptr,
        "module table resolves the entry address");
  Check(kernel->IsModuleLoaded("test.xex"), "module table contains test.xex");
  Check(kernel->GetModule("test.xex") != nullptr,
        "GetModule resolves test.xex");

  processor->backend()->CommitExecutableRange(0x82010000u, 0x82020000u);

  auto thread_state = std::make_unique<xe::cpu::ThreadState>(
      processor.get(), 0x100, 0x82200000u, 0x821FF000u);
  auto* fn = processor->ResolveFunction(module->entry_point());
  Check(fn != nullptr, "ResolveFunction(0x82010000)");
  if (fn) {
    auto* context = thread_state->context();
    context->lr = 0xBCBCBCBCu;
    fn->Call(thread_state.get(), 0xBCBCBCBCu);
    Line("r3 = 0x%llx", static_cast<unsigned long long>(context->r[3]));
    Check(context->r[3] == 42, "kernel-loaded entry returned 42 in r3");
  }

  Line("failures: %d", g_failures);
  if (g_file) {
    fclose(g_file);
    g_file = nullptr;
  }
  std::_Exit(g_failures == 0 ? 0 : 1);
  return 0;
}

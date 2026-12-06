// Kernel-path probe: load a real XEX through KernelState::LoadUserModule and
// UserModule, then launch it through KernelState::LaunchModule on the real
// XThread. The guest entry writes a marker and exits; the probe never resolves
// or calls the entry point itself. The KernelState, UserModule and XThread are
// Edge's real implementations (Horizon kernel-lite constructor/path); there is
// no fake kernel, module or thread in this path.

#include <switch.h>
#include <sys/stat.h>
#include <unistd.h>

#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

#include "guest_memory_horizon.h"
#include "xenia/base/threading.h"
#include "xenia/cpu/backend/a64/a64_backend.h"
#include "xenia/cpu/export_resolver.h"
#include "xenia/cpu/processor.h"
#include "xenia/cpu/thread_state.h"
#include "xenia/cpu/xex_module.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/user_module.h"
#include "xenia/kernel/xthread.h"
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

  xe::cpu::ExportResolver export_resolver;
  auto processor =
      std::make_unique<xe::cpu::Processor>(&memory, &export_resolver);
  auto backend = std::make_unique<xe::cpu::backend::a64::A64Backend>();
  Check(processor->Setup(std::move(backend)), "Processor::Setup");

  // The XEX loader, the real XThread and the launch path allocate their own
  // guest stack, TLS and KTHREAD. The probe does not pre-map a stack page or
  // construct a ThreadState for the entry.

  // The kernel resolves modules through the same VirtualFileSystem the content
  // slice uses. Mount the probe's SD directory as sdmc: so the path passed to
  // LoadUserModule is literally sdmc:/nxbox/thread-test.xex on the host.
  xe::vfs::VirtualFileSystem file_system;
  auto host_device = std::make_unique<xe::vfs::HostPathDevice>(
      "sdmc:", "sdmc:/", true, false, "HostPath");
  Check(host_device->Initialize(), "initialize host path device");
  Check(file_system.RegisterDevice(std::move(host_device)),
        "register host path device");
  Check(file_system.ResolvePath("sdmc:\\nxbox\\thread-test.xex") != nullptr,
        "resolve sdmc:\\nxbox\\thread-test.xex through VFS");

  auto kernel = std::make_unique<xe::kernel::KernelState>(
      &memory, processor.get(), &file_system);
  Check(kernel != nullptr, "real KernelState constructed");
  Check(xe::kernel::KernelState::shared() == kernel.get(),
        "KernelState is the shared kernel");

  X_STATUS load_status = X_STATUS_UNSUCCESSFUL;
  auto module = kernel->LoadUserModule("sdmc:\\nxbox\\thread-test.xex", false,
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
  Check(kernel->IsModuleLoaded("thread-test.xex"), "module table contains thread-test.xex");
  Check(kernel->GetModule("thread-test.xex") != nullptr,
        "GetModule resolves thread-test.xex");

  // The marker page is part of the XEX data section; it starts zeroed.
  auto* marker = memory.TranslateVirtual<xe::be<uint32_t>*>(0x82020000u);
  Check(marker != nullptr, "marker data page is mapped");
  Check(marker != nullptr && *marker == 0, "marker page starts zero");

  auto main_thread = kernel->LaunchModule(module);
  Check(main_thread != nullptr, "KernelState::LaunchModule");
  if (!main_thread) {
    Line("failures: %d", g_failures);
    if (g_file) {
      fclose(g_file);
      g_file = nullptr;
    }
    std::_Exit(1);
  }
  Check(main_thread->main_thread(), "launched thread is the main thread");
  Check(!main_thread->is_running(), "main thread starts suspended");
  Check(main_thread->thread_state() != nullptr,
        "main thread has a real cpu::ThreadState");
  Check(main_thread->wait_handle() != nullptr,
        "main thread exposes a host wait handle");

  Check(main_thread->Resume() == X_STATUS_SUCCESS,
        "Resume() starts the guest main thread");
  const xe::threading::WaitResult wait_result =
      xe::threading::Wait(main_thread->wait_handle(), std::chrono::seconds(10));
  Check(wait_result == xe::threading::WaitResult::kSuccess,
        "guest main thread exited");

  if (marker) {
    Line("marker = 0x%08x", static_cast<uint32_t>(*marker));
  }
  Check(marker != nullptr && *marker == 42,
        "guest entry wrote marker 42 on the guest thread");

  auto* kthread = main_thread->guest_object<xe::kernel::X_KTHREAD>();
  Check(kthread != nullptr && kthread->terminated == 1,
        "guest KTHREAD is marked terminated");
  Check(kthread != nullptr &&
            kthread->thread_state == xe::kernel::KTHREAD_STATE_TERMINATED,
        "guest KTHREAD state is terminated");
  Check(!main_thread->is_running(), "XThread is no longer running");

  auto* thread_state = main_thread->thread_state();
  if (thread_state) {
    const uint32_t r3 =
        static_cast<uint32_t>(thread_state->context()->r[3]);
    Line("r3 = 0x%08x", r3);
    Check(r3 == 42, "guest entry returned 42 in r3");
  }

  Line("failures: %d", g_failures);
  if (g_file) {
    fclose(g_file);
    g_file = nullptr;
  }
  std::_Exit(g_failures == 0 ? 0 : 1);
  return 0;
}

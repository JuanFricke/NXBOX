// Guest scheduler probe: a synthetic XEX runs on the real main XThread, calls
// ExCreateThread through the xboxkrnl.exe import table, waits for the worker
// KTHREAD with KeWaitForSingleObject, and both threads exit. The probe never
// resolves or calls guest functions itself; it only loads the XEX through
// KernelState::LaunchModule and waits for the real threads.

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
#include "xboxkrnl_threading_horizon.h"
#include "xenia/base/memory.h"
#include "xenia/base/threading.h"
#include "xenia/cpu/backend/a64/a64_backend.h"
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

uint32_t ReadU32(xe::Memory* memory, uint32_t guest_address) {
  auto* value = memory->TranslateVirtual<xe::be<uint32_t>*>(guest_address);
  return value ? static_cast<uint32_t>(*value) : 0;
}

}  // namespace

int main(int, char**) {
  fsdevMountSdmc();
  mkdir("sdmc:/nxbox", 0777);
  g_file = fopen("sdmc:/nxbox/threadschedtest.log", "w");

  Line("NXBOX guest scheduler test");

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

  xe::vfs::VirtualFileSystem file_system;
  auto host_device = std::make_unique<xe::vfs::HostPathDevice>(
      "sdmc:", "sdmc:/", true, false, "HostPath");
  Check(host_device->Initialize(), "initialize host path device");
  Check(file_system.RegisterDevice(std::move(host_device)),
        "register host path device");
  Check(file_system.ResolvePath("sdmc:\\nxbox\\multithread-test.xex") != nullptr,
        "resolve sdmc:\\nxbox\\multithread-test.xex through VFS");

  auto kernel = std::make_unique<xe::kernel::KernelState>(
      &memory, processor.get(), &file_system);
  Check(kernel != nullptr, "real KernelState constructed");
  Check(kernel->guest_scheduler() != nullptr,
        "real GuestScheduler constructed");

  auto xboxkrnl =
      kernel->LoadKernelModule<nxbox::XboxkrnlThreadingModule>();
  Check(xboxkrnl != nullptr, "reduced xboxkrnl thread module loaded");
  Check(nxbox::XboxkrnlThreadingModule::shared() != nullptr,
        "xboxkrnl thread module is registered");
  Check(kernel->IsKernelModule("xboxkrnl.exe"),
        "module table knows xboxkrnl.exe");

  X_STATUS load_status = X_STATUS_UNSUCCESSFUL;
  auto module = kernel->LoadUserModule("sdmc:\\nxbox\\multithread-test.xex",
                                       false, &load_status);
  Check(module != nullptr, "KernelState::LoadUserModule(multithread)");
  if (!module) {
    Line("load status=0x%08x", load_status);
    Line("failures: %d", g_failures);
    if (g_file) {
      fclose(g_file);
      g_file = nullptr;
    }
    std::_Exit(1);
  }
  Check(kernel->FinishLoadingUserModule(module, false) == X_STATUS_SUCCESS,
        "imports resolve through XexModule");
  Check(module->entry_point() == 0x82010000u, "entry point is 0x82010000");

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
  Check(main_thread->fiber() != nullptr, "main thread runs on a scheduler fiber");
  Check(!main_thread->is_running(), "main thread starts suspended");

  Check(main_thread->Resume() == X_STATUS_SUCCESS,
        "Resume() readies the guest main thread");
  const xe::threading::WaitResult wait_result =
      xe::threading::Wait(main_thread->wait_handle(), std::chrono::seconds(20));
  Check(wait_result == xe::threading::WaitResult::kSuccess,
        "guest main thread exited");

  auto* threading_module = nxbox::XboxkrnlThreadingModule::shared();
  Check(threading_module != nullptr, "xboxkrnl module still owns the thread list");
  if (threading_module) {
    Line("ExCreateThread calls=%u KeWaitForSingleObject calls=%u",
         threading_module->create_calls(), threading_module->wait_calls());
    Check(threading_module->create_calls() == 1,
          "guest called ExCreateThread once");
    Check(threading_module->wait_calls() == 1,
          "guest called KeWaitForSingleObject once");
    Check(threading_module->created_threads().size() == 1,
          "module retained exactly one worker XThread");
    if (threading_module->created_threads().size() == 1) {
      auto* worker = threading_module->created_threads()[0].get();
      const uint32_t worker_id = ReadU32(&memory, 0x82020004u);
      Line("worker tid=%u state=%u exit=0x%08x", worker->thread_id(),
           worker->guest_object<xe::kernel::X_KTHREAD>()->thread_state,
           static_cast<uint32_t>(
               worker->guest_object<xe::kernel::X_KTHREAD>()->exit_status));
      Check(worker != main_thread.get(), "worker is a distinct XThread");
      Check(!worker->main_thread(), "worker is not the main thread");
      Check(worker->is_guest_thread(), "worker is a guest thread");
      Check(worker->fiber() != nullptr,
            "worker runs on a scheduler fiber");
      Check(worker->thread_id() == worker_id,
            "guest-visible thread id matches the worker XThread");
      Check(worker->scheduler_links().has_run,
            "GuestScheduler dispatched the worker at least once");
      Check(!worker->is_running(), "worker XThread is no longer running");

      auto* worker_kthread = worker->guest_object<xe::kernel::X_KTHREAD>();
      Check(worker_kthread != nullptr && worker_kthread->terminated == 1,
            "worker KTHREAD is marked terminated");
      Check(worker_kthread != nullptr &&
                worker_kthread->thread_state ==
                    xe::kernel::KTHREAD_STATE_TERMINATED,
            "worker KTHREAD state is terminated");
      Check(worker_kthread != nullptr &&
                static_cast<uint32_t>(worker_kthread->exit_status) == 42,
            "worker KTHREAD exit status is 42");
      Check(worker->thread_state() != nullptr &&
                static_cast<uint32_t>(worker->thread_state()->context()->r[3]) ==
                    42,
            "worker guest function returned 42 in r3");
    }
  }

  auto* kthread = main_thread->guest_object<xe::kernel::X_KTHREAD>();
  Check(kthread != nullptr && kthread->terminated == 1,
        "main KTHREAD is marked terminated");
  Check(kthread != nullptr &&
            kthread->thread_state == xe::kernel::KTHREAD_STATE_TERMINATED,
        "main KTHREAD state is terminated");
  Check(kthread != nullptr &&
            static_cast<uint32_t>(kthread->exit_status) == 42,
        "main KTHREAD exit status is 42");
  Check(main_thread->scheduler_links().has_run,
        "GuestScheduler dispatched the main thread at least once");
  Check(!main_thread->is_running(), "main XThread is no longer running");

  const uint32_t create_status = ReadU32(&memory, 0x8202000Cu);
  const uint32_t wait_status = ReadU32(&memory, 0x82020010u);
  const uint32_t worker_marker = ReadU32(&memory, 0x82020020u);
  const uint32_t main_marker = ReadU32(&memory, 0x82020008u);
  Line("create=0x%08x wait=0x%08x worker_marker=0x%x main_marker=0x%x",
       create_status, wait_status, worker_marker, main_marker);
  Check(create_status == 0, "ExCreateThread returned success to the guest");
  Check(wait_status == 0, "KeWaitForSingleObject returned success");
  Check(worker_marker == 42, "worker wrote marker 42 at its start context");
  Check(main_marker == 42, "main thread observed the worker marker");

  auto* thread_state = main_thread->thread_state();
  if (thread_state) {
    const uint32_t r3 = static_cast<uint32_t>(thread_state->context()->r[3]);
    Line("main r3 = 0x%08x", r3);
    Check(r3 == 42, "main guest function returned 42 in r3");
  }

  Line("failures: %d", g_failures);
  if (g_file) {
    fclose(g_file);
    g_file = nullptr;
  }
  std::_Exit(g_failures == 0 ? 0 : 1);
  return 0;
}

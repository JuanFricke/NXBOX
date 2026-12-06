// XAM launch-data probe: load a XEX that imports XamLoaderGetLaunchDataSize
// and XamLoaderGetLaunchData from xam.xex, let the reduced launch-data module
// fill the 0x34-byte record, and verify the guest sees it.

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
#include "launch_data_module_horizon.h"
#include "xenia/base/memory.h"
#include "xenia/cpu/backend/a64/a64_backend.h"
#include "xenia/cpu/export_resolver.h"
#include "xenia/cpu/processor.h"
#include "xenia/cpu/thread_state.h"
#include "xenia/cpu/xex_module.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/title_id_utils.h"
#include "xenia/kernel/user_module.h"
#include "xenia/kernel/xam/indie_game.h"
#include "xenia/kernel/xam/xam_content_device.h"
#include "xenia/memory.h"
#include "xenia/vfs/devices/host_path_device.h"
#include "xenia/vfs/virtual_file_system.h"

namespace {

using nxbox::GuestMemory;
using xe::X_RESULT;
using xe::X_STATUS;

constexpr const char* kPackageName =
    "4385C4E12BC17EA304939F3C11A4C2923C5F9F6658";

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
  g_file = fopen("sdmc:/nxbox/xamlaunchtest.log", "w");

  Line("NXBOX XAM launch-data import test");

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

  xe::vfs::VirtualFileSystem file_system;
  auto host_device = std::make_unique<xe::vfs::HostPathDevice>(
      "sdmc:", "sdmc:/", true, false, "HostPath");
  Check(host_device->Initialize(), "initialize sdmc: host device");
  Check(file_system.RegisterDevice(std::move(host_device)),
        "register sdmc: host device");

  auto kernel = std::make_unique<xe::kernel::KernelState>(
      &memory, processor.get(), &file_system);
  Check(kernel != nullptr, "real KernelState constructed");

  auto launch_module =
      kernel->LoadKernelModule<nxbox::LaunchDataModule>();
  Check(launch_module != nullptr, "reduced xam.xex launch-data module loaded");
  Check(nxbox::LaunchDataModule::shared() != nullptr,
        "launch-data module is registered");
  Check(kernel->IsKernelModule("xam.xex"), "module table knows xam.xex");

  const auto launch_data = xe::kernel::xam::MakeIndieGameLaunchData(
      kPackageName,
      static_cast<uint32_t>(xe::kernel::xam::DummyDeviceId::HDD));
  Check(launch_data.size() == 0x34, "launch record is 0x34 bytes");
  if (nxbox::LaunchDataModule::shared()) {
    nxbox::LaunchDataModule::shared()->set_launch_data(launch_data);
  }

  X_STATUS load_status = X_STATUS_UNSUCCESSFUL;
  auto module = kernel->LoadUserModule("sdmc:\\nxbox\\launch-data.xex", false,
                                       &load_status);
  Check(module != nullptr, "KernelState::LoadUserModule(import test)");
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

  processor->backend()->CommitExecutableRange(0x82010000u, 0x82020000u);
  auto thread_state = std::make_unique<xe::cpu::ThreadState>(
      processor.get(), 0x100, 0x82200000u, 0x821FF000u);
  auto* fn = processor->ResolveFunction(module->entry_point());
  Check(fn != nullptr, "ResolveFunction(0x82010000)");
  if (fn) {
    auto* context = thread_state->context();
    context->kernel_state = kernel.get();
    context->lr = 0xBCBCBCBCu;
    fn->Call(thread_state.get(), 0xBCBCBCBCu);
    Line("r3 = 0x%llx", static_cast<unsigned long long>(context->r[3]));
    Check(context->r[3] == 0xCAFEBABE,
          "guest XamLoaderGetLaunchData returned the record magic");

    Line("r31=0x%llx r4=0x%llx lr=0x%llx",
         static_cast<unsigned long long>(context->r[31]),
         static_cast<unsigned long long>(context->r[4]),
         static_cast<unsigned long long>(context->lr));
    auto* data = memory.TranslateVirtual<uint32_t*>(0x82020000u);
    auto* size = memory.TranslateVirtual<uint32_t*>(0x82020040u);
    const uint32_t size_value = size ? xe::load_and_swap<uint32_t>(size) : 0;
    Line("guest size slot = 0x%x", size_value);
    Check(data && xe::load_and_swap<uint32_t>(data) == 0xCAFEBABE,
          "guest data page holds the launch record");
    Check(size_value == 0x34, "guest size slot says 0x34");
  }
  if (nxbox::LaunchDataModule::shared()) {
    Line("size calls=%u data calls=%u",
         nxbox::LaunchDataModule::shared()->size_calls(),
         nxbox::LaunchDataModule::shared()->data_calls());
    Check(nxbox::LaunchDataModule::shared()->size_calls() == 1,
          "XamLoaderGetLaunchDataSize called once");
    Check(nxbox::LaunchDataModule::shared()->data_calls() == 1,
          "XamLoaderGetLaunchData called once");
  }
  Check(nxbox::LaunchDataModule::shared() &&
            nxbox::LaunchDataModule::shared()->launch_data().empty(),
        "launch record is handed out once");

  Line("failures: %d", g_failures);
  if (g_file) {
    fclose(g_file);
    g_file = nullptr;
  }
  std::_Exit(g_failures == 0 ? 0 : 1);
  return 0;
}

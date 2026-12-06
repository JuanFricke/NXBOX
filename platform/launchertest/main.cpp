// Content/launcher probe: mount the real content root and the user's own
// sysext host directory through the VirtualFileSystem, use Edge's real
// ContentManager to mount a GOD package, round-trip the 0x34 XNA launch record,
// resolve xna_titlelauncher.xex through system.manifest, and load/execute a
// launcher XEX through the real kernel module path.

#include <switch.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "guest_memory_horizon.h"
#include "xenia/base/memory.h"
#include "xenia/cpu/backend/a64/a64_backend.h"
#include "xenia/cpu/processor.h"
#include "xenia/cpu/thread_state.h"
#include "xenia/cpu/xex_module.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/title_id_utils.h"
#include "xenia/kernel/user_module.h"
#include "xenia/kernel/xam/content_manager.h"
#include "xenia/kernel/xam/indie_game.h"
#include "xenia/kernel/xam/system_manifest.h"
#include "xenia/kernel/xam/xam_content_device.h"
#include "xenia/memory.h"
#include "xenia/vfs/devices/host_path_device.h"
#include "xenia/vfs/entry.h"
#include "xenia/vfs/file.h"
#include "xenia/vfs/virtual_file_system.h"

namespace {

using nxbox::GuestMemory;
using xe::X_RESULT;
using xe::X_STATUS;

constexpr const char* kContentRoot = "sdmc:/nxbox/content";
constexpr const char* kSysextFixtureRoot = "sdmc:/nxbox/sysext-fixture";
constexpr const char* kLauncherName = "xna_titlelauncher.xex";
constexpr const char* kLauncherVersion = "00000001";
constexpr uint32_t kLauncherVersionValue = 1;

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

bool WriteFile(const char* path, const void* data, size_t size) {
  FILE* file = fopen(path, "wb");
  if (!file) {
    return false;
  }
  const size_t written = fwrite(data, 1, size, file);
  fclose(file);
  return written == size;
}

std::vector<uint8_t> ReadEntry(xe::vfs::Entry* entry) {
  std::vector<uint8_t> data;
  if (!entry) {
    return data;
  }
  xe::vfs::File* file = nullptr;
  if (XFAILED(entry->Open(xe::vfs::FileAccess::kFileReadData, &file)) || !file) {
    return data;
  }
  data.resize(entry->size());
  size_t bytes_read = 0;
  const X_STATUS status = file->ReadSync(data, 0, &bytes_read);
  file->Destroy();
  if (XFAILED(status) || bytes_read != data.size()) {
    data.clear();
  }
  return data;
}

// The real manifest parser wants an XMNP header, the system version at 0x14C,
// and name/version entries. A synthetic one lets the probe exercise the same
// lookup without any console system file.
std::vector<uint8_t> MakeTestManifest(std::string_view name,
                                      uint32_t version) {
  constexpr size_t kVersionOffset = 0x14C;
  constexpr size_t kEntriesOffset = 0x150;
  const size_t entry_size = 2 + name.size() + 1 + 4;
  std::vector<uint8_t> manifest(kEntriesOffset + entry_size, 0);
  std::memcpy(manifest.data(), "XMNP", 4);
  xe::store_and_swap<uint32_t>(manifest.data() + kVersionOffset, version);
  xe::store_and_swap<uint16_t>(manifest.data() + kEntriesOffset,
                               static_cast<uint16_t>(name.size() + 1));
  std::memcpy(manifest.data() + kEntriesOffset + 2, name.data(), name.size());
  xe::store_and_swap<uint32_t>(
      manifest.data() + kEntriesOffset + 2 + name.size() + 1, version);
  return manifest;
}

}  // namespace

int main(int, char**) {
  fsdevMountSdmc();
  mkdir("sdmc:/nxbox", 0777);
  mkdir(kSysextFixtureRoot, 0777);
  mkdir("sdmc:/nxbox/sysext-fixture/00000001", 0777);
  g_file = fopen("sdmc:/nxbox/launchertest.log", "w");

  Line("NXBOX content/launcher test");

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

  xe::vfs::VirtualFileSystem file_system;
  auto host_device = std::make_unique<xe::vfs::HostPathDevice>(
      "sdmc:", "sdmc:/", true, false, "HostPath");
  Check(host_device->Initialize(), "initialize sdmc: host device");
  Check(file_system.RegisterDevice(std::move(host_device)),
        "register sdmc: host device");

  auto kernel = std::make_unique<xe::kernel::KernelState>(
      &memory, processor.get(), &file_system);
  Check(kernel != nullptr, "real KernelState constructed");
  Check(xe::kernel::KernelState::shared() == kernel.get(),
        "KernelState is the shared kernel");

  // The probe writes its own sysext fixture: system.manifest plus a launcher
  // XEX. The real system files come from the user and are never committed.
  std::vector<uint8_t> test_xex;
  Check(ReadFile("sdmc:/nxbox/test.xex", &test_xex), "read test.xex");
  if (test_xex.empty()) {
    Line("missing sdmc:/nxbox/test.xex");
    Line("failures: %d", g_failures);
    if (g_file) {
      fclose(g_file);
      g_file = nullptr;
    }
    std::_Exit(1);
  }
  Check(WriteFile(
            "sdmc:/nxbox/sysext-fixture/00000001/xna_titlelauncher.xex",
            test_xex.data(), test_xex.size()),
        "write synthetic sysext launcher");
  const auto manifest = MakeTestManifest(kLauncherName, kLauncherVersionValue);
  Check(WriteFile("sdmc:/nxbox/sysext-fixture/system.manifest",
                  manifest.data(), manifest.size()),
        "write synthetic system.manifest");

  auto sysext_device = std::make_unique<xe::vfs::HostPathDevice>(
      xe::kernel::xam::kSystemExtPartition, kSysextFixtureRoot, true, false,
      "FATX");
  Check(sysext_device->Initialize(), "initialize sysext host device");
  Check(file_system.RegisterDevice(std::move(sysext_device)),
        "register sysext host device");

  const std::string launcher_path =
      xe::kernel::xam::FindSystemExtFile(kLauncherName);
  Line("launcher path=%s", launcher_path.c_str());
  Check(!launcher_path.empty(),
        "resolve xna_titlelauncher.xex through system.manifest");
  const std::string expected_launcher_path =
      std::string(xe::kernel::xam::kSystemExtPartition) + "\\" +
      kLauncherVersion + "\\" + kLauncherName;
  Check(launcher_path == expected_launcher_path,
        "launcher path uses the manifest's version folder");

  auto* launcher_entry = file_system.ResolvePath(launcher_path);
  Check(launcher_entry != nullptr, "launcher resolves through VFS");
  if (launcher_entry) {
    const auto launcher_header = ReadEntry(launcher_entry);
    Check(launcher_header.size() >= 4 &&
              std::memcmp(launcher_header.data(), "XEX2", 4) == 0,
          "resolved launcher is a XEX");
  }

  X_STATUS launcher_status = X_STATUS_UNSUCCESSFUL;
  auto launcher =
      kernel->LoadUserModule(launcher_path, false, &launcher_status);
  Check(launcher != nullptr, "KernelState::LoadUserModule(launcher)");
  if (launcher) {
    Check(kernel->FinishLoadingUserModule(launcher, false) == X_STATUS_SUCCESS,
          "KernelState::FinishLoadingUserModule(launcher)");
    Check(launcher->entry_point() == 0x82010000u,
          "launcher entry point is 0x82010000");
    processor->backend()->CommitExecutableRange(0x82010000u, 0x82020000u);
    auto thread_state = std::make_unique<xe::cpu::ThreadState>(
        processor.get(), 0x100, 0x82200000u, 0x821FF000u);
    auto* fn = processor->ResolveFunction(launcher->entry_point());
    Check(fn != nullptr, "ResolveFunction(0x82010000)");
    if (fn) {
      auto* context = thread_state->context();
      context->lr = 0xBCBCBCBCu;
      fn->Call(thread_state.get(), 0xBCBCBCBCu);
      Line("r3 = 0x%llx", static_cast<unsigned long long>(context->r[3]));
      Check(context->r[3] == 42, "launcher entry returned 42 in r3");
    }
  }

  // ContentManager is Edge's real implementation. The content root is the
  // standard XUID/title/type layout; the package is staged there by the test
  // setup, never by the probe.
  auto content_manager = std::make_unique<xe::kernel::xam::ContentManager>(
      kernel.get(), kContentRoot);
  Check(content_manager != nullptr, "real ContentManager constructed");

  const auto records = content_manager->ListContent(
      static_cast<uint32_t>(xe::kernel::xam::DummyDeviceId::HDD), 0,
      xe::kernel::kXN_2002,
      xe::XContentType::kMarketplaceContent);
  Check(!records.empty(), "ContentManager finds the staged GOD package");
  if (!records.empty()) {
    const auto& record = records.front();
    const std::string package_name = record.file_name();
    Line("package=%s", package_name.c_str());
    Check(package_name.find("4385C4E12BC17EA304939F3C11A4C2923C5F9F6658") == 0,
          "ContentManager reads the package file name");

    const auto launch_data = xe::kernel::xam::MakeIndieGameLaunchData(
        package_name,
        static_cast<uint32_t>(xe::kernel::xam::DummyDeviceId::HDD));
    Check(launch_data.size() == 0x34, "launch record is 0x34 bytes");
    Check(launch_data.size() >= 4 &&
              xe::load_and_swap<uint32_t>(launch_data.data()) == 0xCAFEBABEU,
          "launch record has the dashboard magic");
    Check(xe::kernel::xam::IndieGameLaunchFileName(launch_data) == package_name,
          "launch record round-trips the package file name");

    const auto package_path =
        content_manager->IndieGamePackagePath(package_name);
    Check(!package_path.empty(), "IndieGamePackagePath finds the package");
    Check(package_path.filename().string() == package_name,
          "IndieGamePackagePath returns the launch record's package");

    auto package =
        content_manager->ResolvePackage("GAME", 0, record);
    Check(package != nullptr && package->is_mounted(),
          "ContentManager mounts the package");
    if (package) {
      package->LinkRoot();
      auto* game_root = file_system.ResolvePath("GAME:\\");
      Check(game_root != nullptr, "GAME: resolves through the VFS mount");
      auto* game_info = file_system.ResolvePath("GAME:\\GameInfo.xml");
      Check(game_info != nullptr, "GameInfo.xml resolves under GAME:");
      if (game_info) {
        const auto xml = ReadEntry(game_info);
        Check(xml.size() >= 2 &&
                  ((xml[0] == 0xFF && xml[1] == 0xFE) ||
                   (xml[0] == 0xFE && xml[1] == 0xFF)),
              "GameInfo.xml is UTF-16 with a BOM");
      }
      auto* managed_exe =
          file_system.ResolvePath("GAME:\\584E07D1\\IMAK3Z0MB1EGAEM.exe");
      Check(managed_exe != nullptr,
            "managed executable resolves under GAME:");
      if (managed_exe) {
        const auto exe = ReadEntry(managed_exe);
        Check(exe.size() >= 2 && exe[0] == 'M' && exe[1] == 'Z',
              "managed executable is a PE image");
      }
    }
  }

  Line("failures: %d", g_failures);
  if (g_file) {
    fclose(g_file);
    g_file = nullptr;
  }
  std::_Exit(g_failures == 0 ? 0 : 1);
  return 0;
}

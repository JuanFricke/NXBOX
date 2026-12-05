#include <switch.h>
#include <sys/stat.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "content_package_horizon.h"
#include "xenia/base/memory.h"
#include "xenia/kernel/xam/indie_game.h"
#include "xenia/vfs/devices/xcontent_container_device.h"
#include "xenia/vfs/entry.h"
#include "xenia/vfs/file.h"
#include "xenia/vfs/virtual_file_system.h"

namespace {

using xe::X_STATUS;

constexpr const char* kContentRoot = "sdmc:/nxbox/content";
constexpr const char* kMountPath = "\\Device\\Content\\00000002";

FILE* g_file = nullptr;
int g_failures = 0;

void Line(const char* fmt, ...) {
  char buffer[1024];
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

std::vector<uint8_t> ReadEntry(xe::vfs::Entry* entry) {
  if (!entry || (entry->attributes() & xe::vfs::kFileAttributeDirectory)) {
    return {};
  }
  xe::vfs::File* file = nullptr;
  if (entry->Open(xe::vfs::FileAccess::kFileReadData, &file) !=
          X_STATUS_SUCCESS ||
      !file) {
    return {};
  }
  std::vector<uint8_t> data(entry->size());
  size_t bytes_read = 0;
  const X_STATUS status = file->ReadSync(data, 0, &bytes_read);
  file->Destroy();
  if (XFAILED(status) || bytes_read != data.size()) {
    return {};
  }
  return data;
}

}  // namespace

int main(int, char**) {
  fsdevMountSdmc();
  mkdir("sdmc:/nxbox", 0777);
  g_file = fopen("sdmc:/nxbox/contenttest.log", "w");

  Line("NXBOX GOD content directory test");

  const auto package = nxbox::FindContentPackage(kContentRoot);
  Check(!package.empty(), "find GOD package under content root");
  if (package.empty()) {
    Line("missing package under %s", kContentRoot);
    Line("failures: %d", g_failures);
    std::_Exit(1);
  }
  const std::string package_name = package.filename().string();
  Line("package=%s", package_name.c_str());

  auto device = xe::vfs::XContentContainerDevice::CreateContentDevice(
      kMountPath, package);
  Check(device != nullptr, "create STFS content device");
  if (!device || !device->Initialize()) {
    Check(false, "initialize STFS content device");
    Line("failures: %d", g_failures);
    std::_Exit(1);
  }
  Check(true, "initialize STFS content device");

  xe::vfs::VirtualFileSystem vfs;
  Check(vfs.RegisterDevice(std::move(device)),
        "register STFS device in VirtualFileSystem");

  auto* game_info_bin =
      vfs.ResolvePath(std::string(kMountPath) + "\\GameInfo.bin");
  Check(game_info_bin != nullptr, "resolve GameInfo.bin");
  const auto game_info_data = ReadEntry(game_info_bin);
  Line("GameInfo.bin bytes=%zu first=%02x%02x%02x%02x", game_info_data.size(),
       game_info_data.size() > 0 ? game_info_data[0] : 0,
       game_info_data.size() > 1 ? game_info_data[1] : 0,
       game_info_data.size() > 2 ? game_info_data[2] : 0,
       game_info_data.size() > 3 ? game_info_data[3] : 0);
  const auto game_info = nxbox::ParseGameInfoBin(game_info_data);
  Check(game_info.has_value(), "parse GameInfo.bin EXEC block");
  if (!game_info) {
    Line("failures: %d", g_failures);
    std::_Exit(1);
  }

  Line("virtual_id=%s", game_info->virtual_title_id.c_str());
  Line("exe=%s platform='%s'", game_info->executable_name.c_str(),
       game_info->platform.c_str());
  Line("title_id=0x%08X name='%s'", game_info->title_id,
       game_info->title_name.c_str());
  Check(game_info->virtual_title_id.size() == 32,
        "virtual title ID is 32 characters");
  Check(!game_info->executable_name.empty(), "GameInfo.bin names an executable");
  Check(game_info->platform.starts_with("Xbox 360"),
        "GameInfo.bin names the Xbox 360 platform");
  Check(game_info->title_id != 0, "COMM chunk carries the game title ID");
  Check(!game_info->title_name.empty(), "TITL chunk carries the title name");

  const auto indie_game = xe::kernel::xam::ReadIndieGame(package);
  Check(indie_game.has_value(), "ReadIndieGame parses the same package");
  if (indie_game) {
    Check(indie_game->virtual_title_id == game_info->virtual_title_id,
          "GameInfo.xml and GameInfo.bin agree on the virtual title ID");
    Check(indie_game->title_id == game_info->title_id,
          "GameInfo.xml and GameInfo.bin agree on the title ID");
    Check(indie_game->name == game_info->title_name,
          "GameInfo.xml and GameInfo.bin agree on the title name");
  }

  const std::string exe_path =
      std::string(kMountPath) + "\\584E07D1\\" + game_info->executable_name;
  auto* exe_entry = vfs.ResolvePath(exe_path);
  Check(exe_entry != nullptr, "the named executable exists in the package");
  const auto exe = ReadEntry(exe_entry);
  Check(exe.size() >= 0x40 && exe[0] == 'M' && exe[1] == 'Z',
        "the named executable is a managed PE");
  if (exe.size() >= 0x40) {
    const uint32_t pe_offset = xe::load<uint32_t>(exe.data() + 0x3C);
    Check(pe_offset + 4 <= exe.size() && exe[pe_offset] == 'P' &&
              exe[pe_offset + 1] == 'E',
          "the named executable has a PE signature");
  }

  const auto launch_data =
      xe::kernel::xam::MakeIndieGameLaunchData(package_name, 1);
  Check(launch_data.size() == 0x34, "launch data is 0x34 bytes");
  Check(launch_data.size() >= 4 &&
            xe::load_and_swap<uint32_t>(launch_data.data()) == 0xCAFEBABEU,
        "launch data has the dashboard magic");
  Check(xe::kernel::xam::IndieGameLaunchFileName(launch_data) == package_name,
        "launch data round-trips the discovered package name");

  Line("failures: %d", g_failures);
  if (g_file) {
    fclose(g_file);
    g_file = nullptr;
  }
  std::_Exit(g_failures == 0 ? 0 : 1);
  return 0;
}

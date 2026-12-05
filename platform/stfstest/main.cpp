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

#include "xenia/base/memory.h"
#include "xenia/base/string.h"
#include "xenia/kernel/title_id_utils.h"
#include "xenia/kernel/xam/indie_game.h"
#include "xenia/vfs/devices/xcontent_container_device.h"
#include "xenia/vfs/entry.h"
#include "xenia/vfs/file.h"

namespace {

using xe::X_STATUS;
using xe::vfs::Entry;

constexpr const char* kPackagePath = "sdmc:/nxbox/package";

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

// ResolvePath is protected in XContentContainerDevice (it is public on the
// Device base), so go through the base interface.
xe::vfs::Entry* Resolve(xe::vfs::Device* device, std::string_view path) {
  return device->ResolvePath(path);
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

uint16_t LoadU16(const std::vector<uint8_t>& data, size_t offset) {
  if (offset + sizeof(uint16_t) > data.size()) {
    return 0;
  }
  return xe::load<uint16_t>(data.data() + offset);
}

uint32_t LoadU32(const std::vector<uint8_t>& data, size_t offset) {
  if (offset + sizeof(uint32_t) > data.size()) {
    return 0;
  }
  return xe::load<uint32_t>(data.data() + offset);
}

// A .NET/XNA executable is a PE32 image whose CLR runtime header data
// directory (index 14) is present. Native XEX imports are not this shape.
bool DescribeManagedPe(const std::vector<uint8_t>& exe) {
  if (exe.size() < 0x40 || exe[0] != 'M' || exe[1] != 'Z') {
    Line("PE: missing MZ header");
    return false;
  }
  const uint32_t pe_offset = LoadU32(exe, 0x3C);
  if (pe_offset + 0x18 > exe.size() || exe[pe_offset] != 'P' ||
      exe[pe_offset + 1] != 'E' || exe[pe_offset + 2] != 0 ||
      exe[pe_offset + 3] != 0) {
    Line("PE: missing PE signature at 0x%x", pe_offset);
    return false;
  }
  const uint16_t machine = LoadU16(exe, pe_offset + 4);
  const uint16_t section_count = LoadU16(exe, pe_offset + 6);
  const uint16_t optional_size = LoadU16(exe, pe_offset + 20);
  const size_t optional = pe_offset + 24;
  const uint16_t optional_magic = LoadU16(exe, optional);
  const uint32_t directory_count = LoadU32(exe, optional + 92);
  const size_t clr_directory = optional + 96 + 14 * 8;
  const uint32_t clr_rva = LoadU32(exe, clr_directory);
  const uint32_t clr_size = LoadU32(exe, clr_directory + 4);
  Line(
      "PE: machine=0x%04x sections=%u optional=0x%x magic=0x%x dirs=%u "
      "CLR=0x%x+0x%x",
      machine, section_count, optional_size, optional_magic, directory_count,
      clr_rva, clr_size);
  return optional_magic == 0x10B && directory_count > 14 && clr_rva != 0 &&
         clr_size != 0;
}

}  // namespace

int main(int, char**) {
  fsdevMountSdmc();
  mkdir("sdmc:/nxbox", 0777);
  g_file = fopen("sdmc:/nxbox/stfstest.log", "w");

  Line("NXBOX STFS/XContent package test");

  auto header =
      xe::vfs::XContentContainerDevice::ReadContainerHeader(kPackagePath);
  Check(header != nullptr, "read XContent container header");
  if (!header) {
    Line("missing %s", kPackagePath);
    Line("failures: %d", g_failures);
    std::_Exit(1);
  }

  Check(header->content_header.is_magic_valid(), "XContent magic is valid");
  const auto content_type = header->content_metadata.content_type.get();
  const auto package_title_id =
      header->content_metadata.execution_info.title_id.get();
  const bool is_stfs = header->content_metadata.volume_type ==
                       xe::vfs::XContentVolumeType::kStfs;
  Check(static_cast<uint32_t>(content_type) ==
            static_cast<uint32_t>(xe::XContentType::kMarketplaceContent),
        "content type is marketplace content");
  Check(package_title_id == xe::kernel::kXN_2002,
        "package is XNA title-launcher content");
  Check(is_stfs, "volume type is STFS");
  Check(header->is_package_readonly(), "STFS package is read-only");

  const auto display_name =
      header->content_metadata.display_name(xe::XLanguage::kEnglish);
  const auto title_name = header->content_metadata.title_name();
  const auto publisher = header->content_metadata.publisher();
  Line("title_id=0x%08X header_size=0x%X blocks=%u free=%u data_files=%u",
       package_title_id, header->content_header.header_size.get(),
       header->content_metadata.volume_descriptor.stfs.total_block_count.get(),
       header->content_metadata.volume_descriptor.stfs.free_block_count.get(),
       header->content_metadata.data_file_count.get());
  Line("display_name='%s'", xe::to_utf8(display_name).c_str());
  Line("title_name='%s'", xe::to_utf8(title_name).c_str());
  Line("publisher='%s'", xe::to_utf8(publisher).c_str());

  auto device = xe::vfs::XContentContainerDevice::CreateContentDevice(
      "\\Device\\Content\\00000002", kPackagePath);
  Check(device != nullptr, "create STFS content device");
  if (!device || !device->Initialize()) {
    Check(false, "initialize STFS content device");
    Line("failures: %d", g_failures);
    std::_Exit(1);
  }
  Check(true, "initialize STFS content device");

  auto* root = Resolve(device.get(), "");
  Check(root != nullptr, "resolve package root");
  if (root) {
    Line("root entries: %zu", root->children().size());
    for (const auto& child : root->children()) {
      Line("  %s%s size=0x%zx",
           (child->attributes() & xe::vfs::kFileAttributeDirectory) ? "[D] "
                                                                    : "    ",
           child->name().c_str(), child->size());
    }
  }

  auto* game_info_xml = Resolve(device.get(), "GameInfo.xml");
  Check(game_info_xml != nullptr, "resolve GameInfo.xml");
  const auto xml = ReadEntry(game_info_xml);
  Check(xml.size() == game_info_xml->size() && !xml.empty(),
        "read GameInfo.xml through STFS");
  Check(xml.size() >= 2 && ((xml[0] == 0xFE && xml[1] == 0xFF) ||
                            (xml[0] == 0xFF && xml[1] == 0xFE)),
        "GameInfo.xml is UTF-16 with a BOM");

  // The XNA launcher's content folder holds the game's own root, with the
  // managed executable under its Content subfolder.
  auto* game_dir = Resolve(device.get(), "584E07D1");
  Check(game_dir != nullptr, "resolve launcher content folder");
  if (game_dir) {
    Line("584E07D1 children: %zu", game_dir->children().size());
    for (const auto& child : game_dir->children()) {
      Line("  %s%s", (child->attributes() & xe::vfs::kFileAttributeDirectory)
                          ? "[D] "
                          : "    ",
           child->name().c_str());
    }
  }
  auto* content_dir = Resolve(device.get(), "584E07D1\\Content");
  Check(content_dir != nullptr, "resolve Content folder");
  if (content_dir) {
    Line("Content children: %zu", content_dir->children().size());
    for (const auto& child : content_dir->children()) {
      Line("  %s%s", (child->attributes() & xe::vfs::kFileAttributeDirectory)
                          ? "[D] "
                          : "    ",
           child->name().c_str());
    }
  }
  auto* exe_entry =
      Resolve(device.get(), "584E07D1\\IMAK3Z0MB1EGAEM.exe");
  Check(exe_entry != nullptr, "resolve managed executable");
  const auto exe = ReadEntry(exe_entry);
  Check(exe_entry != nullptr && exe.size() == exe_entry->size() && !exe.empty(),
        "read managed executable through STFS");
  Check(DescribeManagedPe(exe), "executable is a managed PE32 assembly");

  const auto game = xe::kernel::xam::ReadIndieGame(kPackagePath);
  Check(game.has_value(), "ReadIndieGame parses GameInfo.xml");
  if (game) {
    Line("indie title_id=0x%08X name='%s' virtual_id='%s' icon=0x%zx",
         game->title_id, game->name.c_str(), game->virtual_title_id.c_str(),
         game->icon.size());
    Check(game->title_id != 0 && game->title_id != xe::kernel::kXN_2002,
          "indie game has its own title ID");
    Check(!game->name.empty(), "indie game has a name");
    Check(!game->virtual_title_id.empty(), "indie game has a virtual title ID");
    Check(game->icon.size() > 8 && game->icon[0] == 0x89 &&
              game->icon[1] == 'P' && game->icon[2] == 'N' &&
              game->icon[3] == 'G',
          "indie game icon is a PNG");
  }

  const std::string package_name =
      std::filesystem::path(kPackagePath).filename().string();
  const auto launch_data =
      xe::kernel::xam::MakeIndieGameLaunchData(package_name, 1);
  Check(launch_data.size() == 0x34, "launch data is 0x34 bytes");
  Check(launch_data.size() >= 4 &&
            xe::load_and_swap<uint32_t>(launch_data.data()) == 0xCAFEBABEU,
        "launch data has the dashboard magic");
  Check(xe::kernel::xam::IndieGameLaunchFileName(launch_data) == package_name,
        "launch data round-trips the package file name");
  Check(launch_data.size() >= 0x34 &&
            xe::load_and_swap<uint32_t>(launch_data.data() + 0x30) == 1,
        "launch data carries the device ID");
  Check(xe::kernel::xam::MakeIndieGameLaunchData("", 1).empty(),
        "empty package name is rejected");
  Check(xe::kernel::xam::MakeIndieGameLaunchData(std::string(0x2B, 'x'), 1)
            .empty(),
        "overlong package name is rejected");

  Line("failures: %d", g_failures);
  if (g_file) {
    fclose(g_file);
    g_file = nullptr;
  }
  std::_Exit(g_failures == 0 ? 0 : 1);
  return 0;
}

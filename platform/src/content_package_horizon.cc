#include "content_package_horizon.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

#include "xenia/base/string.h"

namespace nxbox {

namespace {

uint32_t LoadBe32(const uint8_t* p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) |
         (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}

std::string ReadCString(std::span<const uint8_t> data, size_t offset,
                        size_t max_length) {
  if (offset >= data.size()) {
    return {};
  }
  const size_t available = std::min(max_length, data.size() - offset);
  const char* start = reinterpret_cast<const char*>(data.data() + offset);
  size_t length = 0;
  while (length < available && start[length]) {
    ++length;
  }
  return std::string(start, length);
}

std::string ReadUtf16Be(std::span<const uint8_t> data, size_t offset,
                        size_t max_bytes) {
  std::u16string text;
  if (offset >= data.size()) {
    return {};
  }
  const size_t available = std::min(max_bytes, data.size() - offset);
  for (size_t i = 0; i + 1 < available; i += 2) {
    const char16_t c = static_cast<char16_t>(
        (uint16_t(data[offset + i]) << 8) | uint16_t(data[offset + i + 1]));
    if (!c) {
      break;
    }
    text.push_back(c);
  }
  return xe::to_utf8(text);
}

bool IsContentMagic(const uint8_t* magic) {
  return std::memcmp(magic, "CON ", 4) == 0 ||
         std::memcmp(magic, "LIVE", 4) == 0 ||
         std::memcmp(magic, "PIRS", 4) == 0;
}

}  // namespace

std::filesystem::path FindContentPackage(const std::filesystem::path& root) {
  std::error_code ec;
  if (!std::filesystem::is_directory(root, ec) || ec) {
    return {};
  }

  std::vector<std::filesystem::path> packages;
  std::filesystem::recursive_directory_iterator it(
      root, std::filesystem::directory_options::skip_permission_denied, ec);
  const std::filesystem::recursive_directory_iterator end;
  for (; !ec && it != end; it.increment(ec)) {
    std::error_code file_ec;
    if (it.depth() > 6 || !it->is_regular_file(file_ec) || file_ec) {
      continue;
    }
    FILE* file = fopen(it->path().string().c_str(), "rb");
    if (!file) {
      continue;
    }
    uint8_t magic[4] = {};
    const bool read = fread(magic, 1, sizeof(magic), file) == sizeof(magic);
    fclose(file);
    if (read && IsContentMagic(magic)) {
      packages.push_back(it->path());
    }
  }
  if (packages.empty()) {
    return {};
  }
  std::ranges::sort(packages);
  return packages.front();
}

std::optional<GameInfoBin> ParseGameInfoBin(std::span<const uint8_t> data) {
  if (data.size() < 8 || std::memcmp(data.data(), "EXEC", 4) != 0) {
    return std::nullopt;
  }
  const uint32_t header_size = LoadBe32(data.data() + 4);
  const size_t chunk_offset = 8 + size_t(header_size);
  if (chunk_offset > data.size()) {
    return std::nullopt;
  }

  // The virtual title ID occupies the 32 characters at 0x08 plus its
  // terminator; the executable name starts at 0x29 and runs to the platform
  // string at 0x54.
  GameInfoBin info;
  info.virtual_title_id = ReadCString(data, 8, 33);
  info.executable_name = ReadCString(data, 0x29, 0x2B);
  info.platform = ReadCString(data, 0x54, 0x40);
  if (info.virtual_title_id.empty() || info.executable_name.empty()) {
    return std::nullopt;
  }

  size_t offset = chunk_offset;
  while (offset + 8 <= data.size()) {
    const uint8_t* chunk = data.data() + offset;
    const uint32_t chunk_size = LoadBe32(chunk + 4);
    const size_t payload_offset = offset + 8;
    if (chunk_size > data.size() - payload_offset) {
      break;
    }
    if (std::memcmp(chunk, "COMM", 4) == 0 && chunk_size >= 4) {
      info.title_id = LoadBe32(data.data() + payload_offset);
    } else if (std::memcmp(chunk, "TITL", 4) == 0) {
      info.title_name = ReadUtf16Be(data, payload_offset, chunk_size);
    }
    offset = payload_offset + chunk_size;
  }
  return info;
}

}  // namespace nxbox

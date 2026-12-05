#include "xenia/base/filesystem.h"

#include <cstdio>
#include <string>

#include "xenia/base/string.h"

// Horizon runs newlib over devoptab mounts (sdmc:, etc.). std::filesystem works
// through the same paths; only the POSIX-specific helpers need replacing.

namespace xe {

Utf8Path path_to_utf8(const std::filesystem::path& path) {
  return Utf8Path(path.string());
}

std::u16string path_to_utf16(const std::filesystem::path& path) {
  return xe::to_utf16(path.string());
}

std::filesystem::path to_path(const std::string_view source) { return source; }

std::filesystem::path to_path(const std::u16string_view source) {
  return xe::to_utf8(source);
}

namespace filesystem {

FILE* OpenFile(const std::filesystem::path& path,
               const std::string_view mode) {
  return fopen(path.string().c_str(), std::string(mode).c_str());
}

bool CreateEmptyFile(const std::filesystem::path& path) {
  FILE* file = fopen(path.string().c_str(), "wb");
  if (!file) {
    return false;
  }
  fclose(file);
  return true;
}

}  // namespace filesystem
}  // namespace xe

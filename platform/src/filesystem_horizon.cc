#include "xenia/base/filesystem.h"

#include <sys/stat.h>

#include <cstdio>
#include <optional>
#include <string>
#include <vector>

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

namespace {

// Edge's POSIX FileHandle uses pread/pwrite. newlib has the stdio equivalents
// but no file-descriptor offsets without a seek, so the handle keeps its own
// FILE and serializes reads through it. STFS mounts only read, and each handle
// owns its FILE, so no sharing is involved.
class HorizonFileHandle : public FileHandle {
 public:
  HorizonFileHandle(std::filesystem::path path, FILE* file, bool append_only)
      : FileHandle(std::move(path)), file_(file), append_only_(append_only) {}
  ~HorizonFileHandle() override {
    if (file_) {
      fclose(file_);
      file_ = nullptr;
    }
  }

  bool Read(size_t file_offset, void* buffer, size_t buffer_length,
            size_t* out_bytes_read) override {
    if (!file_ ||
        fseeko(file_, static_cast<off_t>(file_offset), SEEK_SET) != 0) {
      if (out_bytes_read) {
        *out_bytes_read = 0;
      }
      return false;
    }
    const size_t read = fread(buffer, 1, buffer_length, file_);
    if (out_bytes_read) {
      *out_bytes_read = read;
    }
    return true;
  }

  bool Write(size_t file_offset, const void* buffer, size_t buffer_length,
             size_t* out_bytes_written) override {
    if (!file_) {
      if (out_bytes_written) {
        *out_bytes_written = 0;
      }
      return false;
    }
    const int origin = append_only_ ? SEEK_END : SEEK_SET;
    const off_t offset = append_only_ ? 0 : static_cast<off_t>(file_offset);
    if (fseeko(file_, offset, origin) != 0) {
      if (out_bytes_written) {
        *out_bytes_written = 0;
      }
      return false;
    }
    const size_t written = fwrite(buffer, 1, buffer_length, file_);
    if (out_bytes_written) {
      *out_bytes_written = written;
    }
    return true;
  }

  bool SetLength(size_t length) override {
    // newlib has no ftruncate/truncate. Only read-only content packages are
    // opened today, so report the capability honestly.
    (void)length;
    return false;
  }

  bool SetTimes(uint64_t create_timestamp, uint64_t access_timestamp,
                uint64_t write_timestamp) override {
    (void)create_timestamp;
    (void)access_timestamp;
    (void)write_timestamp;
    return false;
  }

  void Flush() override {
    if (file_) {
      fflush(file_);
    }
  }

 private:
  FILE* file_ = nullptr;
  bool append_only_ = false;
};

}  // namespace

std::unique_ptr<FileHandle> FileHandle::OpenExisting(
    const std::filesystem::path& path, uint32_t desired_access) {
  const bool wants_read =
      desired_access & (FileAccess::kGenericRead | FileAccess::kFileReadData |
                        FileAccess::kGenericExecute | FileAccess::kGenericAll);
  const bool wants_write =
      desired_access & (FileAccess::kGenericWrite | FileAccess::kFileWriteData |
                        FileAccess::kFileAppendData | FileAccess::kGenericAll);
  const bool append_only =
      (desired_access & FileAccess::kFileAppendData) && !wants_read &&
      !(desired_access &
        (FileAccess::kGenericWrite | FileAccess::kFileWriteData |
         FileAccess::kGenericAll));
  const char* mode = wants_write ? "r+b" : "rb";
  FILE* file = fopen(path.string().c_str(), mode);
  if (!file) {
    return nullptr;
  }
  return std::make_unique<HorizonFileHandle>(path, file, append_only);
}

namespace {

uint64_t UnixTimeToFiletime(time_t value) {
  return uint64_t(value) * 10000000ULL + 116444736000000000ULL;
}

}  // namespace

std::optional<FileInfo> GetInfo(const std::filesystem::path& path) {
  struct stat st;
  if (stat(path.string().c_str(), &st) != 0) {
    return std::nullopt;
  }
  FileInfo info{};
  info.type = S_ISDIR(st.st_mode) ? FileInfo::Type::kDirectory
                                  : FileInfo::Type::kFile;
  info.name = path.filename();
  info.path = path.parent_path();
  info.total_size = info.type == FileInfo::Type::kFile ? size_t(st.st_size) : 0;
  info.create_timestamp = UnixTimeToFiletime(st.st_ctime);
  info.access_timestamp = UnixTimeToFiletime(st.st_atime);
  info.write_timestamp = UnixTimeToFiletime(st.st_mtime);
  return info;
}

namespace internal {

std::vector<FileInfo> ListFilesUnsorted(const std::filesystem::path& path) {
  std::vector<FileInfo> files;
  std::error_code ec;
  for (const auto& child : std::filesystem::directory_iterator(path, ec)) {
    if (auto info = GetInfo(child.path())) {
      files.push_back(std::move(*info));
    }
  }
  return files;
}

}  // namespace internal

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

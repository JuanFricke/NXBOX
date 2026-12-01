#include "xenia/base/mapped_memory.h"

#include <sys/stat.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

// Horizon has no mmap. Files are read into a page-aligned heap buffer; writes
// are copied back on Flush/Close. This is fine for XEX/module-sized files and
// is not intended for multi-gigabyte disc images (the VFS streams those).

namespace xe {
namespace {

class HorizonMappedMemory final : public MappedMemory {
 public:
  HorizonMappedMemory(std::filesystem::path path, Mode mode, FILE* file,
                      size_t offset, size_t length)
      : path_(std::move(path)), mode_(mode), file_(file),
        offset_(offset), length_(length) {
    data_ = nullptr;
    size_ = 0;
  }

  ~HorizonMappedMemory() override { Close(0); }

  bool ReadAll() {
    if (!file_ || !length_) {
      return false;
    }
    void* buffer = nullptr;
    if (posix_memalign(&buffer, 4096, length_) != 0) {
      return false;
    }
    std::memset(buffer, 0, length_);
    if (fseek(file_, static_cast<long>(offset_), SEEK_SET) != 0) {
      free(buffer);
      return false;
    }
    const size_t read = fread(buffer, 1, length_, file_);
    if (read < length_ && mode_ == Mode::kRead) {
      free(buffer);
      return false;
    }
    data_ = buffer;
    size_ = length_;
    return true;
  }

  void Flush() override {
    if (!file_ || mode_ != Mode::kReadWrite || !data_ || !size_) {
      return;
    }
    if (fseek(file_, static_cast<long>(offset_), SEEK_SET) != 0) {
      return;
    }
    fwrite(data_, 1, size_, file_);
    fflush(file_);
  }

  void Close(uint64_t truncate_size) override {
    if (file_) {
      if (mode_ == Mode::kReadWrite) {
        Flush();
      }
      if (truncate_size) {
        // Truncation is only used by chunked writers; not supported here.
      }
      fclose(file_);
      file_ = nullptr;
    }
    if (data_) {
      free(data_);
      data_ = nullptr;
    }
    size_ = 0;
  }

  bool Remap(size_t offset, size_t length) override {
    if (!file_) {
      return false;
    }
    fseek(file_, 0, SEEK_END);
    const size_t file_size = static_cast<size_t>(ftell(file_));
    if (offset > file_size) {
      return false;
    }
    if (!length) {
      length = file_size - offset;
    }
    if (offset + length > file_size) {
      return false;
    }
    free(data_);
    data_ = nullptr;
    size_ = 0;
    offset_ = offset;
    length_ = length;
    return ReadAll();
  }

 private:
  std::filesystem::path path_;
  Mode mode_;
  FILE* file_ = nullptr;
  size_t offset_ = 0;
  size_t length_ = 0;
};

}  // namespace

std::unique_ptr<MappedMemory> MappedMemory::Open(
    const std::filesystem::path& path, Mode mode, size_t offset,
    size_t length) {
  const char* mode_string = mode == Mode::kRead ? "rb" : "r+b";
  FILE* file = fopen(path.string().c_str(), mode_string);
  if (!file && mode == Mode::kReadWrite) {
    file = fopen(path.string().c_str(), "w+b");
  }
  if (!file) {
    return nullptr;
  }

  fseek(file, 0, SEEK_END);
  const size_t file_size = static_cast<size_t>(ftell(file));
  if (offset > file_size) {
    fclose(file);
    return nullptr;
  }
  if (!length) {
    length = file_size - offset;
  }
  if (offset + length > file_size) {
    if (mode == Mode::kRead) {
      length = file_size - offset;
    } else {
      // Extend the file so the mapping has backing bytes.
      fseek(file, static_cast<long>(offset + length - 1), SEEK_SET);
      fputc(0, file);
      fflush(file);
    }
  }
  if (!length) {
    fclose(file);
    return nullptr;
  }

  auto result = std::unique_ptr<HorizonMappedMemory>(
      new HorizonMappedMemory(path, mode, file, offset, length));
  if (!result->ReadAll()) {
    return nullptr;
  }
  return result;
}

}  // namespace xe

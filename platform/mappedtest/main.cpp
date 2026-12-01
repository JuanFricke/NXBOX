#include <switch.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "xenia/base/mapped_memory.h"

namespace {

FILE* g_file = nullptr;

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

}  // namespace

int main(int, char**) {
  fsdevMountSdmc();
  mkdir("sdmc:/nxbox", 0777);
  g_file = fopen("sdmc:/nxbox/mappedtest.log", "w");

  const char* path = "sdmc:/nxbox/mapped.bin";
  {
    FILE* f = fopen(path, "wb");
    for (int i = 0; i < 64; ++i) {
      fputc(i, f);
    }
    fclose(f);
  }

  auto read_only = xe::MappedMemory::Open(path, xe::MappedMemory::Mode::kRead);
  Line("read-only open -> %p", read_only.get());
  if (read_only) {
    Line("size=%zu first=%u last=%u", read_only->size(), read_only->data()[0],
         read_only->data()[63]);
    auto slice = read_only->Slice(16, 8);
    Line("slice size=%zu first=%u", slice->size(), slice->data()[0]);
  }

  auto read_write =
      xe::MappedMemory::Open(path, xe::MappedMemory::Mode::kReadWrite);
  Line("read-write open -> %p", read_write.get());
  if (read_write) {
    read_write->data()[0] = 0xAA;
    read_write->Flush();
    read_write->Close();
  }

  auto verify = xe::MappedMemory::Open(path, xe::MappedMemory::Mode::kRead);
  Line("verify first=%u (expected 170)",
       verify ? verify->data()[0] : static_cast<unsigned>(-1));

  if (g_file) {
    fclose(g_file);
  }
  return 0;
}

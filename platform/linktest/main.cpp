#include <switch.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "xenia/base/clock.h"
#include "xenia/base/memory.h"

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
  g_file = fopen("sdmc:/nxbox/linktest.log", "w");

  Line("NXBOX base link test");
  Line("page_size=%zu", xe::memory::page_size());
  Line("guest tick frequency=%llu",
       static_cast<unsigned long long>(xe::Clock::guest_tick_frequency()));

  const uint64_t first = xe::Clock::QueryGuestTickCount();
  svcSleepThread(10'000'000);
  const uint64_t second = xe::Clock::QueryGuestTickCount();
  Line("guest ticks: %llu -> %llu (delta %llu)",
       static_cast<unsigned long long>(first),
       static_cast<unsigned long long>(second),
       static_cast<unsigned long long>(second - first));

  if (g_file) {
    fclose(g_file);
  }
  return 0;
}

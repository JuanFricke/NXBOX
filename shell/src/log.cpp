#include "log.hpp"

#include <switch.h>
#include <sys/stat.h>

#include <cstdarg>
#include <cstdio>

namespace nxbox {
namespace {

FILE* g_file = nullptr;

// CNTPCT_EL0 runs at 19.2 MHz on both Erista and Mariko.
uint64_t NowMs() { return svcGetSystemTick() / 19200; }

}  // namespace

void LogOpen() {
  if (R_FAILED(fsdevMountSdmc())) {
    // Already mounted or no SD card; console logging still works.
    g_file = nullptr;
    return;
  }
  mkdir("sdmc:/nxbox", 0777);
  g_file = fopen("sdmc:/nxbox/nxbox.log", "a");
}

void LogClose() {
  if (g_file) {
    fflush(g_file);
    fclose(g_file);
    g_file = nullptr;
  }
}

void Log(const char* fmt, ...) {
  char buffer[1024];

  va_list args;
  va_start(args, fmt);
  int length = vsnprintf(buffer, sizeof(buffer), fmt, args);
  va_end(args);
  if (length < 0) {
    return;
  }
  if (static_cast<size_t>(length) >= sizeof(buffer)) {
    length = sizeof(buffer) - 1;
  }

  printf("[NXBOX %8llu ms] %s\n", static_cast<unsigned long long>(NowMs()),
         buffer);
  if (g_file) {
    fprintf(g_file, "%llu %s\n", static_cast<unsigned long long>(NowMs()),
            buffer);
    fflush(g_file);
  }
}

}  // namespace nxbox

#include "log.hpp"

#include <switch.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdio>

#include "build_config.hpp"

namespace nxbox {
namespace {

FILE* g_file = nullptr;

// CNTPCT_EL0 runs at 19.2 MHz on both Erista and Mariko.
uint64_t NowMs() { return svcGetSystemTick() / 19200; }

}  // namespace

void LogOpen() {
  // hbloader normally mounts sdmc: already; a failure can simply mean that.
  fsdevMountSdmc();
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

  if (g_file) {
    const int wrote =
        fprintf(g_file, "%llu %s\n", static_cast<unsigned long long>(NowMs()),
                buffer);
    if (wrote < 0 || fflush(g_file) != 0) {
      svcOutputDebugString("NXBOX: log write failed\n", 25);
    } else {
      // Survive a crash and make emulated FS layers push the data out.
      fsync(fileno(g_file));
    }
  }
  // Console output is drained by consoleUpdate() in the main loop; avoid
  // presenting per line (headless emulators can stall on repeated updates).
#if NXBOX_CONSOLE
  printf("[NXBOX %8llu ms] %s\n", static_cast<unsigned long long>(NowMs()),
         buffer);
#endif
}

}  // namespace nxbox

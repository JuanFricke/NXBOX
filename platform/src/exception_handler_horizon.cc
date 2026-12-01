#include "xenia/base/exception_handler.h"

#include <switch.h>

#include <cstring>

// Horizon exception handling.
//
// libnx has no sigaction and no resumable user exception handler: a fault
// terminates the process (creport consumes the post-mortem dump). Install and
// Uninstall therefore only balance the registration; no handler can ever run.
// This is deliberate and means MMIO and write-watching must not depend on
// faults (see docs/PLATFORM.md and #15).

namespace xe {
namespace {

void WarnOnce() {
  static bool warned = false;
  if (!warned) {
    warned = true;
    const char message[] =
        "NXBOX: exception handlers are unavailable; faults terminate the "
        "process\n";
    svcOutputDebugString(message, sizeof(message) - 1);
  }
}

}  // namespace

void ExceptionHandler::Install(Handler fn, void* data) {
  (void)fn;
  (void)data;
  WarnOnce();
}

void ExceptionHandler::Uninstall(Handler fn, void* data) {
  (void)fn;
  (void)data;
}

}  // namespace xe

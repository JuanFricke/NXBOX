#include "xenia/base/debugging.h"

#include <switch.h>

#include <cstring>
#include <string_view>

#include "xenia/base/system.h"

namespace xe {

// Horizon has no tty: logs go to the SD card and the debug output. A fatal
// error cannot show a message box, so it goes to the debug output like any
// other diagnostic.
bool has_console_attached() { return false; }

void ShowSimpleMessageBox(SimpleMessageBoxType type, std::string_view message) {
  (void)type;
  if (!message.empty()) {
    svcOutputDebugString(message.data(), message.size());
    svcOutputDebugString("\n", 1);
  }
}

namespace debugging {

bool IsDebuggerAttached() { return false; }

void Break() { svcBreak(BreakReason_Panic, 0, 0); }

namespace internal {
void DebugPrint(const char* s) {
  if (s) {
    svcOutputDebugString(s, std::strlen(s));
  }
}
}  // namespace internal

}  // namespace debugging
}  // namespace xe

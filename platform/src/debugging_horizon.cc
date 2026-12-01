#include "xenia/base/debugging.h"

#include <switch.h>

#include <cstring>

namespace xe {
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

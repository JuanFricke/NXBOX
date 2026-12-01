#include "xenia/base/threading.h"

#include <switch.h>

#include <chrono>

// Minimal threading slice: the calls the CPU core needs. Full thread/event/
// mutex/timer support is the next slice (issue #9); missing symbols will show
// up at link time rather than silently misbehaving.

namespace xe {
namespace threading {

uint32_t current_thread_system_id() {
  return static_cast<uint32_t>(threadGetCurHandle());
}

void set_name(const std::string_view name) {
  // libnx names a Thread*, not the current handle; name it at creation.
  (void)name;
}

void MaybeYield() { svcSleepThread(0); }

void SyncMemory() { asm volatile("dmb ish" ::: "memory"); }

void Sleep(std::chrono::microseconds duration) {
  NanoSleep(static_cast<int64_t>(duration.count()) * 1000);
}

void NanoSleep(int64_t ns) { svcSleepThread(ns); }

void PreciseSleep(std::chrono::nanoseconds duration) {
  NanoSleepPrecise(static_cast<int64_t>(duration.count()));
}

void NanoSleepPrecise(int64_t ns) { svcSleepThread(ns); }

}  // namespace threading
}  // namespace xe

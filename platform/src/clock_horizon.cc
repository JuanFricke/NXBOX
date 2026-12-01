#include "xenia/base/clock.h"

#include <switch.h>

#include <ctime>

// Horizon exposes a 19.2 MHz architectural counter to EL0; libnx wraps it as
// svcGetSystemTick(). Wall-clock time is not available to applications without
// the time services, so QueryHostSystemTime() falls back to newlib's time().

namespace xe {

uint64_t Clock::host_tick_frequency_platform() { return 19200000ull; }

uint64_t Clock::host_tick_count_platform() { return svcGetSystemTick(); }

uint64_t Clock::QueryHostSystemTime() {
  constexpr uint64_t kSeconds1601To1970 = 11644473600ull;
  time_t now = time(nullptr);
  if (now <= 0) {
    now = 0;
  }
  return (static_cast<uint64_t>(now) + kSeconds1601To1970) * 10000000ull;
}

namespace {
uint64_t TicksTo(uint64_t ticks, uint64_t units) {
  constexpr uint64_t kFrequency = 19200000ull;
  return (ticks / kFrequency) * units +
         ((ticks % kFrequency) * units) / kFrequency;
}
}  // namespace

uint64_t Clock::QueryHostUptimeMillis() {
  return TicksTo(host_tick_count_platform(), 1000);
}

uint64_t Clock::QueryHostInterruptTime() {
  return TicksTo(host_tick_count_platform(), 10000000ull);
}

}  // namespace xe

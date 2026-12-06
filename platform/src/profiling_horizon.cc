#include "xenia/base/profiling.h"

// Horizon profiling stubs.
//
// The microprofile-based implementation is excluded from the Horizon build
// (see docs/BUILD_HORIZON.md). xenia-cpu still references these entry points
// from Processor, so keep them as no-ops. Profiling is disabled.

namespace xe {

bool Profiler::is_enabled() { return false; }

void Profiler::ResetAggregation() {}

uintptr_t Profiler::RegisterDumpSection(DumpSectionWriter writer) {
  (void)writer;
  return 0;
}

void Profiler::UnregisterDumpSection(uintptr_t id) { (void)id; }

void Profiler::ThreadEnter(const char* name) { (void)name; }

void Profiler::ThreadExit() {}

// Fiber-backed guest threads install a per-fiber log while they run on a
// dispatch host thread. Profiling is disabled on Horizon, so these are no-op
// handles and the scheduler's swap/retire pairs stay balanced.
Profiler::ThreadLogHandle Profiler::CreateThreadLog(const char* name) {
  (void)name;
  return nullptr;
}

Profiler::ThreadLogHandle Profiler::SwapThreadLog(ThreadLogHandle log) {
  (void)log;
  return nullptr;
}

void Profiler::RetireThreadLog(ThreadLogHandle log) { (void)log; }

}  // namespace xe

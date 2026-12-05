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

}  // namespace xe

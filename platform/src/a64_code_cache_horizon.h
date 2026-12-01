#pragma once

#include <cstddef>

// NXBOX extensions to Edge's A64CodeCache for Horizon.
//
// The derived class lives in a64_code_cache_horizon.cc (outside the Edge
// submodule, like the rest of platform/). These accessors expose the libnx JIT
// facts the probe and the backend bring-up need to log.

namespace xe {
namespace cpu {
namespace backend {
namespace a64 {

// JitType reported by jitCreate() during the last Initialize(), or -1.
int HorizonCodeCacheJitType();

// Buffer size libnx actually allocated, or 0 before Initialize().
size_t HorizonCodeCacheSize();

// Last libnx Result that made Initialize() fail, or 0 if it succeeded.
int HorizonCodeCacheLastResult();

// Timing of the three expensive Initialize() steps, in 1/19200 s ticks. The
// transition is the whole-buffer W^X cost issue #4 is measuring.
size_t HorizonCodeCacheCreateTicks();
size_t HorizonCodeCacheTransitionTicks();
size_t HorizonCodeCacheTableTicks();

}  // namespace a64
}  // namespace backend
}  // namespace cpu
}  // namespace xe

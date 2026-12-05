#include "xenia/cpu/stack_walker.h"

#include <memory>

// Horizon stack walker stub.
//
// The POSIX implementation is excluded (it uses platform unwind APIs), and
// Horizon has no resumable faults or libgcc unwinder. Processor::Setup still
// creates a walker, so return one that captures no frames.

namespace xe {
namespace cpu {

namespace {

class HorizonStackWalker final : public StackWalker {
 public:
  size_t CaptureStackTrace(uint64_t* frame_host_pcs, size_t frame_offset,
                           size_t frame_count,
                           uint64_t* out_stack_hash) override {
    (void)frame_host_pcs;
    (void)frame_offset;
    (void)frame_count;
    if (out_stack_hash) {
      *out_stack_hash = 0;
    }
    return 0;
  }

  size_t CaptureStackTrace(void* thread_handle, uint64_t* frame_host_pcs,
                           size_t frame_offset, size_t frame_count,
                           const HostThreadContext* in_host_context,
                           HostThreadContext* out_host_context,
                           uint64_t* out_stack_hash) override {
    (void)thread_handle;
    (void)frame_host_pcs;
    (void)frame_offset;
    (void)frame_count;
    (void)in_host_context;
    (void)out_host_context;
    if (out_stack_hash) {
      *out_stack_hash = 0;
    }
    return 0;
  }

  bool ResolveStack(uint64_t* frame_host_pcs, StackFrame* frames,
                    size_t frame_count) override {
    (void)frame_host_pcs;
    (void)frames;
    (void)frame_count;
    return false;
  }
};

}  // namespace

std::unique_ptr<StackWalker> StackWalker::Create(
    backend::CodeCache* code_cache) {
  (void)code_cache;
  return std::make_unique<HorizonStackWalker>();
}

void StackWalker::Dump() {}

}  // namespace cpu
}  // namespace xe

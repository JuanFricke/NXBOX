#include "xenia/base/threading.h"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <utility>

#include <malloc.h>

// Horizon fibers.
//
// Edge's POSIX implementation is Boost.Context (third_party/boost_context),
// which the minimal Horizon build does not compile. The switch itself is small
// enough to own: platform/src/fiber_switch_arm64.S saves/restores the AAPCS64
// callee-saved state and moves SP, and this file provides the stack, entry
// trampoline and Fiber API on top.
//
// Differences from the POSIX implementation, all deliberate:
//   - No guard page. Horizon has no mprotect and no resumable user fault
//     handler, so a fiber stack overflow is a process fault either way.
//     IsStackOverflowFault() therefore always returns false.
//   - No AddressSanitizer handling (no sanitizer build on Horizon).
//   - Fibers are cooperatively scheduled on one host thread. Switching a fiber
//     to another host thread is undefined, same as Boost.Context.

namespace xe {
namespace threading {
namespace {

// Must match platform/src/fiber_switch_arm64.S.
struct FiberContext {
  uint64_t x19_x28[10];
  uint64_t x29;
  uint64_t x30;  // Resume PC; the entry trampoline for a new fiber.
  uint64_t d8_d15[8];
  uint64_t sp;
};
static_assert(sizeof(FiberContext) == 0xA8,
              "FiberContext must match fiber_switch_arm64.S");
static_assert(offsetof(FiberContext, sp) == 0xA0,
              "FiberContext SP offset must match fiber_switch_arm64.S");

extern "C" void nxbox_fiber_context_switch(FiberContext* from, FiberContext* to,
                                           void* data);

// The fiber currently executing on this host thread.
thread_local Fiber* current_fiber_ = nullptr;

class HorizonFiber final : public Fiber {
 public:
  explicit HorizonFiber(size_t stack_size,
                        std::function<void()> start_routine)
      : entry_(std::move(start_routine)) {
    size_t size = (stack_size + 0xFFF) & ~size_t(0xFFF);
    if (size < 64 * 1024) {
      size = 64 * 1024;
    }
    stack_base_ = static_cast<uint8_t*>(memalign(0x1000, size));
    if (!stack_base_) {
      std::abort();
    }
    stack_size_ = size;
    stack_top_ = reinterpret_cast<uint64_t>(stack_base_ + size) & ~uint64_t(15);
    owns_stack_ = true;
    ResetContext();
  }

  // Adopts the calling thread's stack. Its context is captured by the first
  // switch away from it, so nothing else is needed here.
  HorizonFiber() = default;

  ~HorizonFiber() override {
    if (current_fiber_ == this) {
      current_fiber_ = nullptr;
    }
    if (owns_stack_) {
      std::free(stack_base_);
    }
  }

  void SwitchTo() override {
    auto* prev = static_cast<HorizonFiber*>(current_fiber_);
    if (!prev || prev == this || terminated_) {
      return;
    }
    current_fiber_ = this;
    nxbox_fiber_context_switch(&prev->context_, &context_, prev);
    // Resumed. The switcher set current_fiber_ to us before the jump.
  }

  void SetTerminated() override { terminated_ = true; }

  void Restart() override {
    if (!owns_stack_ || current_fiber_ == this) {
      return;
    }
    ResetContext();
    terminated_ = false;
  }

 private:
  void ResetContext() {
    std::memset(&context_, 0, sizeof(context_));
    context_.sp = stack_top_;
    context_.x30 =
        reinterpret_cast<uint64_t>(&HorizonFiber::EntryTrampoline);
  }

  // Called on the fiber's stack the first time it is switched to. |data| is
  // the fiber that performed the switch, so returning can hand control back.
  static void EntryTrampoline(void* data) {
    auto* prev = static_cast<HorizonFiber*>(data);
    auto* self = static_cast<HorizonFiber*>(current_fiber_);
    self->entry_();
    self->terminated_ = true;

    // The start routine returned. Edge's scheduler normally switches away
    // before this point, so this is only a safety net.
    current_fiber_ = prev;
    nxbox_fiber_context_switch(&self->context_, &prev->context_, nullptr);
    std::abort();
  }

  std::function<void()> entry_;
  FiberContext context_{};
  uint8_t* stack_base_ = nullptr;
  size_t stack_size_ = 0;
  uint64_t stack_top_ = 0;
  bool owns_stack_ = false;
  bool terminated_ = false;
};

}  // namespace

std::unique_ptr<Fiber> Fiber::Create(CreationParameters params,
                                     std::function<void()> start_routine) {
  return std::unique_ptr<Fiber>(
      new HorizonFiber(params.stack_size, std::move(start_routine)));
}

std::unique_ptr<Fiber> Fiber::CreateFromThread() {
  auto fiber = std::unique_ptr<Fiber>(new HorizonFiber());
  current_fiber_ = fiber.get();
  return fiber;
}

Fiber* Fiber::GetCurrentFiber() { return current_fiber_; }

bool Fiber::IsStackOverflowFault(const void* address) {
  (void)address;
  // No guard pages and no fault handler on Horizon; see the file comment.
  return false;
}

}  // namespace threading
}  // namespace xe
